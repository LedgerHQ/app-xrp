// clang-format off
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <cmocka.h>
// clang-format on
#include <glob.h>
#include <string.h>

#include "../src/xrp/fmt.h"
#include "../src/xrp/general.h"
#include "../src/xrp/xrp_helpers.h"
#include "../src/xrp/xrp_parse.h"
#include "cx.h"
#include "dynamic_token_info.h"

parseContext_t parse_context;

// Folder of the Ragger test vectors, relative to the build folder. Every
// .raw file in its subfolders is a test vector.
#define TESTCASES_DIR "../../tests/standalone/testcases/"

// Set this environment variable to write the expected .txt files instead of
// checking them: UPDATE_EXPECTED=1 ctest
#define UPDATE_ENV "UPDATE_EXPECTED"

// Transactions that must be rejected by the parser (parse_tx returns non-zero).
static const char* negative_testcases[] = {
    // Currency with first byte 0x00 and XRP ticker: invalid per spec —
    // 0x00 prefix is reserved for standard codes and "XRP" is disallowed.
    TESTCASES_DIR "01-payment/22-xrp-reserved-ticker.raw",
    // Composite path step type 0x11 (account|currency bitmask) is explicitly
    // forbidden by the XRPL spec; only 0x01, 0x10, 0x20, 0x30 are valid.
    TESTCASES_DIR "01-payment/24-invalid-path-step-type.raw",
    // STVector256 length not a multiple of 32 must be rejected, not
    // silently truncated.
    TESTCASES_DIR
    "22-nftoken-cancel-offer/"
    "03-invalid-vector-length.raw",
    // A TransactionType nested inside another field, disagreeing with the
    // top-level one, must not override it and bypass blind signing.
    TESTCASES_DIR
    "01-payment/"
    "25-nested-transaction-type.raw",
    // A duplicate top-level TransactionType (unsupported, then supported)
    // must not let the second occurrence override the first.
    TESTCASES_DIR
    "01-payment/"
    "26-duplicate-transaction-type.raw",
    // NFTokenMint Flags combining a recognized bit with an unrecognized
    // one must not clear-sign showing only the recognized bit while the
    // other vanishes from the review.
    TESTCASES_DIR "19-nftoken-mint/06-unknown-flag.raw",
    // tfTrustLine is invalid to set per XRPL's
    // fixRemoveNFTokenAutoTrustLine amendment; it must not clear-sign as a
    // normal, usable flag.
    TESTCASES_DIR "19-nftoken-mint/07-trustline-flag.raw",
    // A second top-level Flags field must not be silently ignored.
    TESTCASES_DIR "19-nftoken-mint/08-duplicate-flags.raw",
    // A field id this app does not recognize, on an otherwise well-formed
    // supported Payment, must not clear-sign with an unlabeled row while
    // still being signed.
    TESTCASES_DIR "01-payment/27-unrecognized-field.raw",
    // An all-zero currency in a 48-byte issued Amount is the reserved
    // native-XRP encoding, but this form always carries an issuer, so it
    // must not clear-sign as plain XRP with an attacker-chosen issuer.
    TESTCASES_DIR
    "01-payment/"
    "28-all-zero-currency-issued-amount.raw",
    NULL,
};

static uint8_t* load_transaction_data(const char* filename, size_t* size) {
    uint8_t* data = NULL;

    FILE* f = fopen(filename, "rb");
    assert_non_null(f);

    assert_int_equal(fseek(f, 0, SEEK_END), 0);
    long filesize_long = ftell(f);
    assert_true(filesize_long >= 0);
    assert_int_equal(fseek(f, 0, SEEK_SET), 0);

    size_t filesize = (size_t)filesize_long;
    if (filesize > 0) {
        data = malloc(filesize);
        assert_non_null(data);
        assert_true(fread(data, 1, filesize, f) == filesize);
    }
    *size = filesize;
    fclose(f);

    return data;
}

static void update_title(field_t* field, field_name_t* title) {
    const char* name = resolve_field_name(field);
    strncpy(title->buf, name, sizeof(title->buf));
    title->buf[sizeof(title->buf) - 1] = '\x00';

    size_t len = strlen(title->buf);
    if (field->array_info.type == ARRAY_PATHSET) {
        snprintf(title->buf + len, sizeof(title->buf) - len, " [P%d: S%d]",
                 field->array_info.index1, field->array_info.index2);
    } else if (field->array_info.type != ARRAY_NONE) {
        snprintf(title->buf + len, sizeof(title->buf) - len, " [%d]",
                 field->array_info.index1);
    }
    // Tell hex apart from text in fields that can hold both
    if (is_text_field_shown_as_hex((field_t*)field)) {
        len = strlen(title->buf);
        snprintf(title->buf + len, sizeof(title->buf) - len, " (hex)");
    }
}

static void update_value(field_t* field, field_value_t* value) {
    format_field(field, value);
}

static void get_result_filename(const char* filename, char* path, size_t size) {
    strncpy(path, filename, size);

    char* ext = strstr(path, ".raw");
    assert_non_null(ext);
    memcpy(ext, ".txt", 4);
}

static void generate_expected_result(const char* filename,
                                     parseResult_t* transaction) {
    char path[1024];
    get_result_filename(filename, path, sizeof(path));

    FILE* fp = fopen(path, "w");
    assert_non_null(fp);

    for (int i = 0; i < transaction->num_fields; ++i) {
        field_t* field = &transaction->fields[i];
        field_name_t field_name;
        field_value_t field_value;
        update_title(field, &field_name);
        update_value(field, &field_value);
        fprintf(fp, "%s; %s\n", field_name.buf, field_value.buf);
    }

    fclose(fp);
}

static void check_transaction_results(const char* filename,
                                      parseResult_t* transaction) {
    char path[1024];
    get_result_filename(filename, path, sizeof(path));

    FILE* fp = fopen(path, "r");
    if (fp == NULL) {
        fail_msg("%s is missing: run the tests with %s=1 to create it", path,
                 UPDATE_ENV);
    }

    char line[4096];
    for (int i = 0; i < transaction->num_fields; ++i) {
        field_t* field = &transaction->fields[i];
        field_name_t field_name;
        field_value_t field_value;
        update_title(field, &field_name);
        update_value(field, &field_value);

        char actual[sizeof(field_name.buf) + sizeof(field_value.buf) + 2];
        snprintf(actual, sizeof(actual), "%s; %s", field_name.buf,
                 field_value.buf);

        if (fgets(line, sizeof(line), fp) == NULL) {
            fail_msg("%s:%d: the file has no more rows\n  actual:   %s", path,
                     i + 1, actual);
        }
        line[strcspn(line, "\n")] = '\x00';

        if (strcmp(line, actual) != 0) {
            fail_msg(
                "%s:%d: the row is different\n  expected: %s\n  actual:   %s",
                path, i + 1, line, actual);
        }
    }

    if (fgets(line, sizeof(line), fp) != NULL) {
        fail_msg("%s:%d: the file has more rows than the parser output: %s",
                 path, transaction->num_fields + 1, line);
    }

    fclose(fp);
}

// Give the parser the MPT descriptors of a vector, like Ragger does before it
// signs. They are in <case>.descriptors.json, a list of objects with the keys
// "ticker", "scale" and "issuance_id", in this order.
static void load_descriptors(const char* filename) {
    reset_dynamic_token_info();

    char path[1024];
    strncpy(path, filename, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\x00';
    char* ext = strstr(path, ".raw");
    assert_non_null(ext);
    strncpy(ext, ".descriptors.json", sizeof(path) - (size_t)(ext - path) - 1);

    FILE* fp = fopen(path, "r");
    if (fp == NULL) {
        return;  // Most vectors have no descriptor
    }
    char text[4096];
    size_t length = fread(text, 1, sizeof(text) - 1, fp);
    text[length] = '\x00';
    fclose(fp);

    const char* entry = text;
    while ((entry = strstr(entry, "\"ticker\"")) != NULL) {
        dynamic_token_info_t info = {.received = true};
        unsigned int scale;
        char issuance_id[2 * MPT_ISSUANCE_ID_LEN + 1];

        int count = sscanf(entry,
                           "\"ticker\": \"%12[^\"]\", \"scale\": %u, "
                           "\"issuance_id\": \"%48[0-9A-Fa-f]\"",
                           info.ticker, &scale, issuance_id);
        if (count != 3) {
            fail_msg("%s: cannot read the descriptor", path);
        }
        info.scale = (uint8_t)scale;
        for (size_t i = 0; i < MPT_ISSUANCE_ID_LEN; i++) {
            sscanf(&issuance_id[2 * i], "%2hhx", &info.issuance_id[i]);
        }
        assert_int_equal(dynamic_token_info_set(info), 0);
        entry++;
    }
}

static void test_tx(const char* filename, bool update) {
    printf("[*] %s\n", filename);
    load_descriptors(filename);
    size_t size;
    uint8_t* data = load_transaction_data(filename, &size);

    memset(&parse_context, 0, sizeof(parse_context));
    parse_context.data = data;
    parse_context.length = size;
    assert_int_equal(parse_tx(&parse_context), 0);

    parseResult_t* transaction = &parse_context.result;
    if (update) {
        generate_expected_result(filename, transaction);
    }
    check_transaction_results(filename, transaction);

    free(data);
}

// True if the vector is in the given subfolder of TESTCASES_DIR
static bool in_folder(const char* filename, const char* folder) {
    size_t prefix = strlen(TESTCASES_DIR);
    size_t length = strlen(folder);
    return strncmp(filename + prefix, folder, length) == 0 &&
           filename[prefix + length] == '/';
}

static bool is_negative_testcase(const char* filename) {
    for (const char** testcase = negative_testcases; *testcase != NULL;
         testcase++) {
        if (strcmp(*testcase, filename) == 0) {
            return true;
        }
    }
    return false;
}

void test_transactions(void** state) {
    (void)state;

    bool update = getenv(UPDATE_ENV) != NULL;

    // glob() sorts the paths, so the vectors always run in the same order
    glob_t vectors;
    assert_int_equal(glob(TESTCASES_DIR "*/*.raw", 0, NULL, &vectors), 0);

    for (size_t i = 0; i < vectors.gl_pathc; i++) {
        const char* path = vectors.gl_pathv[i];
        if (!is_negative_testcase(path) && !in_folder(path, "blind-sign") &&
            !in_folder(path, "rejected")) {
            test_tx(path, update);
        }
    }

    globfree(&vectors);
}

static int parse_vector(const char* filename) {
    size_t size;
    uint8_t* data = load_transaction_data(filename, &size);
    load_descriptors(filename);

    memset(&parse_context, 0, sizeof(parse_context));
    parse_context.data = data;
    parse_context.length = size;
    int result = parse_tx(&parse_context);

    free(data);
    return result;
}

// Every vector in blind-sign/ must ask for blind signing, and every vector in
// rejected/ must fail with another error.
static void check_folder(const char* folder, bool blind_sign) {
    char pattern[256];
    snprintf(pattern, sizeof(pattern), "%s%s/*.raw", TESTCASES_DIR, folder);

    glob_t vectors;
    assert_int_equal(glob(pattern, 0, NULL, &vectors), 0);

    for (size_t i = 0; i < vectors.gl_pathc; i++) {
        const char* path = vectors.gl_pathv[i];
        printf("[*] %s\n", path);
        int result = parse_vector(path);

        if (blind_sign && result != BLIND_SIGN_REQUIRED) {
            fail_msg("%s: expected blind signing, the parser returned %d", path,
                     result);
        }
        if (!blind_sign && (result == 0 || result == BLIND_SIGN_REQUIRED)) {
            fail_msg("%s: expected a rejection, the parser returned %d", path,
                     result);
        }
    }

    globfree(&vectors);
}

void test_invalid_transactions(void** state) {
    (void)state;

    for (const char** testcase = negative_testcases; *testcase != NULL;
         testcase++) {
        printf("[*] %s\n", *testcase);
        assert_int_not_equal(parse_vector(*testcase), 0);
    }

    check_folder("blind-sign", true);
    check_folder("rejected", false);
}

int main() {
    const struct CMUnitTest tests[] = {
        cmocka_unit_test(test_transactions),
        cmocka_unit_test(test_invalid_transactions),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
