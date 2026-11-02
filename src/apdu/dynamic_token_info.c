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

#include "dynamic_token_info.h"

#include <string.h>

#include "os.h"

dynamic_token_info_pool_t g_dynamic_token_info;

void reset_dynamic_token_info(void) {
    explicit_bzero(&g_dynamic_token_info, sizeof(g_dynamic_token_info));
}

// Append a parsed token descriptor to the pool.
// The pool has a fixed maximum size defined by
// MAX_DYNAMIC_TOKEN_INFO_POOL_SIZE. No dynamic allocation as the pool size is
// fixed and small.
int dynamic_token_info_set(dynamic_token_info_t info) {
    if (g_dynamic_token_info.count >= MAX_DYNAMIC_TOKEN_INFO_POOL_SIZE) {
        PRINTF("dynamic_token_info_add: pool full (capacity=%u)\n",
               (unsigned)MAX_DYNAMIC_TOKEN_INFO_POOL_SIZE);
        return -1;
    }

    memcpy(&g_dynamic_token_info.entries[g_dynamic_token_info.count], &info,
           sizeof(dynamic_token_info_t));
    g_dynamic_token_info.count++;
    return 0;
}

// Linear scan over all received entries for a mint. `constrain_kind`
// additionally demands the entry's token program kind, for callers that saw
// which program the instruction called.
static const dynamic_token_info_t* find_entry(const uint8_t* issuance_id) {
    if (issuance_id == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < g_dynamic_token_info.count; i++) {
        if (!g_dynamic_token_info.entries[i].received) {
            continue;
        }
        if (memcmp(g_dynamic_token_info.entries[i].issuance_id, issuance_id,
                   MPT_ISSUANCE_ID_LEN) != 0) {
            continue;
        }
        return &g_dynamic_token_info.entries[i];
    }
    PRINTF("find_entry: no match for issuance_id '%.*H'\n", MPT_ISSUANCE_ID_LEN,
           issuance_id);
    return NULL;
}

const char* get_dynamic_token_symbol(const uint8_t* issuance_id) {
    const dynamic_token_info_t* found = find_entry(issuance_id);
    if (found == NULL) {
        PRINTF("get_dynamic_token_symbol: no match for issuance_id '%.*H'\n",
               MPT_ISSUANCE_ID_LEN, issuance_id);
        return NULL;
    }
    PRINTF("get_dynamic_token_symbol: issuance_id '%.*H' == ticker '%s'\n",
           MPT_ISSUANCE_ID_LEN, found->issuance_id, found->ticker);
    return found->ticker;
}

int get_dynamic_token_scale(const uint8_t* issuance_id) {
    const dynamic_token_info_t* found = find_entry(issuance_id);
    if (found == NULL) {
        PRINTF("get_dynamic_token_scale: no match for issuance_id '%.*H'\n",
               MPT_ISSUANCE_ID_LEN, issuance_id);
        return -1;
    }
    return (int)found->scale;
}
