/*******************************************************************************
 *   XRP Wallet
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

#include "percentage.h"

#include <stdio.h>
#include <string.h>

#include "fmt.h"
#include "limitations.h"
#include "readers.h"

#define DENOMINATOR 10000000

bool is_percentage(field_t* field) {
    if (field->data_type == STI_UINT32) {
        switch (field->id) {
            case XRP_UINT32_TRANSFER_RATE:
            case XRP_UINT32_QUALITY_IN:
            case XRP_UINT32_QUALITY_OUT:
                return true;
            default:
                return false;
        }
    } else {
        return false;
    }
}

void remove_redundant_decimals(field_value_t* dst) {
    size_t end = strlen(dst->buf);
    while (end > 0) {
        char c = dst->buf[end];
        if (c == '0' || c == '\0') {
            // Redundant character, remove and continue searching
            end--;
            continue;
        } else if (c == '.') {
            // We have reached the end of the decimals, break at next char
            end--;
            break;
        } else {
            // We have reached a non-zero decimal, break at current char
            break;
        }
    }

    dst->buf[end + 1] = '\0';
}

static void format_percentage_internal(field_value_t* dst, uint32_t value) {
    unsigned int decimal_part = value % DENOMINATOR;
    unsigned int integer_part = (value - decimal_part) / DENOMINATOR;

    snprintf(dst->buf, sizeof(dst->buf), "%u.%07u", integer_part, decimal_part);
    remove_redundant_decimals(dst);

    size_t total_length = strlen(dst->buf);
    strncpy(dst->buf + total_length, " %", sizeof(dst->buf) - total_length);
}

static void format_transfer_rate(field_value_t* dst, uint32_t value) {
    if (value == 0) {
        strncpy(dst->buf, "0 %", sizeof(dst->buf));
    } else if (value < 1000000000) {
        strncpy(dst->buf, "Invalid value", sizeof(dst->buf));
    } else {
        format_percentage_internal(dst, value - 1000000000);
    }
}

static void format_quality(field_value_t* dst, uint32_t value) {
    if (value == 0) {
        strncpy(dst->buf, "100 %", sizeof(dst->buf));
    } else {
        format_percentage_internal(dst, value);
    }
}

// TransferFee is in units of 0.001 %, so 50000 is 50 %
void format_transfer_fee(field_t* field, field_value_t* dst) {
    uint16_t value = field->data.u16;

    snprintf(dst->buf, sizeof(dst->buf), "%u.%03u", value / 1000u,
             value % 1000u);
    remove_redundant_decimals(dst);

    size_t total_length = strlen(dst->buf);
    strncpy(dst->buf + total_length, " %", sizeof(dst->buf) - total_length);
}

void format_percentage(field_t* field, field_value_t* dst) {
    uint32_t value = field->data.u32;

    if (field->id == XRP_UINT32_TRANSFER_RATE) {
        format_transfer_rate(dst, value);
    } else {
        format_quality(dst, value);
    }
}
