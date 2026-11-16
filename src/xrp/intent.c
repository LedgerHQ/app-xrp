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

#include "intent.h"

#include <stdio.h>
#include <string.h>

#include "amount.h"
#include "dynamic_token_info.h"
#include "fields.h"
#include "transaction_types.h"

// MPTokenAuthorize flag: the holder opts out, or the issuer revokes a holder
#define TF_MPT_UNAUTHORIZE 0x00000001u

// Intent of the transaction types that need no field to decide it
static const char *get_fixed_intent(uint16_t transaction_type) {
    switch (transaction_type) {
        case TRANSACTION_ACCOUNT_SET:
            return "update an account";
        case TRANSACTION_ACCOUNT_DELETE:
            return "delete an account";
        case TRANSACTION_SET_REGULAR_KEY:
            return "set a regular key";
        case TRANSACTION_SIGNER_LIST_SET:
            return "set a signer list";
        case TRANSACTION_TRUST_SET:
            return "set a trust line";
        case TRANSACTION_OFFER_CREATE:
            return "create an offer";
        case TRANSACTION_OFFER_CANCEL:
            return "cancel an offer";
        case TRANSACTION_ESCROW_CREATE:
            return "create an escrow";
        case TRANSACTION_ESCROW_FINISH:
            return "finish an escrow";
        case TRANSACTION_ESCROW_CANCEL:
            return "cancel an escrow";
        case TRANSACTION_PAYMENT_CHANNEL_CREATE:
            return "open a channel";
        case TRANSACTION_PAYMENT_CHANNEL_FUND:
            return "fund a channel";
        case TRANSACTION_PAYMENT_CHANNEL_CLAIM:
            return "claim a channel";
        case TRANSACTION_CHECK_CREATE:
            return "create a check";
        case TRANSACTION_CHECK_CASH:
            return "cash a check";
        case TRANSACTION_CHECK_CANCEL:
            return "cancel a check";
        case TRANSACTION_TICKET_CREATE:
            return "create tickets";
        case TRANSACTION_TICKET_CANCEL:
            return "cancel a ticket";
        case TRANSACTION_DEPOSIT_PREAUTH:
            return "allow deposits";
        case TRANSACTION_NFTOKEN_MINT:
            return "mint an NFT";
        case TRANSACTION_NFTOKEN_BURN:
            return "burn an NFT";
        case TRANSACTION_NFTOKEN_CREATE_OFFER:
            return "create NFT offer";
        case TRANSACTION_NFTOKEN_CANCEL_OFFER:
            return "cancel NFT offer";
        case TRANSACTION_NFTOKEN_ACCEPT_OFFER:
            return "accept NFT offer";
        case TRANSACTION_CLAWBACK:
            return "claw back tokens";
        case TRANSACTION_AMM_CREATE:
            return "create an AMM";
        case TRANSACTION_AMM_DEPOSIT:
            return "add liquidity";
        case TRANSACTION_AMM_WITHDRAW:
            return "remove liquidity";
        case TRANSACTION_AMM_VOTE:
            return "vote on an AMM";
        case TRANSACTION_AMM_BID:
            return "bid on an AMM";
        case TRANSACTION_AMM_DELETE:
            return "delete an AMM";
        case TRANSACTION_MPTOKEN_ISSUANCE_CREATE:
            return "create a token";
        case TRANSACTION_MPTOKEN_ISSUANCE_SET:
            return "update a token";
        case TRANSACTION_MPTOKEN_ISSUANCE_DESTROY:
            return "destroy a token";
        case TRANSACTION_CREDENTIAL_CREATE:
            return "issue credential";
        case TRANSACTION_CREDENTIAL_ACCEPT:
            return "accept credential";
        case TRANSACTION_CREDENTIAL_DELETE:
            return "delete credential";
        default:
            return "";
    }
}

// Returns the top-level field with this type and ID, or NULL
static const field_t *find_top_level_field(const parseContext_t *context,
                                           uint8_t data_type,
                                           uint8_t field_id) {
    for (uint8_t i = 0; i < context->result.num_fields; i++) {
        const field_t *field = &context->result.fields[i];
        if (field->data_type == data_type && field->id == field_id &&
            field->object_depth == 0) {
            return field;
        }
    }
    return NULL;
}

// "send XRP", "send <ticker>" if a descriptor names the MPT, else "send tokens"
static void get_payment_intent(const parseContext_t *context,
                               char *intent,
                               size_t intent_size) {
    const field_t *amount =
        find_top_level_field(context, STI_AMOUNT, XRP_UINT64_AMOUNT);

    if (amount != NULL && amount->length == XRP_AMOUNT_LEN) {
        snprintf(intent, intent_size, "send XRP");
        return;
    }

    if (amount != NULL && amount->length == MPT_AMOUNT_LEN) {
        // The issuance ID follows the 1-byte MPT indicator and the 8-byte value
        const uint8_t *issuance_id = amount->data.ptr + 9;
        const char *ticker = get_dynamic_token_symbol(issuance_id);
        if (ticker != NULL) {
            snprintf(intent, intent_size, "send %s", ticker);
            return;
        }
    }

    snprintf(intent, intent_size, "send tokens");
}

// The holder opts in or out. The issuer, who sets the Holder field,
// authorizes or revokes a holder.
static const char *get_mpt_authorize_intent(const parseContext_t *context) {
    const field_t *holder =
        find_top_level_field(context, STI_ACCOUNT, XRP_ACCOUNT_MPTOKEN_HOLDER);
    const field_t *flags =
        find_top_level_field(context, STI_UINT32, XRP_UINT32_FLAGS);

    bool is_sent_by_issuer = holder != NULL;
    bool is_unauthorize =
        flags != NULL && (flags->data.u32 & TF_MPT_UNAUTHORIZE) != 0;

    if (is_sent_by_issuer) {
        return is_unauthorize ? "revoke a holder" : "authorize a holder";
    }
    return is_unauthorize ? "opt out of a token" : "opt in to a token";
}

void get_transaction_intent(const parseContext_t *context,
                            char *intent,
                            size_t intent_size) {
    switch (context->transaction_type) {
        case TRANSACTION_PAYMENT:
            get_payment_intent(context, intent, intent_size);
            break;
        case TRANSACTION_MPTOKEN_AUTHORIZE:
            snprintf(intent, intent_size, "%s",
                     get_mpt_authorize_intent(context));
            break;
        default:
            snprintf(intent, intent_size, "%s",
                     get_fixed_intent(context->transaction_type));
            break;
    }
}
