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

#ifndef LEDGER_APP_XRP_INTENT_H
#define LEDGER_APP_XRP_INTENT_H

#include <stddef.h>

#include "xrp_parse.h"

// Enough for "send " + the longest ticker
#define MAX_INTENT_LEN 40

// Writes what the transaction does, for example "send XRP", into intent.
// Writes an empty string if the transaction type has no intent.
void get_transaction_intent(const parseContext_t *context,
                            char *intent,
                            size_t intent_size);

#endif  // LEDGER_APP_XRP_INTENT_H
