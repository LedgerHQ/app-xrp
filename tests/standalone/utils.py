import json
import re
from hashlib import sha256, sha512
from pathlib import Path
from struct import unpack

from Crypto.Hash import RIPEMD160
from ecdsa import SECP256k1, VerifyingKey  # type: ignore [import]
from ecdsa.util import sigdecode_der  # type: ignore [import]
from ledgerwallet.params import Bip32Path  # type: ignore [import]
from ragger.bip import CurveChoice, calculate_public_key_and_chaincode

DEFAULT_PATH = "44'/144'/0'/0'/0"
DEFAULT_BIP32_PATH = Bip32Path.build(DEFAULT_PATH)
TX_PREFIX_SINGLE = [0x53, 0x54, 0x58, 0x00]
TX_PREFIX_MULTI = [0x53, 0x4D, 0x54, 0x00]


def pop_size_prefixed_buf_from_buf(buffer: bytes) -> tuple[bytes, int, bytes]:
    """Returns remainder, data_len, data"""

    data_len = buffer[0]
    return buffer[1 + data_len :], data_len, buffer[1 : data_len + 1]


def unpack_configuration_response(reply: bytes) -> str:
    """Unpack reply for 'get_configuration' APDU:
    TEST (1)
    MAJOR (1)
    MINOR (1)
    PATCH (1)
    """

    assert len(reply) == 4
    test, major, minor, patch = unpack("BBBB", reply)
    assert test == 0x00
    version = f"{major}.{minor}.{patch}"
    return version


def unpack_get_public_key_response(reply: bytes) -> tuple[int, str, int, str]:
    """Unpack reply for 'get_public_key' APDU:
    pub_key (65)
    pub_key_str (65 * 2)
    """

    reply, key_len, key_data = pop_size_prefixed_buf_from_buf(reply)
    chain_data, _, _ = pop_size_prefixed_buf_from_buf(reply)
    return key_len, key_data.hex(), len(chain_data), chain_data.hex()


def verify_version(root_path: Path, version: str) -> None:
    """Verify the app version, based on defines in Makefile"""

    print(f"version: {version}")
    makefile = f"{root_path.parent.parent.resolve()}/Makefile"
    print(f"{makefile}")
    with open(makefile, encoding="utf-8") as f_p:
        lines = f_p.readlines()

    version_re = re.compile(r"^APPVERSION_(?P<part>\w)=(?P<val>\d+)", re.I)
    vers_dict = {}
    vers_str = ""
    for line in lines:
        info = version_re.match(line)
        if info:
            dinfo = info.groupdict()
            vers_dict[dinfo["part"]] = dinfo["val"]
    try:
        vers_str = f"{vers_dict['M']}.{vers_dict['N']}.{vers_dict['P']}"
    except KeyError:
        pass
    assert version == vers_str


def verify_ecdsa_secp256k1(tx: bytes, sig: bytes, raw_tx_path: str) -> bool:
    """Verify the transaction signature"""

    # Get Public key
    key_data, _ = calculate_public_key_and_chaincode(CurveChoice.Secp256k1, DEFAULT_PATH, compress_public_key=True)
    pub_key = bytearray.fromhex(key_data)

    # Check single/multi signature
    test_config = Path(raw_tx_path.replace(".raw", ".json"))
    with open(test_config, encoding="utf-8") as fp:
        cfg_data = json.load(fp)
    if "SigningPubKey" in cfg_data and cfg_data["SigningPubKey"] == "":
        hdr = bytes(TX_PREFIX_MULTI)
        # Computes sha256 + ripemd160 hash of pubkey
        hash1 = sha256()
        hash1.update(pub_key)
        key_hash = hash1.digest()

        hash2 = RIPEMD160.new()
        hash2.update(key_hash)
        key_hash = hash2.digest()
        key_hash = key_hash[:20]
    else:
        hdr = bytes(TX_PREFIX_SINGLE)
        key_hash = b""

    # Computes the payload with fixed prefix and suffix
    _hash = sha512()
    _hash.update(hdr + tx + key_hash)
    data = _hash.digest()
    # Keep only the 1st 32 bytes
    data = data[:32]

    vk: VerifyingKey = VerifyingKey.from_string(pub_key, SECP256k1, sha256)
    return vk.verify_digest(sig, data, sigdecode_der)


def der_encode(value: int) -> bytes:
    """
    Encode an integer using DER encoding for TLV tags and lengths.

    For values < 128, returns single byte.
    For values >= 128, uses long form: first byte is 0x80|length, followed by value bytes.

    Args:
        value: Integer to encode

    Returns:
        DER-encoded bytes
    """
    # max() to have minimum length of 1
    value_bytes = value.to_bytes(max(1, (value.bit_length() + 7) // 8), "big")
    if value >= 0x80:
        value_bytes = (0x80 | len(value_bytes)).to_bytes(1, "big") + value_bytes
    return value_bytes


def format_tlv(tag: int, value: int | str | bytes) -> bytes:
    """
    Format a TLV (Tag-Length-Value) entry for CAL dynamic token descriptor.

    Converts various Python types to properly formatted TLV bytes:
    - int: Encoded as big-endian bytes (minimum 1 byte)
    - str: Encoded as UTF-8 bytes
    - bytes: Used directly

    Args:
        tag: TLV tag number (e.g., 0x01 for STRUCTURE_TYPE)
        value: Value to encode (int, str, or bytes)

    Returns:
        Complete TLV entry: tag + length + value (all DER-encoded)

    Example:
        >>> format_tlv(0x01, 0x90)  # STRUCTURE_TYPE = DYNAMIC_TOKEN
        b'\\x01\\x01\\x90'
        >>> format_tlv(0x05, "USDC")  # TICKER
        b'\\x05\\x04USDC'
    """
    if isinstance(value, int):
        # max() to have minimum length of 1
        value = value.to_bytes(max(1, (value.bit_length() + 7) // 8), "big")
    elif isinstance(value, str):
        value = value.encode()

    assert isinstance(value, bytes), f"Unhandled TLV formatting for type: {type(value)}"

    tlv = b""
    tlv += der_encode(tag)
    tlv += der_encode(len(value))
    tlv += value
    return tlv
