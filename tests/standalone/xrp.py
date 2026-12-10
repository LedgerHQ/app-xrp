from contextlib import contextmanager
from enum import IntEnum
from pathlib import Path

from ledgered.devices import DeviceType  # type: ignore[import-untyped]
from ragger.backend.interface import RAPDU, BackendInterface
from ragger.bip import pack_derivation_path
from ragger.navigator import Navigator
from ragger.pki import CertificatePubKeyUsage, SigningPartner
from ragger.utils.misc import split_message
from xrpl.core import addresscodec

from .utils import DEFAULT_BIP32_PATH, format_tlv, unpack_configuration_response, unpack_get_public_key_response

MAX_APDU_LEN: int = 255


class Ins(IntEnum):
    GET_PUBLIC_KEY = 0x02
    SIGN = 0x04
    GET_CONFIGURATION = 0x06
    PROVIDE_MPT_DESCRIPTOR = 0x22


class P1(IntEnum):
    NON_CONFIRM = 0x00
    CONFIRM = 0x01
    ONLY = 0x00
    LAST = 0x01
    FIRST = 0x80
    INTER = 0x81


class P2(IntEnum):
    NO_CHAIN_CODE = 0x00
    CHAIN_CODE = 0x01
    CURVE_SECP256K1 = 0x40
    CURVE_ED25519 = 0x80


class TRANSACTION_TYPE(IntEnum):
    TRANSACTION_PAYMENT = 0
    TRANSACTION_ESCROW_CREATE = 1
    TRANSACTION_ESCROW_FINISH = 2
    TRANSACTION_ACCOUNT_SET = 3
    TRANSACTION_ESCROW_CANCEL = 4
    TRANSACTION_SET_REGULAR_KEY = 5
    TRANSACTION_OFFER_CREATE = 7
    TRANSACTION_OFFER_CANCEL = 8
    TRANSACTION_SIGNER_LIST_SET = 12
    TRANSACTION_PAYMENT_CHANNEL_CREATE = 13
    TRANSACTION_PAYMENT_CHANNEL_FUND = 14
    TRANSACTION_PAYMENT_CHANNEL_CLAIM = 15
    TRANSACTION_CHECK_CREATE = 16
    TRANSACTION_CHECK_CASH = 17
    TRANSACTION_CHECK_CANCEL = 18
    TRANSACTION_DEPOSIT_PREAUTH = 19
    TRANSACTION_TRUST_SET = 20
    TRANSACTION_ACCOUNT_DELETE = 21


class STI_FIELDS(IntEnum):
    # Normal field types
    STI_UINT16 = (0x01,)
    STI_UINT32 = (0x02,)
    STI_HASH128 = (0x04,)
    STI_HASH256 = (0x05,)
    STI_AMOUNT = (0x06,)
    STI_VL = (0x07,)
    STI_ACCOUNT = (0x08,)
    STI_OBJECT = (0x0E,)
    STI_ARRAY = (0x0F,)
    STI_UINT8 = (0x10,)
    STI_PATHSET = (0x12,)

    # Custom field types
    STI_CURRENCY = (0xF0,)


# Small collection of used field IDs
class FIELDS_IDS(IntEnum):
    XRP_UINT16_TRANSACTION_TYPE = 0x02
    XRP_UINT32_FLAGS = 0x02
    XRP_UINT32_SEQUENCE = 0x04
    XRP_UINT32_EXPIRATION = 0x0A
    XRP_UINT32_TRANSFER_RATE = 0x0B
    XRP_UINT32_QUALITY_IN = 0x14
    XRP_UINT32_QUALITY_OUT = 0x15
    XRP_UINT32_LAST_LEDGER_SEQUENCE = 0x1B
    XRP_UINT32_SET_FLAG = 0x21
    XRP_UINT32_CLEAR_FLAG = 0x22
    XRP_UINT32_CANCEL_AFTER = 0x24
    XRP_UINT32_FINISH_AFTER = 0x25
    XRP_UINT32_SETTLE_DELAY = 0x27
    XRP_VL_SIGNING_PUB_KEY = 0x03
    XRP_VL_DOMAIN = 0x07
    XRP_VL_MEMO_TYPE = 0x0C
    XRP_VL_MEMO_DATA = 0x0D
    XRP_VL_MEMO_FORMAT = 0x0E
    XRP_ACCOUNT_ACCOUNT = 0x01
    XRP_ACCOUNT_DESTINATION = 0x03
    XRP_ACCOUNT_ISSUER = 0x04
    XRP_ACCOUNT_REGULAR_KEY = 0x08
    XRP_CURRENCY_CURRENCY = 0x01
    XRP_UINT64_AMOUNT = 0x01
    XRP_UINT64_FEE = 0x08


TF_FULLY_CANONICAL_SIG = 0x80000000

XRP_ACCOUNT_SIZE = 20
XRP_CURRENCY_SIZE = 20

XRP_PUBKEY_SIZE = 33


class RippleErrors(IntEnum):
    SW_SWAP_CHECKING_FAIL = 0x6985


class Action(IntEnum):
    NAVIGATE = 0
    COMPARE = 1
    NONE = 2


class Errors(IntEnum):
    """Application Errors definitions"""

    SW_WRONG_LENGTH = 0x6700
    SW_MISSING_PARAMETER = 0x6800
    SW_INTERNAL_1 = 0x6803
    SW_INVALID_STATE = 0x6804
    SW_INTERNAL_2 = 0x6807
    SW_INTERNAL_3 = 0x6813
    SW_SECURITY_STATUS = 0x6982
    SW_WRONG_ADDRESS = 0x6985
    SW_INVALID_PATH = 0x6A80
    # Same value as SW_INVALID_PATH: the SDK name, used by the descriptor checks
    SW_INCORRECT_DATA = 0x6A80
    SW_INVALID_DATA = 0x6A81
    SW_INSUFFICIENT_MEMORY = 0x6A84
    SW_INVALIDP1P2 = 0x6B00
    SW_UNKNOWN = 0x6F00
    SW_SIGN_VERIFY_ERROR = 0x6F01
    SW_SUCCESS = 0x9000


"""Boilerplate-specific SigningPartner instances for PKI test infrastructure.

Each instance bundles: PEM key, cert usage, and per-device certificate hex data.
"""
_KEYCHAIN_DIR = Path(__file__).parent / "keychain"

# pylint: disable=line-too-long
DYNAMIC_TOKEN_PARTNER = SigningPartner(
    pem_key_path=_KEYCHAIN_DIR / "dynamic_token.pem",
    cert_pub_key_usage=CertificatePubKeyUsage.COIN_META,
    certificates={
        DeviceType.NANOSP: "01010102010211040000000212010013020002140101160400000000200D44796E616D69635F546F6B656E3002000E310108320121332102E3C05B637A0626AB382004A9350BEB1DE47958A3B9FC1EFC6E16A72104C05FE73401013501031546304402207756CFA4C31D0732F45FE12AD824262C1359BD49A89EE847A5322D99023E1D2802204D6B36F57BE3DD3D0FF2BBD5ECC71FAAE5D52899742673200D9F8236A58913E3",  # noqa: E501
        DeviceType.NANOX: "01010102010211040000000212010013020002140101160400000000200D44796E616D69635F546F6B656E3002000E310108320121332102E3C05B637A0626AB382004A9350BEB1DE47958A3B9FC1EFC6E16A72104C05FE734010135010215473045022100B483BB3A8D6B4EEF83DD75E7ADBFB4330F5C46BBCFAF343B6997B964C6DA1DCB022077F1F41F2C7931CF191364D0A4071E1DB8CE4FA510BC0E7E7517E7E973F4A1DA",  # noqa: E501
        DeviceType.STAX: "01010102010211040000000212010013020002140101160400000000200D44796E616D69635F546F6B656E3002000E310108320121332102E3C05B637A0626AB382004A9350BEB1DE47958A3B9FC1EFC6E16A72104C05FE734010135010415463044022037C48A6217CE3EA24351B4DEB714A8420A64F985DF62E1820D421C6AC8AFF75F0220290A3296A4263346866F52520197C6FA2A5E6E32E464833D3598706EE9158DB0",  # noqa: E501
        DeviceType.FLEX: "01010102010211040000000212010013020002140101160400000000200D44796E616D69635F546F6B656E3002000E310108320121332102E3C05B637A0626AB382004A9350BEB1DE47958A3B9FC1EFC6E16A72104C05FE734010135010515473045022100B31EF0A2398641FE938C55568DFC5F1A4297244C765A0C0659821361B812A4C6022023559941A0D58FEDA2B37008DDE3B1B27C85A4AEEAFF7D74BC68E093CEC4585E",  # noqa: E501
        DeviceType.APEX_P: "01010102010211040000000212010013020002140101160400000000200D44796E616D69635F546F6B656E3002000E310108320121332102E3C05B637A0626AB382004A9350BEB1DE47958A3B9FC1EFC6E16A72104C05FE73401013501061547304502210082871ACD246B31207A6D526628D0F4EB702F5DF60A906502AC94E8D5FF2C7A89022016C84B407E53113F26916C574C0B6DC4FC129C401E44FEBCB64C01C1BACC9E82",  # noqa: E501
    },
)
# pylint: enable=line-too-long


class XRPClient:
    CLA = 0xE0

    def __init__(self, client: BackendInterface, navigator: Navigator | None = None) -> None:
        if not isinstance(client, BackendInterface):
            raise TypeError("client must be an instance of BackendInterface")
        self._client = client
        self._navigator = navigator

    def _exchange(self, ins: int, p1: int = P1.NON_CONFIRM, p2: int = P2.NO_CHAIN_CODE, data: bytes = b"") -> RAPDU:
        return self._client.exchange(self.CLA, ins, p1=p1, p2=p2, data=data)

    def _exchange_async(self, ins: int, p1: int = P1.NON_CONFIRM, p2: int = P2.NO_CHAIN_CODE, data: bytes = b""):
        return self._client.exchange_async(self.CLA, ins, p1=p1, p2=p2, data=data)

    def get_configuration(self) -> str:
        reply = self._exchange(Ins.GET_CONFIGURATION)
        assert reply.status == Errors.SW_SUCCESS

        return unpack_configuration_response(reply.data)

    def get_pubkey_no_confirm(self, path: bytes = DEFAULT_BIP32_PATH, chain_code: bool = False) -> tuple[int, str, int, str]:
        p2 = P2.CURVE_SECP256K1
        if chain_code:
            p2 |= P2.CHAIN_CODE  # type: ignore[assignment]
        reply = self._exchange(Ins.GET_PUBLIC_KEY, p2=p2, data=path)
        assert reply.status == Errors.SW_SUCCESS

        return unpack_get_public_key_response(reply.data)

    @contextmanager
    def get_pubkey_confirm(self):
        with self._exchange_async(Ins.GET_PUBLIC_KEY, p1=P1.CONFIRM, p2=P2.CURVE_SECP256K1, data=DEFAULT_BIP32_PATH) as reply:
            yield reply

    @contextmanager
    def get_pubkey_confirm_ed25519(self):
        with self._exchange_async(Ins.GET_PUBLIC_KEY, p1=P1.CONFIRM, p2=P2.CURVE_ED25519, data=DEFAULT_BIP32_PATH) as reply:
            yield reply

    @contextmanager
    def sign(self, payload):
        messages = split_message(payload, MAX_APDU_LEN)
        if len(messages) == 1:
            # A single message to send
            p1 = P1.ONLY
        else:
            # Send the 1st message
            p1 = P1.FIRST
            for msg in messages[:-1]:
                self._exchange(Ins.SIGN, p1, P2.CURVE_SECP256K1, msg)
                # Send the intermediate messages
                p1 = P1.INTER
            # Send the last message
            p1 = P1.LAST
        with self._exchange_async(Ins.SIGN, p1, P2.CURVE_SECP256K1, messages[-1]) as reply:
            yield reply

    def get_async_response(self) -> RAPDU | None:
        """Asynchronous APDU reply"""
        return self._client.last_async_response

    def _craft_simple_tx(self, fees: int, memo: str, destination: str, send_amount: int) -> bytes:
        tx: bytes = b""

        tx += int.to_bytes(STI_FIELDS.STI_UINT16 << 4 | FIELDS_IDS.XRP_UINT16_TRANSACTION_TYPE, length=1, byteorder="big")
        tx += int.to_bytes(TRANSACTION_TYPE.TRANSACTION_PAYMENT, length=2, byteorder="big")

        tx += int.to_bytes(STI_FIELDS.STI_UINT32 << 4 | FIELDS_IDS.XRP_UINT32_FLAGS, length=1, byteorder="big")
        tx += int.to_bytes(TF_FULLY_CANONICAL_SIG, length=4, byteorder="big")  # sequence number

        tx += int.to_bytes(STI_FIELDS.STI_UINT32 << 4 | FIELDS_IDS.XRP_UINT32_SEQUENCE, length=1, byteorder="big")
        tx += int.to_bytes(1234, length=4, byteorder="big")  # sequence number

        tx += int.to_bytes(STI_FIELDS.STI_UINT32 << 4 | FIELDS_IDS.XRP_VL_MEMO_FORMAT, length=1, byteorder="big")
        tx += int.to_bytes(int(memo), length=4, byteorder="big")

        tx += int.to_bytes(STI_FIELDS.STI_AMOUNT << 4 | FIELDS_IDS.XRP_UINT64_AMOUNT, length=1, byteorder="big")
        tx += int.to_bytes(0x4000000000000000 | send_amount, length=8, byteorder="big")

        tx += int.to_bytes(STI_FIELDS.STI_AMOUNT << 4 | FIELDS_IDS.XRP_UINT64_FEE, length=1, byteorder="big")
        tx += int.to_bytes(0x4000000000000000 | fees, length=8, byteorder="big")

        tx += int.to_bytes(STI_FIELDS.STI_VL << 4 | FIELDS_IDS.XRP_VL_SIGNING_PUB_KEY, length=1, byteorder="big")
        tx += int.to_bytes(XRP_PUBKEY_SIZE, length=1, byteorder="big")
        tx += addresscodec.decode_account_public_key("aBPM4Dk4bxMFEEBx93yU8DF2FSoUt19SDNPcGRsdzr6h9vhhPAGe")

        tx += int.to_bytes(STI_FIELDS.STI_ACCOUNT << 4 | FIELDS_IDS.XRP_ACCOUNT_ACCOUNT, length=1, byteorder="big")
        tx += int.to_bytes(XRP_ACCOUNT_SIZE, length=1, byteorder="big")
        tx += addresscodec.decode_classic_address("rTooLkitCksh5mQa67eaa2JaY7gzNePtD")

        tx += int.to_bytes(STI_FIELDS.STI_ACCOUNT << 4 | FIELDS_IDS.XRP_ACCOUNT_DESTINATION, length=1, byteorder="big")
        tx += int.to_bytes(XRP_ACCOUNT_SIZE, length=1, byteorder="big")
        tx += addresscodec.decode_classic_address(destination)

        return tx

    def send_simple_sign_tx(self, path: str, fees: int, memo: str, destination: str, send_amount: int) -> RAPDU:
        packed_path = pack_derivation_path(path)
        tx = self._craft_simple_tx(fees=fees, memo=memo, destination=destination, send_amount=send_amount)
        return self._client.exchange(self.CLA, Ins.SIGN, P1.ONLY, P2.CURVE_SECP256K1, packed_path + tx)

    def provide_mpt_descriptor(
        self,
        ticker: str,
        scale: int,
        issuance_id: bytes,
        chain_id: int = 0x80000090,
        app_name: str = "XRP",
        tuid: bytes | None = None,
        corrupt_signature: bool = False,
        p1: int = 0x00,
    ) -> RAPDU:
        """
        Provide a MPT descriptor signed with CAL test key.

        Args:
            ticker: Token ticker symbol (e.g., "USDC", "WETH")
            scale: Number of decimal places (e.g., 6 for USDC, 18 for WETH)
            issuance_id: 24-byte issuance ID for TUID
            chain_id: SLIP-44 coin type (default 0x80000090 for XRP)
            app_name: Application name in the descriptor
            tuid: Raw TUID content, to replace the one built from issuance_id
            corrupt_signature: Change one byte of the signature
            p1: P1 of the APDU, which the app requires to be 0

        Returns:
            RAPDU response from the device
        """
        if tuid is None:
            assert len(issuance_id) == 24, f"Issuance ID must be 24 bytes, got {len(issuance_id)}"
            # Build TUID sub-TLV: tag 0x10 with 24-byte issuance ID (Boilerplate specific example)
            tuid = format_tlv(0x10, issuance_id)

        # Build payload WITHOUT signature for now
        payload = format_tlv(0x01, 0x90)  # STRUCTURE_TYPE: DYNAMIC_TOKEN
        payload += format_tlv(0x02, 0x01)  # VERSION: 1
        payload += format_tlv(0x03, chain_id)  # COIN_TYPE
        payload += format_tlv(0x04, app_name)  # APP: application name
        payload += format_tlv(0x05, ticker)  # TICKER
        payload += format_tlv(0x06, scale)  # MAGNITUDE (scale)
        payload += format_tlv(0x07, tuid)  # TUID

        # Sign the crafted payload and append the signature to it
        signature = bytearray(DYNAMIC_TOKEN_PARTNER.sign(payload))
        if corrupt_signature:
            signature[-1] ^= 0x01
        payload += format_tlv(0x08, bytes(signature))  # SIGNATURE

        # Before sending the mock CAL descriptor, we need to onboard our mock CAL using a PKI certificate
        self._client.exchange_raw(DYNAMIC_TOKEN_PARTNER.get_certificate_payload(self._client.device.type))

        # Send APDU with P2=0 (no chunking for token descriptors)
        return self._exchange(ins=Ins.PROVIDE_MPT_DESCRIPTOR, p1=p1, p2=0x00, data=payload)
