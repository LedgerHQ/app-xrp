<!-- markdownlint-disable MD013 -->

# XRP app: MPT integration spec

**Status:** Draft for discussion. Tracking: [B2CA-2748](https://ledgerhq.atlassian.net/browse/B2CA-2748), [GitHub milestone](https://github.com/LedgerHQ/app-xrp-dev/milestone/2).

This document is the interface between the XRP device app and the wallet side (Ledger Wallet, DMK, CAL). It gives the commands, the data formats and the screens for Multi-Purpose Tokens (MPT).

## 1. Scope

In scope: the MPTokensV1 amendment ([XLS-33](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens)).

- The transactions `MPTokenIssuanceCreate`, `MPTokenIssuanceDestroy`, `MPTokenIssuanceSet` and `MPTokenAuthorize`.
- `Payment` and `Clawback` with an MPT amount.

Devices: Nano S Plus, Nano X, Stax, Flex and Apex P. The Nano S is not supported, because it has no Ledger PKI.

Out of scope:

- Credentials (tracked in a separate ticket).
- MPTokensV2 (MPT trading on the DEX), DynamicMPT, and the fields of other amendments, for example `DomainID`. If a transaction contains such a field, the app uses blind signing.

## 2. Terms

| Term | Meaning |
| --- | --- |
| MPT | Multi-Purpose Token. A token on the XRPL that an issuer account creates with `MPTokenIssuanceCreate`. |
| Issuance ID | 24-byte ID of one MPT: the 4-byte account sequence of the creation transaction (big-endian), then the 20-byte issuer account ID. |
| AssetScale | Position of the decimal point. Displayed value = raw value / 10^AssetScale. It is stored in the `MPTokenIssuance` ledger object, not in a Payment. |
| Descriptor | Token data (ticker, AssetScale, issuance ID) that Ledger signs. The wallet sends it to the app before the transaction. |
| CAL | Crypto Assets List. The Ledger server that stores trusted token data and signed descriptors. |
| DMK | Device Management Kit. The Ledger library that sends commands to the device. |
| PKI | Ledger Public Key Infrastructure. A certificate signed by the Ledger root key gives the public key that checks descriptor signatures. |
| Blind signing | The app shows the transaction hash and not the fields. The user must enable it in the app settings. |

## 3. MPT amount format

An MPT amount has 33 bytes:

| Offset | Size | Content |
| --- | --- | --- |
| 0 | 1 | `0x60`. Bit 7 = 0 (not an IOU), bit 6 = 1 (positive), bit 5 = 1 (MPT). |
| 1 | 8 | Raw value, unsigned 64-bit, big-endian |
| 9 | 24 | Issuance ID |

An XRP amount has 8 bytes, and its bit 5 is 0. The app uses bit 5 to know the amount type. Reference: [xrpl.org binary format](https://xrpl.org/docs/references/protocol/binary-format#amount-fields).

Example: 12.34 USDX (raw value 1234, AssetScale 2) of issuance `00000005B5F762798A53D543A014CAF8B297CFF8F2F937E8`:

```text
60 00000000000004D2 00000005B5F762798A53D543A014CAF8B297CFF8F2F937E8
```

## 4. Transactions and screens

### 4.1 Field codes

Values from [xrpl.js `definitions.json`](https://github.com/XRPLF/xrpl.js/blob/main/packages/ripple-binary-codec/src/enums/definitions.json).

| Field | Type (code) | Field code | Field ID bytes |
| --- | --- | --- | --- |
| `Amount` | Amount (6) | 1 | `61` |
| `SendMax` | Amount (6) | 9 | `69` |
| `DeliverMin` | Amount (6) | 10 | `6A` |
| `TransferFee` | UInt16 (1) | 4 | `14` |
| `MaximumAmount` | UInt64 (3) | 24 | `30 18` |
| `MPTokenMetadata` | Blob (7) | 30 | `70 1E` |
| `Holder` | AccountID (8) | 11 | `8B` |
| `AssetScale` | UInt8 (16) | 5 | `05 10` |
| `MPTokenIssuanceID` | Hash192 (21) | 1 | `01 15` |

| Transaction | Type code |
| --- | --- |
| `Payment` | 0 |
| `Clawback` | 30 |
| `MPTokenIssuanceCreate` | 54 |
| `MPTokenIssuanceDestroy` | 55 |
| `MPTokenIssuanceSet` | 56 |
| `MPTokenAuthorize` | 57 |

### 4.2 Screens

The app shows the fields below, plus the common fields that it shows today (Account, Fee, and others).

| Transaction | Screens | Descriptor |
| --- | --- | --- |
| `Payment` (MPT) | Amount (`12.34 USDX`), Issuer, Destination | Required. Without it, blind signing. |
| `Clawback` (MPT) | Amount, Issuer, Holder | Required. Without it, blind signing. |
| `MPTokenAuthorize` | Token (ticker), Issuance ID, Holder (if present), "Unauthorize" (if flag `0x01`) | Optional |
| `MPTokenIssuanceSet` | Token (ticker), Issuance ID, Holder (if present), "Lock" (flag `0x01`) or "Unlock" (flag `0x02`) | Optional |
| `MPTokenIssuanceDestroy` | Token (ticker), Issuance ID | Optional |
| `MPTokenIssuanceCreate` | Asset scale, Maximum amount, Transfer fee, Flags, Metadata | Not used |

Rules:

- **Amount:** the app divides the raw value by 10^AssetScale and removes the trailing zeros. Example: raw value 1234 with AssetScale 2 shows `12.34`.
- **Issuer:** the app takes bytes 4 to 23 of the issuance ID and shows them as an r-address.
- **Optional descriptor:** if a valid descriptor matches the issuance ID, the app shows the "Token" screen with the ticker. If not, the app does not show the "Token" screen. The issuance ID is always shown.
- **Several MPT amounts:** a Payment can contain an MPT in `Amount`, `SendMax` and `DeliverMin`. Each MPT amount must have the issuance ID of the stored descriptor. If not, the app uses blind signing. With MPTokensV1, rippled requires the same MPT in `Amount` and `SendMax` (see [`Payment.cpp`](https://github.com/XRPLF/rippled/blob/develop/src/libxrpl/tx/transactors/payment/Payment.cpp), MPTokensV2 check in `preflight`), so one descriptor is sufficient.
- **MPTokenIssuanceCreate:**
  - Asset scale: shown as a number.
  - Maximum amount: raw value divided by 10^AssetScale.
  - Transfer fee: the unit is 0.001 %, so `500` shows `0.5 %`.
  - Flags: CanLock `0x02`, RequireAuth `0x04`, CanEscrow `0x08`, CanTrade `0x10`, CanTransfer `0x20`, CanClawback `0x40`. The app shows the name of each flag that is set.
  - Metadata ([XLS-89](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema), JSON, max 1024 bytes): **to be decided**. We will select the screens after a memory study on the Nano X: all the metadata fields, or only the ticker and a hash.

## 5. Commands

### 5.1 Existing commands

`CLA = E0`. The full description is in [`xrpapp.asc`](xrpapp.asc).

| INS | Command |
| --- | --- |
| `02` | GET_PUBLIC_KEY |
| `04` | SIGN |
| `06` | GET_APP_CONFIGURATION |

### 5.2 New command: PROVIDE_MPT_DESCRIPTOR

| Field | Value |
| --- | --- |
| CLA | `E0` |
| INS | `22` |
| P1 | `00` |
| P2 | `00` |
| Lc | Length of the descriptor (one APDU, max 255 bytes) |
| Data | Descriptor TLV (section 5.3) |

Status words:

| SW | Meaning |
| --- | --- |
| `9000` | The app has stored the descriptor. |
| `6A80` | The descriptor is not valid. The app does not store it, and the slot is empty. |
| `6B00` | P1 or P2 is not `00`. |

Behavior:

- The app has one descriptor slot. A new valid descriptor replaces the old one.
- The app clears the slot when the next SIGN ends: after a signature, a rejection or an error.
- The slot is in RAM. The app loses it when it closes.
- The app code keeps the slot in a table of size 1, so that a later version can store 2 descriptors.

The INS value and the flow follow `PROVIDE_TOKEN_INFO` of [app-boilerplate](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c) and the Solana descriptor command in the DMK ([`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)).

### 5.3 Descriptor format

The descriptor uses the [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535) format (v1.1). Each field is a TLV: 1-byte tag, 1-byte length, value. The SDK parser [`tlv_use_case_dynamic_descriptor`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h) reads it.

| Tag | Name | Value for XRP |
| --- | --- | --- |
| `01` | STRUCTURE_TYPE | `90` |
| `02` | VERSION | `01` |
| `03` | COIN_TYPE | `00000090` (144, SLIP-44 XRP) |
| `04` | APPLICATION_NAME | `"XRP"` |
| `05` | TICKER | 1 to 12 printable ASCII characters (`0x21` to `0x7E`) |
| `06` | MAGNITUDE | AssetScale, 0 to 19 |
| `07` | TUID | Sub-TLV: tag `10`, length `18`, the 24-byte issuance ID |
| `08` | SIGNATURE | DER ECDSA secp256k1 signature, 70 to 72 bytes. Must be the last field. |

The signature covers the SHA-256 hash of all bytes before tag `08`. The key usage of the certificate is COIN_META (`0x08`).

The SDK parser checks the structure type, the version, the application name and the signature. The app also checks the coin type, the ticker, the magnitude and the TUID. If one check fails, the app returns `6A80`. The ticker limit (12) and the magnitude limit (19) are first values that we can change later.

### 5.4 Certificate

Before `E0 22`, the wallet sends the Ledger certificate with `B0 06` (LOAD_CERTIFICATE, `P1 = 08` COIN_META, `P2 = 00`). This is a standard SDK command: the XRP app receives it through the SDK IO layer ([`os_io_default_apdu.c`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/io/src/os_io_default_apdu.c)). The SDK calls the OS function [`os_pki_load_certificate`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h). The OS checks the certificate against the Ledger root key and keeps its public key. The app then checks the descriptor signature with [`check_signature_with_pki`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h).

## 6. Integration flow

- **CAL** stores the descriptor of each MPT that Ledger supports. It gives the descriptor through its token endpoint, as for Solana ([Solana descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5774966935), [DMK `HttpTokenDataSource.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/context-module/src/modules/solana/token/data/HttpTokenDataSource.ts)).
- **DMK** reads the issuance ID from the transaction, gets the certificate and the descriptor from CAL, and sends them before the transaction ([`LoadCertificateCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/device-management-kit/src/api/command/os/LoadCertificateCommand.ts)).
- **Ledger Wallet** builds the transaction and asks the DMK to sign it. It does not create or change descriptors.

```text
Wallet -> DMK:    sign this transaction
DMK    -> CAL:    get certificate + descriptor (issuance ID)
DMK    -> device: B0 06  LOAD_CERTIFICATE (standard SDK command, P1 = COIN_META)  <- 9000
DMK    -> device: E0 22  PROVIDE_MPT_DESCRIPTOR                                <- 9000 / 6A80
DMK    -> device: E0 04  SIGN (transaction chunks)                             <- signature / 6985
```

| Case | Result |
| --- | --- |
| CAL has no descriptor | The DMK does not send `E0 22`. The app uses blind signing for Payment and Clawback. |
| The app returns `6A80` | The DMK sends the transaction. The app uses blind signing for Payment and Clawback. |
| Blind signing is disabled and no valid descriptor is stored | The app shows the existing blind-signing error screen. |
| The user rejects | The app returns `6985` and clears the slot. |

## 7. Test vector

Descriptor for USDX, AssetScale 2, issuance `00000005B5F762798A53D543A014CAF8B297CFF8F2F937E8` (issuer `rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh`, sequence 5).

Signed part (54 bytes):

```text
01 01 90
02 01 01
03 04 00000090
04 03 585250
05 04 55534458
06 01 02
07 1A 10 18 00000005B5F762798A53D543A014CAF8B297CFF8F2F937E8
```

SHA-256 of the signed part:

```text
4C6E447F3722E3F18A9A5FF71FB3A910EDAAC11D2D1D3267540F4AB89EED2638
```

The APDU is `E0 22 00 00`, Lc, the signed part, then `08`, the signature length and the DER signature. In the Ragger tests, the `SigningPartner` of Ragger makes the signature with the test key, and `B0 06` sends the test certificate. Only Speculos accepts the test certificate.

Payment that the app shows as "12.34 USDX" with this descriptor:

```json
{
  "TransactionType": "Payment",
  "Account": "<sender>",
  "Destination": "<destination>",
  "Amount": {
    "mpt_issuance_id": "00000005B5F762798A53D543A014CAF8B297CFF8F2F937E8",
    "value": "1234"
  },
  "Fee": "12",
  "Sequence": 1,
  "SigningPubKey": "<sender public key>"
}
```

## 8. References

- [XLS-33 MPT](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens), [XLS-89 MPT metadata](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema)
- [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535), [Solana descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5774966935), [Stellar descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5979766789)
- SDK: [`tlv_use_case_dynamic_descriptor.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h), [`ledger_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h), [`os_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h)
- [app-boilerplate `provide_token_info.c`](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c)
- DMK: [`LoadCertificateCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/device-management-kit/src/api/command/os/LoadCertificateCommand.ts), [`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)
