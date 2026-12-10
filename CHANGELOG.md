# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [2.10.1] - Unreleased

### Changed

- TrustSet shows "freeze a trust line", "unfreeze a trust line" or "authorize a holder" only when the transaction does nothing else. Otherwise it shows "set a trust line".

### Security

- In an IOU Clawback, the holder whose tokens are taken back is labeled "Account Holder", not "Issuer".
- An MPT asset in an Issue field (MPTokensV2) forces blind signing. The app read it as 40 bytes instead of 44.

## [2.10.0] - 2026-11-20

### Added

- The first and last review screens show what the transaction does, for example "Review transaction to send XRP" and "Sign transaction to add a token?". Blind signing keeps the generic titles.
- MPTokenAuthorize shows "add a token" or "remove a token" for the holder, and "authorize a holder" or "revoke a holder" for the issuer.
- TrustSet shows "add a token", "remove a token", "freeze a trust line", "unfreeze a trust line", "authorize a holder" or "set a trust line", from its flags, limit and quality fields.
- DepositPreauth shows "allow deposits", or "disallow deposits" for Unauthorize and UnauthorizeCredentials.
- Clear signing of the TrustSet deep freeze flags (tfSetDeepFreeze, tfClearDeepFreeze).
- Without an MPT descriptor, an MPT amount shows "??? <base units>" and the full MPT issuance ID, instead of "Invalid amount!".

### Changed

- The SendMax field is now labeled "Max debit".

### Fixed

- The MPT descriptors are cleared when the app rejects a truncated APDU.

### Security

- A currency code that reads "xrp" in any case shows as hex, so it cannot pass for native XRP. This covers the standard 3-character format and the non-standard format.
- No IO event runs while the private key is in memory during signing.
- The Python test requirements are pinned to exact versions.

## [2.9.0] - 2026-11-03

### Added

- Multi-Purpose Tokens (MPT): clear signing of MPTokenIssuanceCreate, MPTokenIssuanceSet, MPTokenIssuanceDestroy and MPTokenAuthorize, with their flags.
- PROVIDE_MPT_DESCRIPTOR APDU (INS 0x22) for MPT metadata signed by the Ledger CAL.
- MPT amounts in Payment and Clawback show the ticker and the scale from the descriptor. MPTokenIssuanceID shows a "Token" row with the ticker.
- MPTokenMetadata shows as text, TransferFee as a percentage, and MaximumAmount with the AssetScale.
- Credentials: clear signing of CredentialCreate, CredentialAccept and CredentialDelete, CredentialIDs, and the DepositPreauth credential lists.
- Fields that can hold text show "(hex)" in their title when the value is shown as hex.

### Changed

- The app uses the SDK status word constants.

### Removed

- Nano S support.

### Fixed

- MPT amounts above 2^63 - 1 are rejected.
- No unsigned wraparound in the amount formatting.
- The MPT descriptors are cleared when a SIGN packet is refused.
- Blind signing is required for:
  - MPTokenIssuanceDestroy with unknown flags,
  - an AssetScale above the maximum MPT scale,
  - MPT amounts outside Payment and Clawback,
  - DynamicMPT changes in MPTokenIssuanceSet.
- The unit tests and the fuzzer build with the MPT descriptor code.
