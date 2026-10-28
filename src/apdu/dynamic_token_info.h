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

#pragma once

#include "tlv_use_case_dynamic_descriptor.h"
#include "constants.h"

#define MAX_DYNAMIC_TOKEN_INFO_POOL_SIZE 2

typedef struct dynamic_token_info_s {
    bool received;                               ///< True if valid TLV descriptor received and verified
    uint8_t issuance_id[MPT_ISSUANCE_ID_LEN];    ///< 24-byte issuance ID extracted from TUID
    char ticker[MAX_MPT_TICKER_SIZE + 1];        ///< MPT ticker
    uint8_t scale;                               ///< Number of decimals (asset scale) from magnitude field
} dynamic_token_info_t;

typedef struct dynamic_token_info_pool_s {
    dynamic_token_info_t entries[MAX_DYNAMIC_TOKEN_INFO_POOL_SIZE];
    size_t count;
} dynamic_token_info_pool_t;

extern dynamic_token_info_pool_t g_dynamic_token_info;

void reset_dynamic_token_info(void);

// Set the dynamic token information. Returns 0 on success, -1 on failure.
int dynamic_token_info_set(dynamic_token_info_t info);

// Returns the symbol (ticker) of the dynamic token if the issuance ID matches.
const char *get_dynamic_token_symbol(const uint8_t *issuance_id);

// Returns the asset scale (decimals) for the token if the issuance ID matches.
int get_dynamic_token_scale(const uint8_t *issuance_id);
