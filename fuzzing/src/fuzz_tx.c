#include <malloc.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#include "amount.h"
#include "cx.h"
#include "dynamic_token_info.h"
#include "fmt.h"
#include "general.h"
#include "globals.h"
#include "xrp_helpers.h"
#include "xrp_parse.h"

field_name_t field_name;
field_value_t field_value;
parseContext_t parse_context;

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

static void reset_transaction_context(void) {
    explicit_bzero(&parse_context, sizeof(parse_context));
}

static int parse(const uint8_t* data, size_t size) {
    reset_transaction_context();
    parse_context.data = (uint8_t*)data;
    parse_context.length = size;
    return parse_tx(&parse_context);
}

// Store a descriptor for each MPT issuance that the transaction references,
// like Ledger Live does before it signs. Without them, an MPT amount always
// goes to blind signing and the MPT formatting code is never reached. The
// scale comes from the issuance ID, so the fuzzer can try every scale.
static bool add_mpt_descriptors(void) {
    bool added = false;
    parseResult_t* transaction = &parse_context.result;

    for (int i = 0; i < transaction->num_fields; ++i) {
        field_t* field = &transaction->fields[i];
        const uint8_t* issuance_id = NULL;

        if (field->data_type == STI_AMOUNT && field->length == MPT_AMOUNT_LEN) {
            issuance_id = field->data.ptr + 1 + 8;
        } else if (field->data_type == STI_HASH192 &&
                   field->id == XRP_HASH192_MPTOKEN_ISSUANCE_ID) {
            issuance_id = field->data.ptr;
        }
        if (issuance_id == NULL || get_dynamic_token_symbol(issuance_id)) {
            continue;
        }

        dynamic_token_info_t info = {.received = true};
        memcpy(info.issuance_id, issuance_id, MPT_ISSUANCE_ID_LEN);
        strncpy(info.ticker, "FUZZ", sizeof(info.ticker) - 1);
        info.scale = issuance_id[0] % (MAX_MPT_SCALE + 1);
        if (dynamic_token_info_set(info) != 0) {
            break;  // The pool is full, as on the device
        }
        added = true;
    }

    return added;
}

int LLVMFuzzerTestOneInput(const uint8_t* Data, size_t Size) {
    reset_dynamic_token_info();
    int result = parse(Data, Size);

    // Parse again with the descriptors, as in a normal MPT signing
    if (result == BLIND_SIGN_REQUIRED && add_mpt_descriptors()) {
        result = parse(Data, Size);
    }

    // The app shows the fields in both the normal and the blind-signed review
    if (result != 0 && result != BLIND_SIGN_REQUIRED) {
        return 0;
    }

    parseResult_t* transaction = &parse_context.result;
    for (int i = 0; i < transaction->num_fields; ++i) {
        field_t* field = &transaction->fields[i];
        update_title(field, &field_name);
        update_value(field, &field_value);
    }

    return 0;
}
