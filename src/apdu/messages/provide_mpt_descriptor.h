/*****************************************************************************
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
 *****************************************************************************/

#pragma once

#include "buffer.h"

/**
 * @brief Handle PROVIDE_MPT_DESCRIPTOR APDU command (INS 0x22)
 *
 *
 * Receives and validates a TLV-encoded dynamic token descriptor from CAL
 * (Crypto Asset List). The TLV payload contains token metadata (ticker, decimals)
 * signed by Ledger's trusted CAL backend, allowing runtime token database knowledge.
 *
 * TLV Structure common for all Ledger applications Dynamic Token:
 *   - Tag 0x01: STRUCTURE_TYPE (1 byte) = 0x90
 *   - Tag 0x02: VERSION (1 byte) = 0x01
 *   - Tag 0x03: COIN_TYPE (4 bytes) = SLIP-44 coin type (see constants.h)
 *   - Tag 0x04: APPLICATION_NAME (variable, checked against APPNAME)
 *   - Tag 0x05: TICKER (variable, ≤50 chars) = e.g., "USDC"
 *   - Tag 0x06: MAGNITUDE (1 byte) = decimals (e.g., 12)
 *   - Tag 0x07: TUID (variable) = app-specific sub-TLV with token address
 *   - Tag 0x08: SIGNATURE (64-72 bytes) = ECDSA signature over tags 0x01-0x07
 *
 * TUID sub-TLV (Tag 0x07) :
 *   - Tag 0x10: ISSUANCE_ID (24 bytes) = token contract address
 *
 * Security:
 *   - Signature verified using PKI with CERTIFICATE_PUBLIC_KEY_USAGE_COIN_META (0x08)
 *   - Coin type must match configured SLIP-44 value (see constants.h)
 *
 * @param[in] p1 APDU P1 parameter (must be 0)
 * @param[in] p2 APDU P2 parameter (must be 0)
 * @param[in] work_buffer Pointer to buffer containing TLV payload
 * @param[in] data_length Length of the TLV payload buffer
 * @return Status word (SWO_SUCCESS on success, SWO_INCORRECT_DATA, SWO_WRONG_P1_P2
 *         or SWO_INSUFFICIENT_MEMORY on failure)
 */
int handle_provide_mpt_descriptor(uint8_t p1,
                                  uint8_t p2,
                                  uint8_t *work_buffer,
                                  uint8_t data_length);
