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

#include "sign_transaction.h"

#include <os.h>
#include <os_io_usb.h>
#include <status_words.h>
#include <string.h>

#include "constants.h"
#include "crypto_helpers.h"
#include "dynamic_token_info.h"
#include "global.h"
#include "globals.h"
#include "idle_menu.h"
#include "io.h"
#include "ledger_assert.h"
#include "swap.h"
#include "transaction.h"
#include "xrp_helpers.h"

static const uint8_t prefix_length = 4;
static const uint8_t suffix_length = 20;

static const uint8_t sign_prefix[] = {
    0x53, 0x54, 0x58, 0x00};  // "STX" prefix for single-signature transactions
static const uint8_t sign_prefix_multi[] = {
    0x53, 0x4D, 0x54, 0x00};  // "SMT" prefix for multi-signature transactions

parseContext_t parse_context;

static int send_error(uint16_t sw) {
    reset_transaction_context();
    reset_dynamic_token_info();
    return io_send_sw(sw);
}

int handle_packet_content(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                          uint8_t data_length);

void sign_transaction() {
    uint8_t key_buffer[64];
    cx_ecfp_private_key_t private_key;
    uint32_t info, tx = 0;

    if (sign_state != PENDING_REVIEW) {
        reset_transaction_context();
        display_idle_menu();
        return;
    }

    // Abort if we accidentally end up here again after the transaction has
    // already been signed
    if (parse_context.data == NULL) {
        display_idle_menu();
        return;
    }

    // No IO event until the end label erases the private key
    cx_err_t error = CX_INTERNAL_ERROR;
    CX_CHECK(bip32_derive_init_privkey_256(
        tmp_ctx.transaction_context.curve,
        tmp_ctx.transaction_context.bip32_path,
        tmp_ctx.transaction_context.path_length, &private_key, NULL));

    // Append public key to end of transaction if multi-signing
    if (parse_context.has_empty_pub_key) {
        cx_ecfp_public_key_t public_key;

        xrp_pubkey_t* public_key_data = (xrp_pubkey_t*)key_buffer;
        uint8_t* suffix_data = key_buffer + XRP_PUBKEY_SIZE;

        CX_CHECK(cx_ecfp_generate_pair_no_throw(
            tmp_ctx.transaction_context.curve, &public_key, &private_key, 1));
        xrp_compress_public_key(&public_key, public_key_data);
        CX_CHECK(xrp_public_key_hash160(public_key_data, suffix_data));

        memmove(tmp_ctx.transaction_context.raw_tx +
                    tmp_ctx.transaction_context.raw_tx_length,
                suffix_data, suffix_length);
        tmp_ctx.transaction_context.raw_tx_length += suffix_length;

        explicit_bzero(key_buffer, sizeof(key_buffer));
    }

    if (tmp_ctx.transaction_context.curve == CX_CURVE_256K1) {
        cx_sha512_t hash;
        CX_CHECK(cx_sha512_init_no_throw(&hash));
        CX_CHECK(cx_hash_no_throw(
            &hash.header, CX_LAST, tmp_ctx.transaction_context.raw_tx,
            tmp_ctx.transaction_context.raw_tx_length, key_buffer, 64));
        PRINTF("Hash to sign:\n%.*H\n", 32, key_buffer);

        tx = sizeof(G_io_apdu_buffer);
        CX_CHECK(cx_ecdsa_sign_no_throw(&private_key, CX_RND_RFC6979 | CX_LAST,
                                        CX_SHA256, key_buffer, 32,
                                        G_io_apdu_buffer, &tx, &info));
    } else {
        size_t size;
        CX_CHECK(cx_eddsa_sign_no_throw(
            &private_key, CX_SHA512, tmp_ctx.transaction_context.raw_tx,
            tmp_ctx.transaction_context.raw_tx_length, G_io_apdu_buffer,
            sizeof(G_io_apdu_buffer)));
        CX_CHECK(cx_ecdomain_parameters_length(private_key.curve, &size));
        tx = size * 2;
    }

end:
    explicit_bzero(key_buffer, sizeof(key_buffer));
    explicit_bzero(&private_key, sizeof(private_key));

    // Always reset transaction context after a transaction has been signed
    reset_transaction_context();
    reset_dynamic_token_info();

    LEDGER_ASSERT(error == CX_OK, "signing failed");

    io_send_response_pointer(G_io_apdu_buffer, tx, SWO_SUCCESS);

    if (G_called_from_swap) {
        return;
    }

#ifndef HAVE_NBGL
    // Display back the original UX
    display_idle_menu();
#endif
}

void reject_transaction() {
    if (sign_state != PENDING_REVIEW) {
        reset_transaction_context();
        display_idle_menu();
        return;
    }

    io_send_sw(SWO_CONDITIONS_NOT_SATISFIED);

    if (G_called_from_swap) {
        return;
    }

    // Reset transaction context and display back the original UX
    reset_transaction_context();
    reset_dynamic_token_info();
#ifndef HAVE_NBGL
    display_idle_menu();
#endif
}

bool is_first(uint8_t p1) { return (p1 & P1_MASK_ORDER) == 0; }

bool has_more(uint8_t p1) { return (p1 & P1_MASK_MORE) != 0; }

int handle_first_packet(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                        uint8_t data_length) {
    if (!is_first(p1)) {
        return send_error(SWO_INCORRECT_DATA);
    }

    if (data_length < 1) {
        return send_error(SWO_INCORRECT_DATA);
    }

    // Reset old transaction data that might still remain
    reset_transaction_context();
    parse_context.data = tmp_ctx.transaction_context.raw_tx + prefix_length;

    size_t path_length = work_buffer[0];
    uint32_t* path_parsed = tmp_ctx.transaction_context.bip32_path;

    work_buffer++;
    data_length--;
    if (!parse_bip32_path(work_buffer, path_length, data_length, path_parsed,
                          MAX_BIP32_PATH)) {
        PRINTF("Invalid path\n");
        return send_error(SWO_FUNCTION_NOT_SUPPORTED);
    }

    tmp_ctx.transaction_context.path_length = path_length;
    work_buffer += sizeof(uint32_t) * tmp_ctx.transaction_context.path_length;
    data_length -= sizeof(uint32_t) * tmp_ctx.transaction_context.path_length;

    if (((p2 & P2_SECP256K1) == 0) && ((p2 & P2_ED25519) == 0)) {
        return send_error(SWO_WRONG_P1_P2);
    }
    if (((p2 & P2_SECP256K1) != 0) && ((p2 & P2_ED25519) != 0)) {
        return send_error(SWO_WRONG_P1_P2);
    }
    tmp_ctx.transaction_context.curve =
        (((p2 & P2_ED25519) != 0) ? CX_CURVE_Ed25519 : CX_CURVE_256K1);

    return handle_packet_content(p1, p2, work_buffer, data_length);
}

int handle_subsequent_packet(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                             uint8_t data_length) {
    if (is_first(p1)) {
        return send_error(SWO_INCORRECT_DATA);
    }

    return handle_packet_content(p1, p2, work_buffer, data_length);
}

int handle_packet_content(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                          uint8_t data_length) {
    UNUSED(p2);

    uint16_t total_length = prefix_length + parse_context.length + data_length;
    if (total_length > MAX_RAW_TX) {
        return send_error(SWO_WRONG_LENGTH);
    }

    // Append received data to stored transaction data
    memmove(parse_context.data + parse_context.length, work_buffer,
            data_length);
    parse_context.length += data_length;

    if (has_more(p1)) {
        // Reply to sender with status OK
        sign_state = WAITING_FOR_MORE;
        return io_send_sw(SWO_SUCCESS);
    } else {
        // No more data to receive, finish up and present transaction to user
        sign_state = PENDING_REVIEW;

        tmp_ctx.transaction_context.raw_tx_length =
            prefix_length + parse_context.length;

        // Try to parse the transaction. If the parsing fails an exception is
        // thrown, causing the processing to abort and the transaction context
        // to be reset.
        int exception = parse_tx(&parse_context);
        if (exception && exception != BLIND_SIGN_REQUIRED) {
            return send_error(SWO_NOT_SUPPORTED_ERROR_NO_INFO |
                              (exception & 0x7FF));
        }

        // Set transaction prefix (space has been reserved earlier)
        if (parse_context.has_empty_pub_key) {
            if (tmp_ctx.transaction_context.raw_tx_length + suffix_length >
                MAX_RAW_TX) {
                return send_error(SWO_WRONG_LENGTH);
            }

            memmove(tmp_ctx.transaction_context.raw_tx, sign_prefix_multi,
                    prefix_length);
        } else {
            memmove(tmp_ctx.transaction_context.raw_tx, sign_prefix,
                    prefix_length);
        }

        bool blind_sign = (exception == BLIND_SIGN_REQUIRED);
        review_transaction(&parse_context.result, sign_transaction,
                           reject_transaction, blind_sign);

        return 0;
    }
}

int handle_sign(uint8_t p1, uint8_t p2, uint8_t* work_buffer,
                uint8_t data_length) {
    switch (sign_state) {
        case IDLE:
            return handle_first_packet(p1, p2, work_buffer, data_length);
            break;
        case WAITING_FOR_MORE:
            return handle_subsequent_packet(p1, p2, work_buffer, data_length);
            break;
        default:
            return io_send_sw(SWO_INCORRECT_DATA);
    }
}
