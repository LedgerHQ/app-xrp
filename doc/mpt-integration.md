<!-- markdownlint-disable MD013 -->

# XRP app: MPT integration spec

**Status:** Draft for discussion.

Tracking: [B2CA-2748](https://ledgerhq.atlassian.net/browse/B2CA-2748), [GitHub milestone](https://github.com/LedgerHQ/app-xrp-dev/milestone/2).

This document is the interface between the XRP device app and the wallet side (Ledger Wallet, DMK, CAL). It gives the commands, the data formats and the screens for Multi-Purpose Tokens (MPT).

## 1. Scope

In scope: the MPTokensV1 amendment ([XLS-33](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens)).

- The transactions `MPTokenIssuanceCreate`, `MPTokenIssuanceDestroy`, `MPTokenIssuanceSet` and `MPTokenAuthorize`.
- `Payment` and `Clawback` with an MPT amount.

Devices: Nano S Plus, Nano X, Stax, Flex and Apex P. The Nano S is not supported.

Out of scope:

- Credentials (tracked in a separate ticket).
- MPTokensV2 (MPT trading on the DEX), DynamicMPT, and the fields of other amendments, for example `DomainID`. If a transaction contains such a field, the app uses blind signing.

## 2. Terms

| Term          | Meaning                                                                                                                                            |
| ------------- | -------------------------------------------------------------------------------------------------------------------------------------------------- |
| MPT           | Multi-Purpose Token. A token on the XRPL that an issuer account creates with `MPTokenIssuanceCreate`.                                              |
| Issuance ID   | 24-byte ID of one MPT: the 4-byte account sequence of the creation transaction (big-endian), then the 20-byte issuer account ID.                   |
| AssetScale    | Position of the decimal point. Displayed value = raw value / 10^AssetScale. It is stored in the `MPTokenIssuance` ledger object, not in a Payment. |
| Descriptor    | Token data (ticker, AssetScale, issuance ID) that Ledger signs. The wallet sends it to the app before the transaction.                             |
| CAL           | Crypto Assets List. The Ledger server that stores trusted token data and signed descriptors.                                                       |
| DMK           | Device Management Kit. The Ledger library that sends commands to the device.                                                                       |
| PKI           | Ledger Public Key Infrastructure. A certificate signed by the Ledger root key gives the public key that checks descriptor signatures.              |
| Blind signing | The app shows the transaction hash and not the fields. The user must enable it in the app settings.                                                |

## 3. MPT amount format

An MPT amount has 33 bytes:

| Offset | Size | Content                                                                |
| ------ | ---- | ---------------------------------------------------------------------- |
| 0      | 1    | `0x60`. Bit 7 = 0 (not an IOU), bit 6 = 1 (positive), bit 5 = 1 (MPT). |
| 1      | 8    | Raw value, unsigned 64-bit, big-endian                                 |
| 9      | 24   | Issuance ID                                                            |

An XRP amount has 8 bytes, and its bit 5 is 0. The app uses bit 5 to know the amount type. Reference: [xrpl.org binary format](https://xrpl.org/docs/references/protocol/binary-format#amount-fields).

Example: 12.34 USDX (raw value 1234, AssetScale 2) of issuance `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC`:

```text
60 00000000000004D2 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

## 4. Transactions and screens

### 4.1 Field codes

Values from [xrpl.js `definitions.json`](https://github.com/XRPLF/xrpl.js/blob/main/packages/ripple-binary-codec/src/enums/definitions.json).

| Field               | Type (code)   | Field code | Field ID bytes |
| ------------------- | ------------- | ---------- | -------------- |
| `Amount`            | Amount (6)    | 1          | `61`           |
| `SendMax`           | Amount (6)    | 9          | `69`           |
| `DeliverMin`        | Amount (6)    | 10         | `6A`           |
| `TransferFee`       | UInt16 (1)    | 4          | `14`           |
| `MaximumAmount`     | UInt64 (3)    | 24         | `30 18`        |
| `MPTokenMetadata`   | Blob (7)      | 30         | `70 1E`        |
| `Holder`            | AccountID (8) | 11         | `8B`           |
| `AssetScale`        | UInt8 (16)    | 5          | `05 10`        |
| `MPTokenIssuanceID` | Hash192 (21)  | 1          | `01 15`        |

| Transaction              | Type code |
| ------------------------ | --------- |
| `Payment`                | 0         |
| `Clawback`               | 30        |
| `MPTokenIssuanceCreate`  | 54        |
| `MPTokenIssuanceDestroy` | 55        |
| `MPTokenIssuanceSet`     | 56        |
| `MPTokenAuthorize`       | 57        |

### 4.2 Common fields

All the examples in this document use the Speculos default seed. The account at `44'/144'/0'/0'/0` is `rTooLkitCksh5mQa67eaa2JaWHDBnHkpy`. This account is also the issuer of the example MPT, with the issuance ID `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC` (ticker USDX, AssetScale 2).

The fields below are in every transaction. The app handles them as it does today ([`xrpapp.asc`](xrpapp.asc), [xrpl.org common fields](https://xrpl.org/docs/references/protocol/transactions/common-fields)). The tables in 4.3 to 4.8 do not repeat them.

| Field             | Field ID bytes | Type         | Required | Screen               |
| ----------------- | -------------- | ------------ | -------- | -------------------- |
| `TransactionType` | `12`           | UInt16       | Yes      | Transaction type     |
| `Flags`           | `22`           | UInt32       | No       | See each transaction |
| `Sequence`        | `24`           | UInt32       | Yes      | Not shown            |
| `Fee`             | `68`           | Amount (XRP) | Yes      | Fee                  |
| `SigningPubKey`   | `73`           | Blob         | Yes      | Not shown            |
| `Account`         | `81`           | AccountID    | Yes      | Account              |
| `Memos`           | `F9`           | STArray      | No       | Memo                 |

The screen lists in 4.3 to 4.8 give only the MPT screens, in their order. The common screens (Transaction type, Account, Fee) come as today.
> [!NOTE]
> These screen lists are a first version. We will replace them with the Ragger snapshots when each slice is done.

Rules for all MPT transactions:

- **Amount:** the app divides the raw value by 10^AssetScale and removes the trailing zeros. Example: raw value 1234 with AssetScale 2 shows `12.34`.
- **Issuer:** the app takes bytes 4 to 23 of the issuance ID and shows them as an r-address.
- **Descriptor match:** a descriptor matches when its TUID has the same issuance ID as the transaction.
- **Unknown fields:** if a transaction contains a field that is not in its table or in the common fields, the app uses blind signing.

### 4.3 Payment

Reference: [xrpl.org Payment](https://xrpl.org/docs/references/protocol/transactions/types/payment).

The table gives only the fields that change for MPT. The other Payment fields (`DestinationTag`, `InvoiceID`, `SourceTag`, and others) work as today.

| Field         | Field ID bytes | Type                   | Required | Screen                                   |
| ------------- | -------------- | ---------------------- | -------- | ---------------------------------------- |
| `Amount`      | `61`           | Amount (MPT, 33 bytes) | Yes      | Amount, Issuer                           |
| `SendMax`     | `69`           | Amount (MPT, 33 bytes) | No       | Max amount                               |
| `DeliverMin`  | `6A`           | Amount (MPT, 33 bytes) | No       | Min amount                               |
| `Destination` | `83`           | AccountID              | Yes      | Destination                              |
| `Flags`       | `22`           | UInt32                 | No       | "Partial payment" if `0x00020000` is set |

> [!IMPORTANT]
> **Descriptor: required.** The MPT amount has only a raw integer and an issuance ID. The app needs the ticker and the AssetScale from the descriptor to show `12.34 USDX`. Without a valid descriptor, the app uses blind signing.

Each MPT amount in `Amount`, `SendMax` and `DeliverMin` must match the stored descriptor. If one does not match, the app uses blind signing. With MPTokensV1, rippled requires the same MPT in `Amount` and `SendMax` (see the MPTokensV2 check in `preflight` of [`Payment.cpp`](https://github.com/XRPLF/rippled/blob/develop/src/libxrpl/tx/transactors/payment/Payment.cpp)), so one descriptor is sufficient.

Screens:

```text
Amount       12.34 USDX
Issuer       rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Destination  rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
```

Example:

```json
{
  "TransactionType": "Payment",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "Destination": "rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh",
  "Amount": {
    "mpt_issuance_id": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
    "value": "1234"
  },
  "Fee": "12",
  "Flags": 0,
  "Sequence": 6,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

### 4.4 Clawback

Reference: [xrpl.org Clawback](https://xrpl.org/docs/references/protocol/transactions/types/clawback). The issuer takes back tokens from a holder.

| Field    | Field ID bytes | Type                   | Required    | Screen         |
| -------- | -------------- | ---------------------- | ----------- | -------------- |
| `Amount` | `61`           | Amount (MPT, 33 bytes) | Yes         | Amount, Issuer |
| `Holder` | `8B`           | AccountID              | Yes for MPT | Holder         |

> [!IMPORTANT]
> **Descriptor: required**, for the same reason as Payment. Without a valid descriptor, the app uses blind signing.

Screens:

```text
Amount  5 USDX
Issuer  rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Holder  rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
```

Example:

```json
{
  "TransactionType": "Clawback",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "Amount": {
    "mpt_issuance_id": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
    "value": "500"
  },
  "Holder": "rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh",
  "Fee": "12",
  "Flags": 0,
  "Sequence": 6,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

### 4.5 MPTokenAuthorize

Reference: [xrpl.org MPTokenAuthorize](https://xrpl.org/docs/references/protocol/transactions/types/mptokenauthorize). A holder uses it to accept an MPT. An issuer uses it (with `Holder`) to allow a holder.

| Field               | Field ID bytes | Type      | Required | Screen                                            |
| ------------------- | -------------- | --------- | -------- | ------------------------------------------------- |
| `MPTokenIssuanceID` | `01 15`        | Hash192   | Yes      | Token (with descriptor), Issuance ID              |
| `Holder`            | `8B`           | AccountID | No       | Holder                                            |
| `Flags`             | `22`           | UInt32    | No       | "Unauthorize" if `0x01` (tfMPTUnauthorize) is set |

**Descriptor: optional.** The transaction has no amount, so the app can show all the fields without a descriptor. With a matching descriptor, the app also shows the ticker.

Screens with a descriptor:

```text
Token        USDX
Issuance ID  000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
Holder       rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
```

Screens without a descriptor: the same, without the "Token" line.

Example:

```json
{
  "TransactionType": "MPTokenAuthorize",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "MPTokenIssuanceID": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
  "Holder": "rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh",
  "Fee": "12",
  "Flags": 0,
  "Sequence": 6,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

### 4.6 MPTokenIssuanceSet

Reference: [xrpl.org MPTokenIssuanceSet](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuanceset). The issuer locks or unlocks the token, for all holders or for one holder.

| Field               | Field ID bytes | Type      | Required | Screen                                                         |
| ------------------- | -------------- | --------- | -------- | -------------------------------------------------------------- |
| `MPTokenIssuanceID` | `01 15`        | Hash192   | Yes      | Token (with descriptor), Issuance ID                           |
| `Holder`            | `8B`           | AccountID | No       | Holder                                                         |
| `Flags`             | `22`           | UInt32    | No       | "Lock" if `0x01` (tfMPTLock), "Unlock" if `0x02` (tfMPTUnlock) |

**Descriptor: optional**, for the same reason as MPTokenAuthorize.

Screens with a descriptor:

```text
Token        USDX
Issuance ID  000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
Holder       rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
Action       Lock
```

Example:

```json
{
  "TransactionType": "MPTokenIssuanceSet",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "MPTokenIssuanceID": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
  "Holder": "rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh",
  "Fee": "12",
  "Flags": 1,
  "Sequence": 6,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

### 4.7 MPTokenIssuanceDestroy

Reference: [xrpl.org MPTokenIssuanceDestroy](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuancedestroy). The issuer deletes the token. This is possible only when no holder has a balance.

| Field               | Field ID bytes | Type    | Required | Screen                               |
| ------------------- | -------------- | ------- | -------- | ------------------------------------ |
| `MPTokenIssuanceID` | `01 15`        | Hash192 | Yes      | Token (with descriptor), Issuance ID |

**Descriptor: optional**, for the same reason as MPTokenAuthorize.

Screens with a descriptor:

```text
Token        USDX
Issuance ID  000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

Example:

```json
{
  "TransactionType": "MPTokenIssuanceDestroy",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "MPTokenIssuanceID": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
  "Fee": "12",
  "Flags": 0,
  "Sequence": 6,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

### 4.8 MPTokenIssuanceCreate

Reference: [xrpl.org MPTokenIssuanceCreate](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuancecreate). The issuer creates a new MPT. The issuance ID of the new token is the `Sequence` of this transaction plus the `Account`. In the example, `Sequence` 5 gives the issuance ID `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC`.

| Field             | Field ID bytes | Type                 | Required       | Screen                                              |
| ----------------- | -------------- | -------------------- | -------------- | --------------------------------------------------- |
| `AssetScale`      | `05 10`        | UInt8                | No (default 0) | Asset scale                                         |
| `MaximumAmount`   | `30 18`        | UInt64               | No             | Maximum amount (raw value / 10^AssetScale)          |
| `TransferFee`     | `14`           | UInt16               | No             | Transfer fee (unit 0.001 %, so `500` shows `0.5 %`) |
| `MPTokenMetadata` | `70 1E`        | Blob, max 1024 bytes | No             | To be decided (see below)                           |
| `Flags`           | `22`           | UInt32               | No             | Name of each flag that is set                       |

Flags: CanLock `0x02`, RequireAuth `0x04`, CanEscrow `0x08`, CanTrade `0x10`, CanTransfer `0x20`, CanClawback `0x40`.

**Descriptor: not used.** The token does not exist yet, and all the data is in the transaction.

`MPTokenMetadata` is a JSON text in hex ([XLS-89](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema)).
> [!WARNING]
> The screens for `MPTokenMetadata` are **to be decided**. We will select them after a memory study on the Nano X: all the metadata fields, or only the ticker and a hash.

Screens (without the metadata):

```text
Asset scale     2
Maximum amount  1000000
Transfer fee    0.5 %
Flags           Can transfer, Can clawback
```

Example (the metadata is `{"ticker":"USDX","name":"US Dollar X","asset_class":"rwa","asset_subclass":"stablecoin","issuer_name":"Example Issuer"}`):

```json
{
  "TransactionType": "MPTokenIssuanceCreate",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "AssetScale": 2,
  "MaximumAmount": "100000000",
  "TransferFee": 500,
  "MPTokenMetadata": "7B227469636B6572223A2255534458222C226E616D65223A22555320446F6C6C61722058222C2261737365745F636C617373223A22727761222C2261737365745F737562636C617373223A22737461626C65636F696E222C226973737565725F6E616D65223A224578616D706C6520497373756572227D",
  "Fee": "12",
  "Flags": 96,
  "Sequence": 5,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

## 5. Commands

### 5.1 Existing commands

`CLA = E0`. The full description is in [`xrpapp.asc`](xrpapp.asc).

| INS  | Command               |
| ---- | --------------------- |
| `02` | GET_PUBLIC_KEY        |
| `04` | SIGN                  |
| `06` | GET_APP_CONFIGURATION |

### 5.2 New command: PROVIDE_MPT_DESCRIPTOR

| Field | Value                                              |
| ----- | -------------------------------------------------- |
| CLA   | `E0`                                               |
| INS   | `22`                                               |
| P1    | `00`                                               |
| P2    | `00`                                               |
| Lc    | Length of the descriptor (one APDU, max 255 bytes) |
| Data  | Descriptor TLV (section 5.3)                       |

Status words:

| SW     | Meaning                                                                        |
| ------ | ------------------------------------------------------------------------------ |
| `9000` | The app has stored the descriptor.                                             |
| `6A80` | The descriptor is not valid. The app does not store it, and the slot is empty. |
| `6B00` | P1 or P2 is not `00`.                                                          |

> [!IMPORTANT]
> Send `E0 22` just before the SIGN command of the transaction that uses it. The app clears the descriptor when this SIGN ends, so each transaction needs its own `E0 22`.

Behavior:

- The app has one descriptor slot. A new valid descriptor replaces the old one.
- The app clears the slot when the next SIGN ends: after a signature, a rejection or an error.
- The slot is in RAM. The app loses it when it closes.
- The app code keeps the slot in a table of size 1, so that a later version can store 2 descriptors.

The INS value and the flow follow `PROVIDE_TOKEN_INFO` of [app-boilerplate](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c) and the Solana descriptor command in the DMK ([`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)).

### 5.3 Descriptor format

The descriptor uses the [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535) format (v1.1). Each field is a TLV: 1-byte tag, 1-byte length, value. The SDK parser [`tlv_use_case_dynamic_descriptor`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h) reads it.

| Tag  | Name             | Value for XRP                                                          |
| ---- | ---------------- | ---------------------------------------------------------------------- |
| `01` | STRUCTURE_TYPE   | `90`                                                                   |
| `02` | VERSION          | `01`                                                                   |
| `03` | COIN_TYPE        | `00000090` (144, SLIP-44 XRP)                                          |
| `04` | APPLICATION_NAME | `"XRP"`                                                                |
| `05` | TICKER           | 1 to 12 printable ASCII characters (`0x21` to `0x7E`)                  |
| `06` | MAGNITUDE        | AssetScale, 0 to 19                                                    |
| `07` | TUID             | Sub-TLV: tag `10`, length `18`, the 24-byte issuance ID                |
| `08` | SIGNATURE        | DER ECDSA secp256k1 signature, 70 to 72 bytes. Must be the last field. |

The signature covers the SHA-256 hash of all bytes before tag `08`. The key usage of the certificate is COIN_META (`0x08`).

The SDK parser checks the structure type, the version, the application name and the signature. The app also checks the coin type, the ticker, the magnitude and the TUID. If one check fails, the app returns `6A80`.

> [!NOTE]
> The ticker limit (12) and the magnitude limit (19) are first values. We can change them later.

### 5.4 Certificate

Before `E0 22`, the wallet sends the Ledger certificate with `B0 06` (LOAD_CERTIFICATE, `P1 = 08` COIN_META, `P2 = 00`). This is a standard SDK command: the XRP app receives it through the SDK IO layer ([`os_io_default_apdu.c`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/io/src/os_io_default_apdu.c)). The SDK calls the OS function [`os_pki_load_certificate`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h). The OS checks the certificate against the Ledger root key and keeps its public key. The app then checks the descriptor signature with [`check_signature_with_pki`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h).

### 5.5 Examples

How to read the examples:

- `->` is a command that the wallet sends. `<=` is the response of the device.
- The first line of a command is the header: `CLA INS P1 P2 Lc`. The next lines are the data, one field on each line.
- The text after `//` is a comment. It is not part of the bytes.
- All the bytes are in hex. The examples use the accounts and the token of section 4.2.
- `<...>` marks bytes that change with the key or the device.

> [!WARNING]
> In the Ragger tests, the `SigningPartner` of Ragger makes the signature with the test key, and the test certificate is used. Only Speculos accepts the test certificate. Real devices accept only the production certificate and descriptors signed by CAL.

#### 5.5.1 MPT Payment with a valid descriptor

The wallet loads the certificate, sends the descriptor, then sends the Payment of section 4.3. The device shows `12.34 USDX`.

```text
// Step 1: load the Ledger certificate (standard SDK command)
-> B0 06 08 00 <Lc>          // LOAD_CERTIFICATE, P1 = 08 (COIN_META key usage)
   <certificate>             // test certificate for this device
<= 9000                      // the certificate is valid

// Step 2: send the descriptor
-> E0 22 00 00 7F            // PROVIDE_MPT_DESCRIPTOR, 127 bytes of data (with a 71-byte signature)
   01 01 90                  // structure type: dynamic token
   02 01 01                  // version 1
   03 04 00000090            // coin type 144 (XRP)
   04 03 585250              // application name "XRP"
   05 04 55534458            // ticker "USDX"
   06 01 02                  // magnitude (AssetScale) 2
   07 1A                     // TUID, 26 bytes:
      10 18 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC  // issuance ID
   08 47 <signature>         // DER signature, 71 bytes
<= 9000                      // the app has stored the descriptor

// Step 3: sign the transaction
-> E0 04 00 40 9C            // SIGN, P1 = 00 (one APDU), P2 = 40 (secp256k1), 156 bytes
   05 8000002C 80000090 80000000 80000000 00000000  // BIP32 path 44'/144'/0'/0'/0
   12 0000                   // TransactionType: Payment
   22 00000000               // Flags: 0
   24 00000006               // Sequence: 6
   61 60 00000000000004D2    // Amount: MPT, raw value 1234 ...
      000000050511E17DB83BB6F113939D67BC8EA539EDC926FC  // ... of this issuance ID
   68 400000000000000C       // Fee: 12 drops
   73 21 02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67  // SigningPubKey
   81 14 0511E17DB83BB6F113939D67BC8EA539EDC926FC  // Account: rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
   83 14 B5F762798A53D543A014CAF8B297CFF8F2F937E8  // Destination: rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
                             // the device shows "Amount 12.34 USDX", the user approves
<= <DER signature> 9000      // signature of the transaction
```

#### 5.5.2 Invalid descriptor

The wallet sends the descriptor of 5.5.1, but the ticker is changed to "USDY" after the signature. The signature does not match the data, so the app refuses the descriptor.

```text
-> E0 22 00 00 7F            // PROVIDE_MPT_DESCRIPTOR
   01 01 90 02 01 01 03 04 00000090 04 03 585250
   05 04 55534459            // ticker "USDY": changed after the signature
   06 01 02 07 1A 10 18 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
   08 47 <signature>         // signature of the "USDX" descriptor
<= 6A80                      // invalid data: the app does not store the descriptor
```

The app returns `6A80` for each error in the descriptor: a wrong signature, a wrong structure type, version, coin type or application name, a ticker that is not valid, a magnitude above 19, or a TUID that is not valid. After `6A80`, the wallet continues with SIGN as in 5.5.3.

#### 5.5.3 MPT Payment without a descriptor

The wallet sends only the SIGN command of 5.5.1, step 3. The app cannot show the amount, so it uses blind signing.

```text
-> E0 04 00 40 9C            // SIGN: same data as 5.5.1, step 3
   ...
                             // blind signing enabled: the device shows the transaction hash
                             // blind signing disabled: the device shows the blind-signing error screen
<= <DER signature> 9000      // the user approves the blind signing
<= 6985                      // or: the user rejects
```

#### 5.5.4 MPTokenAuthorize with and without a descriptor

For MPTokenAuthorize, the descriptor is optional. It only adds the "Token" screen.

```text
// With a descriptor: send steps 1 and 2 of 5.5.1 first, then:
-> E0 04 00 40 94            // SIGN, P1 = 00 (one APDU), P2 = 40 (secp256k1), 148 bytes
   05 8000002C 80000090 80000000 80000000 00000000  // BIP32 path 44'/144'/0'/0'/0
   12 0039                   // TransactionType: MPTokenAuthorize (57)
   22 00000000               // Flags: 0
   24 00000006               // Sequence: 6
   68 400000000000000C       // Fee: 12 drops
   73 21 02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67  // SigningPubKey
   81 14 0511E17DB83BB6F113939D67BC8EA539EDC926FC  // Account: rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
   8B 14 B5F762798A53D543A014CAF8B297CFF8F2F937E8  // Holder: rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
   01 15 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC  // MPTokenIssuanceID
                             // screens: Token USDX, Issuance ID, Holder
<= <DER signature> 9000

// Without a descriptor: send only the same SIGN command
-> E0 04 00 40 94            // same data as above
   ...
                             // screens: Issuance ID, Holder (no "Token" screen, no blind signing)
<= <DER signature> 9000
```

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

| Case                                                        | Result                                                                              |
| ----------------------------------------------------------- | ----------------------------------------------------------------------------------- |
| CAL has no descriptor                                       | The DMK does not send `E0 22`. The app uses blind signing for Payment and Clawback. |
| The app returns `6A80`                                      | The DMK sends the transaction. The app uses blind signing for Payment and Clawback. |
| Blind signing is disabled and no valid descriptor is stored | The app shows the existing blind-signing error screen.                              |
| The user rejects                                            | The app returns `6985` and clears the slot.                                         |

> [!CAUTION]
> If blind signing is disabled in the app settings, the user cannot sign an MPT Payment or Clawback without a valid descriptor.

## 7. Test vector

This vector is the descriptor of section 5.5.1: USDX, AssetScale 2, issuance `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC` (issuer `rTooLkitCksh5mQa67eaa2JaWHDBnHkpy`, sequence 5).

Signed part (54 bytes, all the bytes before tag `08`):

```text
0101900201010304000000900403585250050455534458060102071A1018000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

SHA-256 of the signed part (the device checks the signature against this hash):

```text
FE3CAB3878FBFE490C6A78DB4FC2F2FEBDF66892C0A5BA526AA0433708F3A82B
```

The signature is deterministic (RFC 6979), so the Ragger test key always gives the same signature for these bytes.

Serialized Payment of section 4.3 (the SIGN data after the BIP32 path, 135 bytes):

```text
12000022000000002400000006616000000000000004D2000000050511E17DB83BB6F113939D67BC8EA539EDC926FC68400000000000000C732102B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E6781140511E17DB83BB6F113939D67BC8EA539EDC926FC8314B5F762798A53D543A014CAF8B297CFF8F2F937E8
```

## 8. References

- [XLS-33 MPT](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens), [XLS-89 MPT metadata](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema)
- [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535), [Solana descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5774966935), [Stellar descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5979766789)
- SDK: [`tlv_use_case_dynamic_descriptor.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h), [`ledger_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h), [`os_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h)
- [app-boilerplate `provide_token_info.c`](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c)
- DMK: [`LoadCertificateCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/device-management-kit/src/api/command/os/LoadCertificateCommand.ts), [`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)
