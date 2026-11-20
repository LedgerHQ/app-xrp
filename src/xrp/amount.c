/*******************************************************************************
 *   XRP Wallet
 *   (c) 2017 Ledger
 *   (c) 2020 Towo Labs
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 ********************************************************************************/

#include "amount.h"

#include <stdbool.h>
#include <string.h>

#include "ascii_strings.h"
#include "constants.h"
#include "dynamic_token_info.h"
#include "fields.h"
#include "fmt.h"
#include "limitations.h"
#include "number_helpers.h"
#include "readers.h"
#include "xrp_helpers.h"

#define EXP_MIN -96
#define EXP_MAX 80
#define MANTISSA_MIN 1000000000000000
#define MANTISSA_MAX 9999999999999999
// XLS-33 limits MPT amounts to 2^63 - 1 (19 digits)
#define MAX_MPT_VALUE 0x7FFFFFFFFFFFFFFFu
// Longest MPT amount string: "0." + 19 digits + NUL
// (e.g. value 1 with scale 19 gives "0.0000000000000000001")
#define MAX_MPT_AMOUNT_LENGTH 22

static void normalize(uint64_t* mantissa_param, int16_t* exponent_param) {
    while (*mantissa_param > 0 && *mantissa_param % 10 == 0) {
        *mantissa_param = *mantissa_param / 10;
        (*exponent_param)++;
    }
}

static int print_uint64_t(char* dst, uint16_t len, uint64_t value) {
    uint16_t num_digits = 0, i;
    uint64_t base = 1;

    while (base <= value) {
        base *= 10;
        num_digits++;
    }

    if (num_digits > len - 1) {
        return -1;
    }

    base /= 10;
    for (i = 0; i < num_digits; i++) {
        dst[i] = int_to_number_char((value / base) % 10);
        base /= 10;
    }

    dst[i] = '\x00';

    return 0;
}

static int parse_fixed_point_decimal_number(char* dst, size_t max_len,
                                            uint64_t value, uint8_t scale) {
    if (max_len < MAX_MPT_AMOUNT_LENGTH) {
        return -1;
    }

    // 0. Abort early if number matches special case for zero
    if (value == 0) {
        dst[0] = '0';
        return 0;
    }

    if (scale > MAX_MPT_SCALE) {
        return -1;
    }

    if (value > MAX_MPT_VALUE) {
        return -1;
    }

    // 3. Print the entire integer value to our buffer
    if (print_uint64_t(dst, max_len, value) != 0) {
        return -1;
    }

    // 4. Store the length of our integer value
    size_t len = strlen(dst);

    // 5. Calculate the position of the decimal point relative to dst
    int16_t decimal_pos = (int16_t)len - scale;

    if (scale == 0) {
        // No decimal point needed
    } else if (decimal_pos > 0) {
        // Number of characters to move to make room for the decimal point
        // (accounting for null terminator)
        uint8_t n = len - decimal_pos + 1;
        // Decimal position is within our bounds, make room for it and add it
        memmove(dst + decimal_pos + 1, dst + decimal_pos, n);
        dst[decimal_pos] = '.';
    } else {
        // Decimal position is outside our bounds, move the mantissa to make
        // sure that the decimal point can fit within the new bounds
        memmove(dst - decimal_pos + 2, dst, len);
        memset(dst, '0', -decimal_pos + 2);
        dst[1] = '.';
    }

    return 0;
}

static int parse_decimal_number(char* dst, size_t max_len, uint8_t sign,
                                int16_t exponent, uint64_t mantissa) {
    if (max_len < 100) {
        return -1;
    }

    // 0. Abort early if number matches special case for zero
    if (sign == 0 && exponent == 0 && mantissa == 0) {
        dst[0] = '0';
        return 0;
    }

    if (exponent < EXP_MIN || exponent > EXP_MAX) {
        return -1;
    }

    if (mantissa < MANTISSA_MIN || mantissa > MANTISSA_MAX) {
        return -1;
    }

    // 1. Add leading minus sign if number is negative
    if (sign == 0) {
        dst[0] = '-';

        dst++;
        max_len--;
    }

    // 2. Normalize mantissa by removing redundant trailing zeros
    normalize(&mantissa, &exponent);

    // 3. Print the entire mantissa to our buffer
    if (print_uint64_t(dst, max_len, mantissa) != 0) {
        return -1;
    }

    // 4. Store the length of our normalized mantissa
    size_t len = strlen(dst);

    // 5. Calculate the position of the decimal point relative to dst
    int16_t decimal_pos = (int16_t)len + exponent;

    if (exponent >= 0) {
        // Exponent is positive, "multiply" the mantissa (decimalPos not needed)
        memset(dst + len, '0', exponent);
    } else if (decimal_pos > 0) {
        // Decimal position is within our bounds, make room for it and add it
        memmove(dst + decimal_pos + 1, dst + decimal_pos, len);
        dst[decimal_pos] = '.';
    } else {
        // Decimal position is outside our bounds, move the mantissa to make
        // sure that the decimal point can fit within the new bounds
        memmove(dst - decimal_pos + 2, dst, len);
        memset(dst, '0', -decimal_pos + 2);
        dst[1] = '.';
    }

    return 0;
}

static int format_xrp(uint64_t amount, field_value_t* dst) {
    if (!(amount & 0x4000000000000000)) {
        return -1;
    }

    amount ^= 0x4000000000000000;
    if (xrp_print_amount(amount, dst->buf, sizeof(dst->buf)) != 0) {
        return -1;
    }

    return 0;
}

bool is_all_zeros(const uint8_t* data, uint8_t length) {
    for (size_t i = 0; i < length; ++i) {
        if (data[i] != 0) {
            return false;
        }
    }

    return true;
}

#define XRP_CURRENCY_TICKER_START 12
#define XRP_CURRENCY_TICKER_END 14

// https://xrpl.org/docs/references/protocol/data-types/currency-formats#standard-currency-codes
static bool is_valid_ticker_char(uint8_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '?' || c == '!' || c == '@' ||
           c == '#' || c == '$' || c == '%' || c == '^' || c == '&' ||
           c == '*' || c == '<' || c == '>' || c == '(' || c == ')' ||
           c == '{' || c == '}' || c == '[' || c == ']' || c == '|';
}

static char to_lower_ascii(uint8_t c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : (char)c;
}

static bool is_standard_currency_code(const uint8_t* currency_data) {
    for (size_t i = 0; i < XRP_CURRENCY_SIZE; i++) {
        if (i >= XRP_CURRENCY_TICKER_START && i <= XRP_CURRENCY_TICKER_END) {
            if (!is_valid_ticker_char(currency_data[i])) {
                return false;
            }
        } else if (currency_data[i] != 0x00) {
            return false;
        }
    }
    // A ticker that reads "xrp" in any case could pass for native XRP, so it
    // is handled as a non-standard code and shown as hex
    if (to_lower_ascii(currency_data[XRP_CURRENCY_TICKER_START]) == 'x' &&
        to_lower_ascii(currency_data[XRP_CURRENCY_TICKER_START + 1]) == 'r' &&
        to_lower_ascii(currency_data[XRP_CURRENCY_TICKER_END]) == 'p') {
        return false;
    }
    return true;
}

// Reject currencies that have standard-code structure (all non-ticker bytes
// zero, not all-zeros) but use the reserved "XRP" ticker. Any other form —
// native XRP, valid standard codes, or nonstandard codes — is accepted.
bool is_valid_currency(const uint8_t* currency_data) {
    if (is_all_zeros(currency_data, XRP_CURRENCY_SIZE)) {
        return true;
    }
    bool standard_structure = true;
    for (size_t i = 0; i < XRP_CURRENCY_SIZE; i++) {
        if (i >= XRP_CURRENCY_TICKER_START && i <= XRP_CURRENCY_TICKER_END) {
            continue;
        }
        if (currency_data[i] != 0x00) {
            standard_structure = false;
            break;
        }
    }
    if (standard_structure && currency_data[XRP_CURRENCY_TICKER_START] == 'X' &&
        currency_data[XRP_CURRENCY_TICKER_START + 1] == 'R' &&
        currency_data[XRP_CURRENCY_TICKER_END] == 'P') {
        return false;
    }
    return true;
}

static bool has_non_standard_currency_internal(const uint8_t* currency_data) {
    return !is_standard_currency_code(currency_data) &&
           !is_all_zeros(currency_data, XRP_CURRENCY_SIZE);
}

bool has_non_standard_currency(field_t* field) {
    return has_non_standard_currency_internal(&field->data.ptr[8]);
}

static void format_standard_currency(xrp_currency_t* currency, char* buf,
                                     size_t size) {
    if (has_non_standard_currency_internal(currency->buf)) {
    } else if (is_all_zeros(currency->buf, XRP_CURRENCY_SIZE)) {
        // Special case for XRP currency
        strncpy(buf, "XRP", size);
    } else {
        // Standard currency code
        memcpy(buf, &currency->buf[12], 3);
    }
}

// True if the code contains "xrp" in any case, for example "Xrp" or "xRP"
static bool contains_xrp_any_case(const uint8_t* code, size_t size) {
    for (size_t i = 0; i + 3 <= size && code[i] != '\0'; i++) {
        bool is_xrp = to_lower_ascii(code[i]) == 'x' &&
                      to_lower_ascii(code[i + 1]) == 'r' &&
                      to_lower_ascii(code[i + 2]) == 'p';
        if (is_xrp) {
            return true;
        }
    }
    return false;
}

static void format_non_standard_currency(xrp_currency_t* currency,
                                         field_value_t* dst) {
    if (has_non_standard_currency_internal(currency->buf)) {
        // Nonstandard currency code
        bool contains_only_ascii =
            is_purely_ascii(currency->buf, sizeof(currency->buf), true);
        // Show the code as text only if it cannot pass for native XRP
        if (contains_only_ascii &&
            currency->buf[sizeof(currency->buf) - 1] == '\x00' &&
            !contains_xrp_any_case(currency->buf, sizeof(currency->buf))) {
            memcpy(dst->buf, currency->buf, XRP_CURRENCY_SIZE);
        } else {
            read_hex(dst->buf, sizeof(dst->buf), currency->buf,
                     sizeof(currency->buf));
        }
    } else if (is_all_zeros(currency->buf, sizeof(currency->buf))) {
        // Special case for XRP currency
        strncpy(dst->buf, "XRP", sizeof(dst->buf));
    } else {
        // Standard currency code
        memcpy(dst->buf, &currency->buf[12], 3);
    }
}

static int format_issued_currency(uint64_t value, char* buf, size_t size) {
    uint8_t sign = (uint8_t)((value >> 62u) & 0x01u);
    int16_t exponent = (int16_t)((value >> 54u) & 0xFFu) - 97;
    uint64_t mantissa = value & 0x3FFFFFFFFFFFFFu;
    size_t len = strlen(buf);
    char* p;

    p = buf + len;
    size -= len;

    if (size == 0) {
        return -1;
    }

    if (len > 0) {
        // Only add space if a currency was printed
        *p++ = ' ';
        size--;
    }

    if (value << 1u == 0) {
        // Special case for the value zero
        *p++ = '0';
        size--;
        return 0;
    }

    return parse_decimal_number(p, size, sign, exponent, mantissa);
}

int format_mpt_value(uint64_t value, uint8_t scale, char* buf, size_t size) {
    memset(buf, 0, size);
    return parse_fixed_point_decimal_number(buf, size, value, scale);
}

static int format_mpt_issuer(uint8_t* issuance_id, char* buf, size_t size) {
    const char* p = get_dynamic_token_symbol(issuance_id);

    if (p == NULL) {
        return -1;
    }

    strncpy(buf, p, size);
    return 0;
}

static int format_mpt_amount(uint8_t* issuance_id, uint64_t value, char* buf,
                             size_t size) {
    // Get the asset scale from the MPT descriptor's data for proper formatting
    // of the amount
    int asset_scale = get_dynamic_token_scale(issuance_id);

    if (asset_scale < 0) {
        // Invalid asset scale, cannot format the amount
        return -1;
    }

    size_t len = strlen(buf);
    char* p;

    p = buf + len;
    size -= len;

    if (size == 0) {
        // Output buffer must have room for at least one character
        return -1;
    }

    if (len > 0) {
        // Only add space if a currency was printed
        *p++ = ' ';
        size--;
    }

    return parse_fixed_point_decimal_number(p, size, value, asset_scale);
}

void amount_formatter(field_t* field, field_value_t* dst) {
    uint64_t value = 0;
    if (field->length == MPT_AMOUNT_LEN) {
        // Value sits after the 1-byte MPT indicator in the field data
        value = read_unsigned64(&field->data.ptr[1]);
    } else {
        value = read_unsigned64(field->data.ptr);
    }
    int error;

    if (field->length == XRP_AMOUNT_LEN) {
        // Format the XRP amount
        error = format_xrp(value, dst);
    } else if (field->length == ISSUED_CURRENCY_LEN) {
        // Format the standard currency code to a readable ticker
        xrp_currency_t* currency = (xrp_currency_t*)&field->data.ptr[8];
        format_standard_currency(currency, dst->buf, sizeof(dst->buf));
        // Format the issued currency amount
        error = format_issued_currency(value, dst->buf, sizeof(dst->buf));
    } else if (field->length == MPT_AMOUNT_LEN) {
        uint8_t offset = 1 + 8;  // 1 byte MPT indicator + 8 bytes quantity
        uint8_t* issuance_id = &field->data.ptr[offset];
        // Add the ticker for the MPT issuance ID before formatting the amount
        error = format_mpt_issuer(issuance_id, dst->buf, sizeof(dst->buf));
        if (error) {
            // No descriptor: show the raw value in base units
            strncpy(dst->buf, "??? ", sizeof(dst->buf));
            error =
                format_mpt_value(value, 0, dst->buf + 4, sizeof(dst->buf) - 4);
        } else {
            // Format the MPT amount value (first 64 bits of the MPT amount),
            // use the asset scale from the MPT descriptor's data.
            error = format_mpt_amount(issuance_id, value, dst->buf,
                                      sizeof(dst->buf));
        }
    } else {
        error = 1;
    }

    if (error) {
        strncpy(dst->buf, "Invalid amount!", sizeof(dst->buf));
    }
}

void mpt_token_formatter(field_t* field, field_value_t* dst) {
    strncpy(dst->buf, (const char*)field->data.ptr, sizeof(dst->buf) - 1);
}

void currency_formatter(field_t* field, field_value_t* dst) {
    xrp_currency_t* currency = (xrp_currency_t*)field->data.ptr;
    format_non_standard_currency(currency, dst);
}
