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

#include "general.h"

#include <string.h>

#include "amount.h"
#include "ascii_strings.h"
#include "flags.h"
#include "fmt.h"
#include "limitations.h"
#include "percentage.h"
#include "readers.h"
#include "sign_transaction.h"
#include "time.h"
#include "transaction_types.h"
#include "xrp_helpers.h"

void uint8_formatter(field_t* field, field_value_t* dst) {
    snprintf(dst->buf, sizeof(dst->buf), "%u", field->data.u8);
}

static const char* resolve_transaction_name(uint16_t value) {
    switch (value) {
        case TRANSACTION_INVALID:
            return "Sign In";
        case TRANSACTION_PAYMENT:
            return "Payment";
        case TRANSACTION_ESCROW_CREATE:
            return "Create Escrow";
        case TRANSACTION_ESCROW_FINISH:
            return "Finish Escrow";
        case TRANSACTION_ACCOUNT_SET:
            return "Account Setting";
        case TRANSACTION_ESCROW_CANCEL:
            return "Cancel Escrow";
        case TRANSACTION_SET_REGULAR_KEY:
            return "Set Regular Key";
        case TRANSACTION_OFFER_CREATE:
            return "Create Offer";
        case TRANSACTION_OFFER_CANCEL:
            return "Cancel Offer";
        case TRANSACTION_TICKET_CREATE:
            return "Ticket Create";
        case TRANSACTION_TICKET_CANCEL:
            return "Ticket Cancel";
        case TRANSACTION_SIGNER_LIST_SET:
            return "Set Signer List";
        case TRANSACTION_PAYMENT_CHANNEL_CREATE:
            return "Create Channel";
        case TRANSACTION_PAYMENT_CHANNEL_FUND:
            return "Fund Channel";
        case TRANSACTION_PAYMENT_CHANNEL_CLAIM:
            return "Channel Claim";
        case TRANSACTION_CHECK_CREATE:
            return "Create Check";
        case TRANSACTION_CHECK_CASH:
            return "Cash Check";
        case TRANSACTION_CHECK_CANCEL:
            return "Cancel Check";
        case TRANSACTION_DEPOSIT_PREAUTH:
            return "Preauth. Deposit";
        case TRANSACTION_TRUST_SET:
            return "Set Trust Line";
        case TRANSACTION_ACCOUNT_DELETE:
            return "Delete Account";
        case TRANSACTION_NFTOKEN_MINT:
            return "NFToken Mint";
        case TRANSACTION_NFTOKEN_BURN:
            return "NFToken Burn";
        case TRANSACTION_NFTOKEN_CREATE_OFFER:
            return "NFToken Create Offer";
        case TRANSACTION_NFTOKEN_CANCEL_OFFER:
            return "NFToken Cancel Offer";
        case TRANSACTION_NFTOKEN_ACCEPT_OFFER:
            return "NFToken Accept Offer";
        case TRANSACTION_CLAWBACK:
            return "Clawback";
        case TRANSACTION_AMM_CREATE:
            return "AMM Create";
        case TRANSACTION_AMM_DEPOSIT:
            return "AMM Deposit";
        case TRANSACTION_AMM_WITHDRAW:
            return "AMM Withdraw";
        case TRANSACTION_AMM_VOTE:
            return "AMM Vote";
        case TRANSACTION_AMM_BID:
            return "AMM Bid";
        case TRANSACTION_AMM_DELETE:
            return "AMM Delete";
        case TRANSACTION_MPTOKEN_ISSUANCE_CREATE:
            return "MPToken Issuance Create";
        case TRANSACTION_MPTOKEN_ISSUANCE_DESTROY:
            return "MPToken Issuance Destroy";
        case TRANSACTION_MPTOKEN_ISSUANCE_SET:
            return "MPToken Issuance Set";
        case TRANSACTION_MPTOKEN_AUTHORIZE:
            return "MPToken Authorize";
        case TRANSACTION_CREDENTIAL_CREATE:
            return "Credential Create";
        case TRANSACTION_CREDENTIAL_ACCEPT:
            return "Credential Accept";
        case TRANSACTION_CREDENTIAL_DELETE:
            return "Credential Delete";
        default:
            return "Unknown";
    }
}

void uint16_formatter(field_t* field, field_value_t* dst) {
    uint16_t value = field->data.u16;

    if (is_transaction_type_field(field)) {
        const char* name = resolve_transaction_name(value);
        strncpy(dst->buf, name, sizeof(dst->buf));
    } else if (field->id == XRP_UINT16_TRANSFER_FEE) {
        format_transfer_fee(field, dst);
    } else {
        snprintf(dst->buf, sizeof(dst->buf), "%u", value);
    }
}

// AssetScale of the transaction, or 0 if it has none. AssetScale comes after
// MaximumAmount in the serialized transaction, so the parser does not know it
// yet when it reads MaximumAmount. All fields are parsed when they are shown.
static uint8_t get_asset_scale(void) {
    for (uint8_t i = 0; i < parse_context.result.num_fields; i++) {
        const field_t* field = &parse_context.result.fields[i];
        if (field->data_type == STI_UINT8 &&
            field->id == XRP_UINT8_ASSET_SCALE && field->object_depth == 0) {
            return field->data.u8;
        }
    }
    return 0;
}

void uint64_formatter(field_t* field, field_value_t* dst) {
    uint64_t value = read_unsigned64(field->data.ptr);

    // MaximumAmount is in the smallest unit of the MPT: show it in tokens
    if (field->id == XRP_UINT64_MPTOKEN_MAXIMUM_AMOUNT &&
        format_mpt_value(value, get_asset_scale(), dst->buf,
                         sizeof(dst->buf)) == 0) {
        return;
    }

    // uint64_t is unsigned long on 64-bit hosts (unit tests, fuzzer)
    snprintf(dst->buf, sizeof(dst->buf), "%llu", (unsigned long long)value);
}

void uint32_formatter(field_t* field, field_value_t* dst) {
    if (is_flag(field)) {
        format_flags(field, dst);
    } else if (is_time(field)) {
        format_time(field, dst);
    } else if (is_time_delta(field)) {
        format_time_delta(field, dst);
    } else if (is_percentage(field)) {
        format_percentage(field, dst);
    } else {
        uint32_t value = field->data.u32;
        snprintf(dst->buf, sizeof(dst->buf), "%u", value);
    }
}

void hash_formatter128(field_t* field, field_value_t* dst) {
    read_hex(dst->buf, sizeof(dst->buf), field->data.hash128->buf,
             sizeof(field->data.hash128->buf));
}

void hash_formatter192(field_t* field, field_value_t* dst) {
    read_hex(dst->buf, sizeof(dst->buf), field->data.hash192->buf,
             sizeof(field->data.hash192->buf));
}

void hash_formatter256(field_t* field, field_value_t* dst) {
    read_hex(dst->buf, sizeof(dst->buf), field->data.hash256->buf,
             sizeof(field->data.hash256->buf));
}

// Fields that can hold text. They show as text when every byte is printable
// ASCII, else as hex with a "0x" prefix, so the user can tell them apart.
static bool is_text_field(field_t* field) {
    switch (field->id) {
        case XRP_VL_DOMAIN:
        case XRP_VL_MEMO_TYPE:
        case XRP_VL_MEMO_FORMAT:
        case XRP_VL_MEMO_DATA:
        case XRP_VL_URI:
        case XRP_VL_MPTOKEN_METADATA:
        case XRP_VL_CREDENTIAL_TYPE:
            return true;
        default:
            return false;
    }
}

void blob_formatter(field_t* field, field_value_t* dst) {
    bool too_long = false;
    size_t max_size = sizeof(dst->buf) - 1;
    bool text_field = is_text_field(field);

    if (text_field && is_purely_ascii(field->data.ptr, field->length, false)) {
        memcpy(dst->buf, field->data.ptr, MIN(max_size, field->length));
        if (field->length > max_size) {
            too_long = true;
        }
    } else if (text_field) {
        memcpy(dst->buf, "0x", 2);
        too_long = !read_hex(dst->buf + 2, max_size - 2, field->data.ptr,
                             field->length);
    } else {
        too_long =
            !read_hex(dst->buf, max_size, field->data.ptr, field->length);
    }
    dst->buf[max_size] = '\x00';

    if (too_long) {
        strncpy(dst->buf + sizeof(dst->buf) - 4, "...", 4);
    }
}

void vector_formatter256(field_t* field, field_value_t* dst) {
    uint16_t count = field->length / XRP_VECTOR256_SIZE;
    snprintf(dst->buf, sizeof(dst->buf), "%d", count);
}

void account_formatter(field_t* field, field_value_t* dst) {
    if (field->data.ptr == NULL) {
        strncpy(dst->buf, "[empty]", sizeof(dst->buf));
        return;
    }

    xrp_account_t* account = field->data.account;
    xrp_address_t* address = (xrp_address_t*)dst->buf;
    uint16_t addr_length =
        xrp_public_key_to_encoded_base58(NULL, account, address, 0);
    dst->buf[addr_length] = '\x00';
}
