/*******************************************************************************
 *   XRP Wallet
 *   (c) 2026 Ledger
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

#include "provide_mpt_descriptor.h"

#include <ctype.h>
#include <os.h>
#include <status_words.h>
#include <stdint.h>
#include <string.h>

#include "constants.h"
#include "dynamic_token_info.h"
#include "globals.h"
#include "io.h"
#include "ledger_pki.h"
#include "macros.h"
#include "os_pki.h"
#include "tlv_use_case_dynamic_descriptor.h"

#define XRP_SLIP_44_VALUE 144  // 0x90
#define XRP_SLIP_44_VALUE_HARDENED (0x80000000 | XRP_SLIP_44_VALUE)

// https://ledgerhq.atlassian.net/wiki/spaces/~624b62984fe01d006ba98a93/pages/5603262535/Token+Dynamic+Descriptor

/**
 * @brief TUID data structure for parsing
 *
 * The output structure of the TUID TLV parser that will be filled by our
 * handlers
 */
typedef struct tlv_TUID_data_s {
    TLV_reception_t received_tags;
    buffer_t issuance_id;
} tlv_TUID_data_t;

/**
 * @brief Handler for TOKEN_ADDRESS tag in TUID
 *
 * Function is of tlv_handler_cb_t type
 */
static bool handle_tuid_issuance_id(const tlv_data_t* data,
                                    tlv_TUID_data_t* tlv_TUID_data) {
    PRINTF("Handling TUID ISSUANCE_ID tag\n");
    // Issuance ID must be exactly 32 bytes (ISSUANCE_ID_LEN)
    return get_buffer_from_tlv_data(data,
                                    // output of the helper
                                    &tlv_TUID_data->issuance_id,
                                    // Min address length
                                    MPT_ISSUANCE_ID_LEN,
                                    // Max address length
                                    MPT_ISSUANCE_ID_LEN);
}

// clang-format off
#define TUID_TLV_TAGS(X)                                                            \
    X(0x10, TAG_ISSUANCE_ID,         handle_tuid_issuance_id,    ENFORCE_UNIQUE_TAG) \
// clang-format on

// Use SDK macro to generate TUID parser function
// This creates:
// parse_dynamic_token_tuid(const buffer_t *payload, void *tlv_out,
// TLV_reception_t *received) The parser strictly validates that only defined
// tags are present
DEFINE_TLV_PARSER(TUID_TLV_TAGS, NULL, parse_dynamic_token_tuid)

/**
 * @brief Validate coin type matches boilerplate's SLIP-44 value
 *
 * Accepts both non-hardened (0x8001) and hardened (0x80008001) forms.
 *
 * @param[in] coin_type Coin type from TLV descriptor
 * @return true if coin type is valid
 */
static bool validate_coin_type(uint32_t coin_type) {
    return coin_type == XRP_SLIP_44_VALUE ||
           coin_type == XRP_SLIP_44_VALUE_HARDENED;
}

// Ticker: 1 to MAX_MPT_TICKER_SIZE printable ASCII characters (0x21 to 0x7E)
static bool validate_ticker(const char* ticker, size_t max_len) {
    size_t len = strnlen(ticker, max_len);
    if (len == 0 || len > MAX_MPT_TICKER_SIZE) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (ticker[i] < 0x21 || ticker[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

// An invalid descriptor also deletes the descriptors stored before
static int reject_descriptor(void) {
    reset_dynamic_token_info();
    return io_send_sw(SWO_INCORRECT_DATA);
}

int handle_provide_mpt_descriptor(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                                  uint8_t data_length) {
    if (p1 != 0 || p2 != 0) {
        return io_send_sw(SWO_WRONG_P1_P2);
    }

    if (!work_buffer) {
        return reject_descriptor();
    }

    buffer_t buf;
    buf.ptr = work_buffer;
    buf.size = data_length;
    buf.offset = 0;

    dynamic_token_info_t new_entry = {0};

    // Parse and validate TLV descriptor using SDK function
    // This performs:
    //   1. TLV structure parsing (all 8 tags)
    //   2. Signature verification via PKI
    //   (CERTIFICATE_PUBLIC_KEY_USAGE_COIN_META)
    //   3. Version check
    //   4. Application name validation
    tlv_dynamic_descriptor_out_t tlv_output = {0};
    tlv_dynamic_descriptor_status_t status =
        tlv_use_case_dynamic_descriptor(&buf, &tlv_output);

    if (status != TLV_DYNAMIC_DESCRIPTOR_SUCCESS) {
        PRINTF("Failed to parse TLV descriptor: status=0x%x\n", status);
        return reject_descriptor();
    }

    PRINTF("TLV descriptor parsed successfully\n");
    PRINTF("  Version: %d\n", tlv_output.version);
    PRINTF("  Coin type: 0x%08x\n", tlv_output.coin_type);
    PRINTF("  Ticker: %s\n", tlv_output.ticker);
    PRINTF("  Magnitude (decimals): %d\n", tlv_output.magnitude);

    // Validate coin type matches SLIP-44 value
    if (!validate_coin_type(tlv_output.coin_type)) {
        PRINTF("Invalid coin type - expected 0x%08x or 0x%08x, got 0x%08x\n",
               XRP_SLIP_44_VALUE, XRP_SLIP_44_VALUE_HARDENED,
               tlv_output.coin_type);
        return reject_descriptor();
    }

    if (!validate_ticker(tlv_output.ticker, sizeof(tlv_output.ticker))) {
        PRINTF("Invalid ticker\n");
        return reject_descriptor();
    }

    if (tlv_output.magnitude > MAX_MPT_SCALE) {
        PRINTF("Invalid magnitude %d\n", tlv_output.magnitude);
        return reject_descriptor();
    }

    // Parse TUID (Token Unique IDentifier) sub-TLV
    // We call the function crafted by the Macro
    tlv_TUID_data_t tlv_TUID_data = {0};
    if (!parse_dynamic_token_tuid(&tlv_output.TUID, &tlv_TUID_data,
                                  &tlv_TUID_data.received_tags)) {
        PRINTF("Failed to parse TUID sub-TLV\n");
        return reject_descriptor();
    }

    // Verify that the required TAG_TOKEN_ADDRESS was received in the TUID
    if (!TLV_CHECK_RECEIVED_TAGS(tlv_TUID_data.received_tags,
                                 TAG_ISSUANCE_ID)) {
        PRINTF("Error: missing required ISSUANCE_ID in TUID\n");
        return reject_descriptor();
    }

    new_entry.received = true;
    memcpy(new_entry.issuance_id, tlv_TUID_data.issuance_id.ptr,
           MPT_ISSUANCE_ID_LEN);
    strncpy(new_entry.ticker, tlv_output.ticker, MAX_MPT_TICKER_SIZE);
    new_entry.scale = tlv_output.magnitude;

    // Copy validated token metadata to global storage
    if (dynamic_token_info_set(new_entry) != 0) {
        PRINTF("Descriptor pool is full\n");
        return io_send_sw(SWO_INSUFFICIENT_MEMORY);
    }

    return io_send_sw(SWO_SUCCESS);
}
