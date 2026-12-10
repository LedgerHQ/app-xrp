#include "xrp_pub_key.h"

#include <status_words.h>
#include <string.h>

#include "crypto_helpers.h"
#include "lcx_hash.h"
#include "xrp_helpers.h"

/* return 0 on success */
int get_public_key(cx_curve_t curve, uint8_t* bip32_path,
                   size_t bip32_path_length, size_t bip32_path_bytes,
                   cx_ecfp_public_key_t* pub_key, uint8_t* chain_code) {
    uint32_t bip32_path_parsed[MAX_BIP32_PATH];

    if (!parse_bip32_path(bip32_path, bip32_path_length, bip32_path_bytes,
                          bip32_path_parsed, MAX_BIP32_PATH)) {
        PRINTF("Invalid path\n");
        return SWO_INCORRECT_DATA;
    }

    // Ed25519 public-key expansion is SHA-512-based (RFC 8032); secp256k1
    // doesn't use this hash at all, so CX_SHA256 here is just the SDK's
    // other supported value.
    cx_md_t pubkey_hash = (curve == CX_CURVE_Ed25519) ? CX_SHA512 : CX_SHA256;

    pub_key->curve = curve;
    pub_key->W_len = 65;
    return bip32_derive_get_pubkey_256(curve, bip32_path_parsed,
                                       bip32_path_length, pub_key->W,
                                       chain_code, pubkey_hash);
}
