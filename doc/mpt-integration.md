<!-- markdownlint-disable MD013 MD033 -->

# XRP app: MPT integration spec

**Status:** Draft for discussion.

Tracking: [B2CA-2748](https://ledgerhq.atlassian.net/browse/B2CA-2748), [GitHub milestone](https://github.com/LedgerHQ/app-xrp-dev/milestone/2).

This document is the interface between the XRP device app and the wallet side (Ledger Wallet, DMK, CAL). It gives the commands, the data formats and the displayed fields for Multi-Purpose Tokens (MPT).

## 1. Scope

In scope: the MPTokensV1 amendment ([XLS-33](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens)).

- The transactions `MPTokenIssuanceCreate`, `MPTokenIssuanceDestroy`, `MPTokenIssuanceSet` and `MPTokenAuthorize`.
- `Payment` and `Clawback` with an MPT amount.

Devices: Nano S Plus, Nano X, Stax, Flex and Apex P. The Nano S is not supported.

Out of scope:

- Credentials (tracked in a separate ticket).
- MPTokensV2 (MPT trading on the DEX), DynamicMPT, and the fields of other amendments, for example `DomainID`. If a transaction contains a field of these amendments, the app uses blind signing.

## 2. Terms

| Term | Meaning |
| --- | --- |
| MPT | Multi-Purpose Token. A token on the XRPL that an issuer account creates with `MPTokenIssuanceCreate`. |
| Issuance ID | 24-byte ID of one MPT: the `Sequence` (or `TicketSequence`) of the `MPTokenIssuanceCreate` transaction (4 bytes, big-endian), followed by the 20-byte issuer account ID. |
| AssetScale | Number of digits after the decimal point. Displayed value = raw value / 10^AssetScale. It is stored in the `MPTokenIssuance` ledger object, not in a Payment. |
| Descriptor | Token data (ticker, AssetScale, issuance ID) that Ledger signs. The wallet sends it to the app before the transaction. |
| CAL | Crypto Assets List. The Ledger server that stores trusted token data and signed descriptors. |
| DMK | Device Management Kit. The Ledger library that sends commands to the device. |
| PKI | Ledger Public Key Infrastructure. A certificate signed by the Ledger root key gives the public key that checks descriptor signatures. |
| Whole transaction: blind signing | The app shows the transaction hash and not the fields. The user must enable it in the app settings. |

## 3. MPT amount format

An MPT amount has 33 bytes:

| Offset | Size | Content |
| --- | --- | --- |
| 0 | 1 | `0x60`. Bit 7 (most significant bit) = 0 (not an IOU), bit 6 = 1 (positive), bit 5 = 1 (MPT). |
| 1 | 8 | Raw value, unsigned 64-bit, big-endian |
| 9 | 24 | Issuance ID |

The app reads byte 0 to know the amount type: bit 7 = 1 is an IOU (48 bytes), bit 7 = 0 and bit 5 = 1 is an MPT (33 bytes), bit 7 = 0 and bit 5 = 0 is XRP (8 bytes). Reference: [xrpl.org binary format](https://xrpl.org/docs/references/protocol/binary-format#amount-fields).

Example: USDX 12.34 (raw value 1234, AssetScale 2) of issuance `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC`:

```text
60 00000000000004D2 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

## 4. Transactions and displayed fields

### 4.1 Overview

Transaction types:

| Transaction | Type code | Who signs it | Descriptor |
| --- | --- | --- | --- |
| `Payment` (MPT) | 0 | Any account | Required |
| `Clawback` (MPT) | 30 | Issuer | Required |
| `MPTokenAuthorize` | 57 | Holder or issuer | Optional |
| `MPTokenIssuanceSet` | 56 | Issuer | Optional |
| `MPTokenIssuanceDestroy` | 55 | Issuer | Optional |
| `MPTokenIssuanceCreate` | 54 | Issuer | Not used |

MPT field codes, from [xrpl.js `definitions.json`](https://github.com/XRPLF/xrpl.js/blob/main/packages/ripple-binary-codec/src/enums/definitions.json):

| Field | Type (code) | Field code |
| --- | --- | --- |
| `Amount` | Amount (6) | 1 |
| `SendMax` | Amount (6) | 9 |
| `DeliverMin` | Amount (6) | 10 |
| `TransferFee` | UInt16 (1) | 4 |
| `MaximumAmount` | UInt64 (3) | 24 |
| `MPTokenMetadata` | Blob (7) | 30 |
| `Holder` | AccountID (8) | 11 |
| `AssetScale` | UInt8 (16) | 5 |
| `MPTokenIssuanceID` | Hash192 (21) | 1 |

Rules for all MPT transactions:

- **Accepted fields:** a transaction can contain the common fields (4.2) and the fields in the table of its type (4.3 to 4.8). If it contains any other field, the app uses blind signing.
- **Display order:** the app displays Transaction Type, then Account, then the other fields in the order of the serialized transaction (`sort_fields()` in `src/xrp/field_sort.c`). The rows of the tables in 4.3 to 4.8 are in this order.
- **Amount:** the app divides the raw value by 10^AssetScale and removes the trailing zeros and the trailing decimal point. Examples with AssetScale 2: `1234` shows `12.34`, `500` shows `5`.
- **Issuer:** the app takes the last 20 bytes of the issuance ID and displays them as an r-address.
- **Descriptor match:** a descriptor matches when its TUID has the same issuance ID as the transaction.

> [!NOTE]
> **Display rule (draft, can change after a product decision):** the app displays every field that is present, except the hidden fields of 4.2. The app hides none of the new MPT fields, because each of them changes the meaning of the transaction.

The "Example display" of each transaction is made from the display order rule, for its JSON example. We will replace it with the Ragger snapshots when each slice is done.

### 4.2 Common fields

The field tables give the type code and the field code of each field. In `src/xrp/fields.c`, they are `field->data_type` and `field->id`. In the binary transaction, the two codes form the field header: see [Field IDs](https://xrpl.org/docs/references/protocol/binary-format#field-ids).

The [common fields](https://xrpl.org/docs/references/protocol/transactions/common-fields) work as today. The app never displays `Sequence`, `LastLedgerSequence` and `SigningPubKey`. It hides `Flags` when the value is exactly `0` or exactly `0x80000000` (`is_field_hidden()` in `src/xrp/fields.c`). A field that the app does not know gives blind signing.

### 4.3 Payment

Reference: [xrpl.org Payment](https://xrpl.org/docs/references/protocol/transactions/types/payment).

An MPT Payment has the common fields (4.2) plus these fields. The other Payment fields (for example `DestinationTag`, `InvoiceID`) work as today.

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `Flags` | UInt32 (2) | 2 | No | Flags: `Partial Payment` | With an MPT amount and MPTokensV1, rippled accepts only `0x00020000` (tfPartialPayment) and the universal flags (`0x80000000`, `0x40000000`). The app accepts all the Payment flags, as today. |
| `DomainID` | Hash256 (5) | 34 | No | Whole transaction: blind signing | Out of scope (Permissioned Domains). |
| `Amount` | Amount (6) | 1 | Yes | Amount: `USDX 12.34`<br>Issuer: `rTooLkitCksh5mQa67eaa2JaWHDBnHkpy` | MPT amount (33 bytes). The issuer is the last 20 bytes of the issuance ID. |
| `SendMax` | Amount (6) | 9 | No | Max debit: `USDX 13` | Must match a stored descriptor, else blind signing. With MPTokensV1, rippled requires the same issuance ID as `Amount`. |
| `DeliverMin` | Amount (6) | 10 | No | Deliver Min: `USDX 12` | Only with the partial-payment flag. Same issuance ID as `Amount`, else blind signing. |
| `Destination` | AccountID (8) | 3 | Yes | Destination: `rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh` | |
| `Paths` | PathSet (18) | 1 | No | Not displayed | Hidden, as for IOU payments. With MPTokensV1, rippled refuses `Paths` with an MPT amount. |
| `CredentialIDs` | Vector256 (19) | 5 | No | Whole transaction: blind signing | Out of scope (Credentials). |

> [!IMPORTANT]
> **Descriptor: required.** The MPT amount has only a raw integer and an issuance ID. The app needs the ticker and the AssetScale from the descriptor to display `USDX 12.34`. Without a valid descriptor, the app uses blind signing.

A Payment can contain an MPT amount in `Amount`, `SendMax` and `DeliverMin`. Each of these MPT amounts must have the same issuance ID as one of the stored descriptors. If one has no matching descriptor, the app uses blind signing. With MPTokensV1, rippled requires the same MPT in `Amount` and `SendMax` (see the MPTokensV2 checks in `preflight` of [`Payment.cpp`](https://github.com/XRPLF/rippled/blob/develop/src/libxrpl/tx/transactors/payment/Payment.cpp)), so one descriptor is sufficient.

> [!NOTE]
> **MPTokensV2.** When this amendment is enabled, rippled removes the MPTokensV1 limits on MPT payments:
>
> - `SendMax` can hold a different asset from `Amount`: XRP, an IOU or another MPT. An IOU or XRP Payment can also have an MPT `SendMax`.
> - `Paths`, `tfNoRippleDirect` and `tfLimitQuality` are accepted with an MPT amount.
>
> Impact on the app:
>
> - Flags and `Paths`: no change. The app already accepts all the Payment flags and hides `Paths`.
> - A Payment between two different MPTs needs two descriptors. The app has two slots, and it checks each MPT amount against all the stored descriptors, so no change is needed.
> - Tests: add the cross-asset cases (MPT to MPT, IOU to MPT, XRP to MPT) when MPTokensV2 is available on a test network.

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
  "SourceTag": 1338,
  "Sequence": 6,
  "LastLedgerSequence": 99000000,
  "Memos": [{ "Memo": { "MemoData": "496E766F696365203432" } }],
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (with the descriptor):

```text
Transaction Type  Payment
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Source Tag        1338
Amount            USDX 12.34
Issuer            rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Fee               XRP 0.000012
Destination       rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
Memo Data [1]     Invoice 42
```

### 4.4 Clawback

Reference: [xrpl.org Clawback](https://xrpl.org/docs/references/protocol/transactions/types/clawback). The issuer takes back tokens from a holder.

An MPT Clawback has the common fields (4.2) plus these fields:

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `Amount` | Amount (6) | 1 | Yes | Amount: `USDX 5`<br>Issuer: `rTooLkitCksh5mQa67eaa2JaWHDBnHkpy` | MPT amount (33 bytes). The issuer is the last 20 bytes of the issuance ID. |
| `Holder` | AccountID (8) | 11 | Yes | Holder: `rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh` | Required for an MPT Clawback (an IOU Clawback has no `Holder`). |

> [!IMPORTANT]
> **Descriptor: required**, for the same reason as Payment. Without a valid descriptor, the app uses blind signing.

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
  "LastLedgerSequence": 99000000,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (with the descriptor):

```text
Transaction Type  Clawback
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Amount            USDX 5
Issuer            rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Fee               XRP 0.000012
Holder            rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
```

### 4.5 MPTokenAuthorize

Reference: [xrpl.org MPTokenAuthorize](https://xrpl.org/docs/references/protocol/transactions/types/mptokenauthorize). A holder uses it to accept an MPT. An issuer uses it (with `Holder`) to authorize a holder, when the issuance has the RequireAuth flag.

An MPTokenAuthorize has the common fields (4.2) plus these fields:

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `Flags` | UInt32 (2) | 2 | No | Flags: `Unauthorize` | If `0x01` (tfMPTUnauthorize) is set. From a holder: the holder gives up the token. From the issuer: the issuer removes the authorization of `Holder`. |
| `Holder` | AccountID (8) | 11 | No | Holder: `rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh` | |
| `MPTokenIssuanceID` | Hash192 (21) | 1 | Yes | Token: `USDX`<br>Issuance ID: `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC` | Token: only with a matching descriptor. |

**Descriptor: optional.** The transaction has no amount, so the app can display all the fields without a descriptor. With a matching descriptor, the app also displays the ticker.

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
  "LastLedgerSequence": 99000000,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (with the descriptor; without it, there is no "Token" line):

```text
Transaction Type  MPTokenAuthorize
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Fee               XRP 0.000012
Holder            rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
Token             USDX
Issuance ID       000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

### 4.6 MPTokenIssuanceSet

Reference: [xrpl.org MPTokenIssuanceSet](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuanceset). The issuer locks or unlocks the token: for all holders without `Holder`, for one holder with `Holder`.

An MPTokenIssuanceSet has the common fields (4.2) plus these fields:

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `Flags` | UInt32 (2) | 2 | No | Flags: `Lock` | `Lock` if `0x01` (tfMPTLock), `Unlock` if `0x02` (tfMPTUnlock). Both set: blind signing (rippled refuses it). |
| `DomainID` | Hash256 (5) | 34 | No | Whole transaction: blind signing | Out of scope (Permissioned Domains). |
| `Holder` | AccountID (8) | 11 | No | Holder: `rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh` | |
| `MPTokenIssuanceID` | Hash192 (21) | 1 | Yes | Token: `USDX`<br>Issuance ID: `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC` | Token: only with a matching descriptor. |
| DynamicMPT fields (XLS-94), for example `MPTokenMetadata` or `TransferFee` in a Set | — | No | Whole transaction: blind signing | Out of scope (DynamicMPT). |

**Descriptor: optional**, for the same reason as MPTokenAuthorize.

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
  "LastLedgerSequence": 99000000,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (with the descriptor):

```text
Transaction Type  MPTokenIssuanceSet
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Flags             Lock
Fee               XRP 0.000012
Holder            rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
Token             USDX
Issuance ID       000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

### 4.7 MPTokenIssuanceDestroy

Reference: [xrpl.org MPTokenIssuanceDestroy](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuancedestroy). The issuer deletes the token. This is possible only when no holder has a balance.

An MPTokenIssuanceDestroy has the common fields (4.2) plus this field:

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `MPTokenIssuanceID` | Hash192 (21) | 1 | Yes | Token: `USDX`<br>Issuance ID: `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC` | Token: only with a matching descriptor. |

**Descriptor: optional**, for the same reason as MPTokenAuthorize.

Example:

```json
{
  "TransactionType": "MPTokenIssuanceDestroy",
  "Account": "rTooLkitCksh5mQa67eaa2JaWHDBnHkpy",
  "MPTokenIssuanceID": "000000050511E17DB83BB6F113939D67BC8EA539EDC926FC",
  "Fee": "12",
  "Flags": 0,
  "Sequence": 6,
  "LastLedgerSequence": 99000000,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (with the descriptor):

```text
Transaction Type  MPTokenIssuanceDestroy
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Fee               XRP 0.000012
Token             USDX
Issuance ID       000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
```

### 4.8 MPTokenIssuanceCreate

Reference: [xrpl.org MPTokenIssuanceCreate](https://xrpl.org/docs/references/protocol/transactions/types/mptokenissuancecreate). The issuer creates a new MPT. The issuance ID of the new token is the `Sequence` (or `TicketSequence`) of this transaction, followed by the account ID of `Account`. In the example, `Sequence` 5 gives the issuance ID `000000050511E17DB83BB6F113939D67BC8EA539EDC926FC`.

An MPTokenIssuanceCreate has the common fields (4.2) plus these fields:

| Field | Type (code) | Field code | Required | Displayed as | Comment |
| --- | --- | --- | --- | --- | --- |
| `TransferFee` | UInt16 (1) | 4 | No | Transfer Fee: `0.5 %` | Unit: 0.001 %, so `500` gives `0.5 %`. |
| `Flags` | UInt32 (2) | 2 | No | Flags: `Can Transfer, Can Clawback` | CanLock `0x02`, RequireAuth `0x04`, CanEscrow `0x08`, CanTrade `0x10`, CanTransfer `0x20`, CanClawback `0x40`. |
| `MaximumAmount` | UInt64 (3) | 24 | No | Maximum Amount: `1000000` | Raw value `100000000` divided by 10^AssetScale. If absent: not displayed (the limit is then `0x7FFFFFFFFFFFFFFF`). |
| `DomainID` | Hash256 (5) | 34 | No | Whole transaction: blind signing | Out of scope (Permissioned Domains). |
| `MPTokenMetadata` | Blob (7) | 30 | No | To be decided | JSON in hex, max 1024 bytes. |
| `AssetScale` | UInt8 (16) | 5 | No | Asset Scale: `2` | If absent: not displayed (the value is then 0). |
| DynamicMPT fields (XLS-94), for example `MutableFlags` | — | No | Whole transaction: blind signing | Out of scope (DynamicMPT). |

**Descriptor: not used.** The token does not exist yet, and all the data is in the transaction.

> [!WARNING]
> The display of `MPTokenMetadata` ([XLS-89](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema)) is **to be decided** after a memory study on the Nano X: all the metadata fields, or only the ticker and a hash. On mainnet, 185 of 196 sampled MPTokenIssuanceCreate transactions contain metadata.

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
  "LastLedgerSequence": 99000000,
  "SigningPubKey": "02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67"
}
```

Example display (without the metadata lines, to be decided):

```text
Transaction Type  MPTokenIssuanceCreate
Account           rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
Transfer Fee      0.5 %
Flags             Can Transfer, Can Clawback
Maximum Amount    1000000
Fee               XRP 0.000012
Asset Scale       2
```

## 5. Commands

The existing commands (`E0 02` GET_PUBLIC_KEY, `E0 04` SIGN, `E0 06` GET_APP_CONFIGURATION) do not change. See [`xrpapp.asc`](xrpapp.asc).

### 5.1 New command: PROVIDE_MPT_DESCRIPTOR

| Field | Value |
| --- | --- |
| CLA | `E0` |
| INS | `22` |
| P1 | `00` |
| P2 | `00` |
| Lc | Length of the descriptor (one APDU, max 255 bytes) |
| Data | Descriptor TLV (section 5.2) |

Status words:

| SW | Meaning |
| --- | --- |
| `9000` | The app has stored the descriptor. |
| `6A80` | The descriptor is not valid. The app stores nothing, and it also deletes the descriptors that it stored before. |
| `6A84` | The two descriptor slots are full. The app does not store the new descriptor, and it keeps the stored descriptors. |
| `6B00` | P1 or P2 is not `00`. |

> [!IMPORTANT]
> Send `E0 22` just before the SIGN command of the transaction that uses it. Each transaction needs its own `E0 22`.

Behavior:

- The app has two descriptor slots. With MPTokensV1, a transaction uses only one MPT. The second slot is for MPTokensV2, where a transaction can use two different MPTs. Each valid descriptor goes in a free slot. When both slots are used, the app returns `6A84`.
- The app clears the slots when the next SIGN ends: after a signature, a rejection or an error.
- Any other `E0` command sent after `E0 22` and before SIGN also clears the slots. The `B0` commands (for example LOAD_CERTIFICATE) are handled by the SDK and do not change it.
- The slots are in RAM. The app loses it when it closes.

The INS value and the flow follow `PROVIDE_TOKEN_INFO` of [app-boilerplate](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c) and the Solana descriptor command in the DMK ([`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)).

### 5.2 Descriptor format

The descriptor uses the [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535) format (v1.1). Each field is a TLV: 1-byte tag, 1-byte length, value. The SDK parser [`tlv_use_case_dynamic_descriptor`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h) reads it.

| Tag | Name | Value for XRP |
| --- | --- | --- |
| `01` | STRUCTURE_TYPE | `90` |
| `02` | VERSION | `01` |
| `03` | COIN_TYPE | `00000090` (144, SLIP-44 XRP) or `80000090` (144 hardened). CAL sends `80000090`. |
| `04` | APPLICATION_NAME | `"XRP"` |
| `05` | TICKER | 1 to 12 printable ASCII characters (`0x21` to `0x7E`) |
| `06` | MAGNITUDE | AssetScale, 0 to 19 |
| `07` | TUID | Sub-TLV: tag `10`, length `18`, the 24-byte issuance ID |
| `08` | SIGNATURE | DER ECDSA secp256k1 signature, 70 to 72 bytes. Must be the last field. |

The signature covers the SHA-256 hash of the data field from tag `01` to the end of the TUID (the APDU header is not included). The key usage of the certificate is COIN_META (`0x08`).

The SDK parser checks the structure type, the version, the application name and the signature. The app also checks that the coin type is `00000090` or `80000090`, the ticker has 1 to 12 characters from `0x21` to `0x7E`, the magnitude is 19 or less, and the TUID contains exactly one sub-TLV (tag `10`, length `18`). If one check fails, the app returns `6A80`.

> [!NOTE]
> The ticker limit (12) and the magnitude limit (19) are first values. We can change them later.

### 5.3 Certificate

Before each `E0 22`, the wallet sends the Ledger certificate with `B0 06` (LOAD_CERTIFICATE, `P1 = 08` COIN_META, `P2 = 00`). This is a standard SDK command: the XRP app receives it through the SDK IO layer ([`os_io_default_apdu.c`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/io/src/os_io_default_apdu.c)). The SDK calls the OS function [`os_pki_load_certificate`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h). The OS checks the certificate against the Ledger root key and keeps its public key. The app then checks the descriptor signature with [`check_signature_with_pki`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h).

### 5.4 Examples

> [!WARNING]
> In the Ragger tests, the `SigningPartner` of Ragger makes the signature with the test key, and the test certificate is used. Only Speculos accepts the test certificate. Real devices accept only the production certificate and descriptors signed by CAL.

#### 5.4.1 MPT Payment with a valid descriptor

The wallet loads the certificate, sends the descriptor, then sends the Payment of section 4.3.

```text
// Step 1: load the Ledger certificate (standard SDK command)
-> B0 06 08 00 <Lc>          // wallet to device: LOAD_CERTIFICATE (CLA B0, INS 06), P1 = 08 (COIN_META), Lc = data length
   <certificate>             // test certificate for this device (bytes not shown here)
<= 9000                      // device to wallet: 9000 = the certificate is valid

// Step 2: send the descriptor
-> E0 22 00 00 7F            // PROVIDE_MPT_DESCRIPTOR, 127 bytes of data (with a 71-byte signature)
   01 01 90                  // structure type: dynamic token
   02 01 01                  // version 1
   03 04 80000090            // coin type 144 hardened (XRP)
   04 03 585250              // application name "XRP"
   05 04 55534458            // ticker "USDX"
   06 01 02                  // magnitude (AssetScale) 2
   07 1A                     // TUID, 26 bytes:
      10 18 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC  // issuance ID
   08 47 <signature>         // DER signature, 71 bytes (bytes not shown here)
<= 9000                      // the app has stored the descriptor

// Step 3: sign the transaction
-> E0 04 00 40 B7            // SIGN, P1 = 00 (one APDU), P2 = 40 (secp256k1), 183 bytes
   05 8000002C 80000090 80000000 80000000 00000000  // BIP32 path 44'/144'/0'/0'/0
   12 0000                   // TransactionType: Payment
   22 00000000               // Flags: 0
   23 0000053A               // SourceTag: 1338
   24 00000006               // Sequence: 6
   20 1B 05E69EC0            // LastLedgerSequence: 99000000
   61 60 00000000000004D2    // Amount: MPT, raw value 1234 ...
      000000050511E17DB83BB6F113939D67BC8EA539EDC926FC  // ... of this issuance ID
   68 400000000000000C       // Fee: 12 drops
   73 21 02B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E67  // SigningPubKey
   81 14 0511E17DB83BB6F113939D67BC8EA539EDC926FC  // Account: rTooLkitCksh5mQa67eaa2JaWHDBnHkpy
   83 14 B5F762798A53D543A014CAF8B297CFF8F2F937E8  // Destination: rHb9CJAWyB4rj91VRWn96DkukG4bwdtyTh
   F9 EA                     // Memos: start of array, start of Memo object
      7D 0A 496E766F696365203432  // MemoData: "Invoice 42"
   E1 F1                     // end of Memo object, end of array
                             // the device displays the lines of the 4.3 example display, the user approves
<= <DER signature> 9000      // signature of the transaction
```

Values to check the descriptor signature:

- Signed part (54 bytes): `0101900201010304800000900403585250050455534458060102071A1018000000050511E17DB83BB6F113939D67BC8EA539EDC926FC`
- SHA-256 of the signed part: `8FF46C9E50D0ECC2A21C29842C6DCACE87E65CFC18CEE722D03BA85DF631E19E`
- The signature is deterministic (RFC 6979), so the Ragger test key always gives the same signature for these bytes.

#### 5.4.2 Invalid descriptor

The wallet sends the descriptor of 5.4.1, but the ticker is changed to "USDY" after the signature. The signature does not match the data, so the app refuses the descriptor.

```text
-> E0 22 00 00 7F            // PROVIDE_MPT_DESCRIPTOR
   01 01 90 02 01 01 03 04 80000090 04 03 585250
   05 04 55534459            // ticker "USDY": changed after the signature
   06 01 02 07 1A 10 18 000000050511E17DB83BB6F113939D67BC8EA539EDC926FC
   08 47 <signature>         // signature of the "USDX" descriptor
<= 6A80                      // invalid data: the app stores nothing
```

After `6A80`, the wallet can still send SIGN. The app then has no descriptor: see the cases in section 6.

## 6. Integration flow

- **CAL** stores the descriptor of each MPT that Ledger supports. It gives the descriptor through its token endpoint, as for Solana ([Solana descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5774966935), [DMK `HttpTokenDataSource.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/context-module/src/modules/solana/token/data/HttpTokenDataSource.ts)).
- **DMK** reads the issuance ID from the transaction, gets the certificate and the descriptor from CAL, and sends them before the transaction ([`LoadCertificateCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/device-management-kit/src/api/command/os/LoadCertificateCommand.ts)).
- **Ledger Wallet** builds the transaction and asks the DMK to sign it. It does not create or change descriptors.

```text
Wallet -> DMK:    sign this transaction
DMK    -> CAL:    get certificate + descriptor (issuance ID)
DMK    -> device: B0 06  LOAD_CERTIFICATE (standard SDK command, P1 = COIN_META)  <- 9000
DMK    -> device: E0 22  PROVIDE_MPT_DESCRIPTOR                                <- 9000 / 6A80 / 6A84
DMK    -> device: E0 04  SIGN (transaction chunks)                             <- signature / 6985
```

| Case | Result |
| --- | --- |
| CAL has no descriptor | The DMK does not send `E0 22`. Payment and Clawback: blind signing. Other MPT transactions: clear signing without the Token field. |
| The app returns `6A80` | The DMK sends the transaction. Same result as the row above. |
| Blind signing is disabled and no valid descriptor is stored | The app shows the existing blind-signing error screen and returns `6985` at once. |
| The user rejects | The app returns `6985` and clears the slots. |

> [!CAUTION]
> If blind signing is disabled in the app settings, the user cannot sign an MPT Payment or Clawback without a valid descriptor.

## 7. References

- [XLS-33 MPT](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0033-multi-purpose-tokens), [XLS-89 MPT metadata](https://github.com/XRPLF/XRPL-Standards/tree/master/XLS-0089-multi-purpose-token-metadata-schema)
- [Token Dynamic Descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5603262535), [Solana descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5774966935), [Stellar descriptor](https://ledgerhq.atlassian.net/wiki/spaces/TA/pages/5979766789)
- SDK: [`tlv_use_case_dynamic_descriptor.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_tlv/use_cases/tlv_use_case_dynamic_descriptor.h), [`ledger_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/lib_pki/ledger_pki.h), [`os_pki.h`](https://github.com/LedgerHQ/ledger-secure-sdk/blob/master/include/os_pki.h)
- [app-boilerplate `provide_token_info.c`](https://github.com/LedgerHQ/app-boilerplate/blob/master/src/handler/provide_token_info.c)
- DMK: [`LoadCertificateCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/device-management-kit/src/api/command/os/LoadCertificateCommand.ts), [`ProvideTLVTransactionInstructionDescriptorCommand.ts`](https://github.com/LedgerHQ/device-sdk-ts/blob/HEAD/packages/signer/signer-solana/src/internal/app-binder/command/ProvideTLVTransactionInstructionDescriptorCommand.ts)
