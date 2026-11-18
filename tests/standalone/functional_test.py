"""
./speculos.py --log-level automation:DEBUG ~/app-xrp/bin/app.elf &

export LEDGER_PROXY_ADDRESS=127.0.0.1 LEDGER_PROXY_PORT=9999
pytest-3 -v -s
"""

import json
from pathlib import Path
from typing import Any

import pytest
from ledgered.devices import Device, DeviceType  # type: ignore [import]
from ledgerwallet.params import Bip32Path  # type: ignore [import]
from ragger.backend import BackendInterface, RaisePolicy
from ragger.bip import CurveChoice, calculate_public_key_and_chaincode
from ragger.error import ExceptionRAPDU
from ragger.navigator import Navigator, NavIns, NavInsID
from ragger.navigator.navigation_scenario import NavigateWithScenario

from .utils import DEFAULT_BIP32_PATH, DEFAULT_PATH, format_tlv, verify_ecdsa_secp256k1, verify_version
from .xrp import Errors, Ins, XRPClient


def test_app_configuration(backend: BackendInterface, navigator: Navigator, default_screenshot_path: Path):
    xrp = XRPClient(backend, navigator)
    version = xrp.get_configuration()
    verify_version(default_screenshot_path, version)


def test_sign_too_large(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    max_size = 10001
    payload = DEFAULT_BIP32_PATH + b"a" * (max_size - 4)
    try:
        backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
        with xrp.sign(payload):
            pass
        pytest.fail("Expected SW_WRONG_LENGTH or SW_INTERNAL_3 but exchange succeeded")
    except ExceptionRAPDU as rapdu:
        assert rapdu.status in [Errors.SW_WRONG_LENGTH, Errors.SW_INTERNAL_3]


def test_sign_invalid_tx(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    payload = DEFAULT_BIP32_PATH + b"a" * (40)
    try:
        backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
        with xrp.sign(payload):
            pass
        pytest.fail("Expected SW_INTERNAL_1, SW_INVALID_STATE or SW_INTERNAL_2 but exchange succeeded")
    except ExceptionRAPDU as rapdu:
        assert rapdu.status in [Errors.SW_INTERNAL_1, Errors.SW_INVALID_STATE, Errors.SW_INTERNAL_2]


def test_path_too_long(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    path = Bip32Path.build(DEFAULT_PATH + "/0/0/0/0/0/0")
    try:
        xrp.get_pubkey_no_confirm(path)
        pytest.fail("Expected SW_INVALID_PATH but exchange succeeded")
    except ExceptionRAPDU as rapdu:
        assert rapdu.status == Errors.SW_INVALID_PATH


def test_path_buffer_bytes_and_length_consistency(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    path = Bip32Path.build(DEFAULT_PATH)
    # Manually construct an APDU with inconsistent path length and byte buffer size
    # The path length indicates 5 elements, but we only provide bytes for 4 elements
    payload = path[:-4]  # Remove last 4 bytes to create inconsistency
    try:
        backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
        xrp.get_pubkey_no_confirm(path=payload)
        pytest.fail("Expected SW_INVALID_PATH but exchange succeeded")
    except ExceptionRAPDU as rapdu:
        assert rapdu.status == Errors.SW_INVALID_PATH


def test_get_public_key_no_confirm(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    key_len, key_data, chain_len, chain_data = xrp.get_pubkey_no_confirm(chain_code=True)
    ref_public_key, ref_chain_code = calculate_public_key_and_chaincode(
        CurveChoice.Secp256k1, DEFAULT_PATH, compress_public_key=True
    )
    assert key_data == ref_public_key
    assert chain_data == ref_chain_code
    print(f"   Pub Key[{key_len}]: {key_data}")
    print(f"Chain code[{chain_len}]: {ref_chain_code}")


def test_get_public_key_confirm(
    backend: BackendInterface,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
):
    xrp = XRPClient(backend, navigator)
    with xrp.get_pubkey_confirm():
        scenario_navigator.address_review_approve()

    # Check the status (Asynchronous)
    reply = xrp.get_async_response()
    assert reply and reply.status == Errors.SW_SUCCESS


def test_get_public_key_confirm_ed25519(
    backend: BackendInterface,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
):
    xrp = XRPClient(backend, navigator)
    with xrp.get_pubkey_confirm_ed25519():
        scenario_navigator.address_review_approve()

    # Check the status (Asynchronous)
    reply = xrp.get_async_response()
    assert reply and reply.status == Errors.SW_SUCCESS


def test_get_public_key_reject(
    backend: BackendInterface,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
):
    xrp = XRPClient(backend, navigator)

    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.get_pubkey_confirm():
            scenario_navigator.address_review_reject()

    # Assert we have received a refusal
    assert err.value.status == Errors.SW_WRONG_ADDRESS
    assert len(err.value.data) == 0


def test_sign_reject(
    backend: BackendInterface,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
):
    xrp = XRPClient(backend, navigator)

    # pragma pylint: disable=line-too-long
    # Transaction extracted from testcases/01-payment/01-basic.raw
    transaction = "120000228000000024000000036140000000000F424068400000000000000F732102B79DA34F4551CA976B66AA78A55C43707EC2BB2BEC39F95BD53F24E2E45A9E6781140511E17DB83BB6F113939D67BC8EA539EDC926FC83140511E17DB83BB6F113939D67BC8EA539EDC926FC"  # noqa: E501
    # pragma pylint: enable=line-too-long

    # Convert message to bytes
    message = bytes.fromhex(transaction)

    # Send the APDU (Asynchronous)
    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.sign(DEFAULT_BIP32_PATH + message):
            scenario_navigator.review_reject()

    # Assert we have received a refusal
    assert err.value.status == Errors.SW_WRONG_ADDRESS
    assert len(err.value.data) == 0


_blind_signing_on = [False]


def _enable_blind_signing(device: Device, navigator: Navigator) -> None:
    if _blind_signing_on[0]:
        return
    if device.type is DeviceType.APEX_P:
        coordinates = (263, 95)
    else:
        coordinates = (348, 132)
    navigator.navigate(
        [
            NavInsID.USE_CASE_HOME_SETTINGS,
            NavIns(NavInsID.TOUCH, coordinates),
            NavInsID.USE_CASE_SETTINGS_MULTI_PAGE_EXIT,
        ],
        screen_change_before_first_instruction=False,
    )
    _blind_signing_on[0] = True


def _check_blind_sign_rejection(backend: BackendInterface, xrp: XRPClient, message: bytes) -> None:
    backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
    with pytest.raises(ExceptionRAPDU) as e:
        with xrp.sign(DEFAULT_BIP32_PATH + message):
            pass  # error APDU sent synchronously from ui_error_blind_signing()
    assert e.value.status == Errors.SW_WRONG_ADDRESS


def test_blind_signing_disabled_go_to_settings(
    backend: BackendInterface,
    navigator: Navigator,
    test_name: str,
    default_screenshot_path: Path,
) -> None:
    if backend.device.is_nano:
        pytest.skip("This feature does not exist on Nano devices")

    xrp = XRPClient(backend, navigator)
    with open(Path(__file__).parent / "testcases/blind-sign/02-unknown-tx-type.raw", "rb") as f:
        message = f.read()

    _check_blind_sign_rejection(backend, xrp, message)
    navigator.navigate_until_text_and_compare(
        navigate_instruction=NavInsID.USE_CASE_CHOICE_CONFIRM,
        validation_instructions=[NavInsID.USE_CASE_SETTINGS_MULTI_PAGE_EXIT],
        text="^Blind signing$",
        path=default_screenshot_path,
        test_case_name=test_name,
    )


def test_blind_signing_disabled_go_to_menu(
    backend: BackendInterface,
    navigator: Navigator,
    test_name: str,
    default_screenshot_path: Path,
) -> None:
    xrp = XRPClient(backend, navigator)
    with open(Path(__file__).parent / "testcases/blind-sign/02-unknown-tx-type.raw", "rb") as f:
        message = f.read()

    if backend.device.is_nano:
        validation_instructions = [NavInsID.BOTH_CLICK]
        pattern = "Blind signing"
    else:
        validation_instructions = [NavInsID.USE_CASE_CHOICE_REJECT]
        pattern = "Enable blind signing"

    _check_blind_sign_rejection(backend, xrp, message)
    navigator.navigate_until_text_and_compare(
        navigate_instruction=NavInsID.USE_CASE_CHOICE_CONFIRM,
        validation_instructions=validation_instructions,
        text=pattern,
        path=default_screenshot_path,
        test_case_name=test_name,
    )
    backend.wait_for_home_screen()


def _send_descriptors(xrp: XRPClient, raw_tx_path: str) -> None:
    """Send the MPT descriptors of <case>.descriptors.json, if the file exists.
    The app keeps them only for the SIGN command that follows."""
    descriptor_path = Path(raw_tx_path).with_suffix(".descriptors.json")
    if not descriptor_path.exists():
        return
    with open(descriptor_path) as fp:
        descriptors = json.load(fp)
    for descriptor in descriptors:
        print(f"Sending MPT descriptor: {descriptor}")
        reply = xrp.provide_mpt_descriptor(
            ticker=descriptor["ticker"],
            scale=descriptor["scale"],
            issuance_id=bytes.fromhex(descriptor["issuance_id"]),
            chain_id=descriptor.get("chain_id", 0x80000090),
        )
        assert reply.status == Errors.SW_SUCCESS


def test_blind_sign_enabled(
    backend: BackendInterface,
    device: Device,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
    blind_sign_raw_tx_path: str,
):
    """Blind signing enabled: review and approve any blind-sign tx."""
    if backend.device.is_nano:
        pytest.skip("This feature does not exist on Nano devices")
    xrp = XRPClient(backend, navigator)
    with open(blind_sign_raw_tx_path, "rb") as f:
        message = f.read()

    snapname = Path(blind_sign_raw_tx_path).stem

    _enable_blind_signing(device, navigator)

    backend.wait_for_home_screen()
    _send_descriptors(xrp, blind_sign_raw_tx_path)
    with xrp.sign(DEFAULT_BIP32_PATH + message):
        scenario_navigator.review_approve_with_warning(
            test_name=f"blind-sign/{snapname}",
        )

    print("Blind signing enabled, user should be able to review and approve the transaction")
    reply = xrp.get_async_response()
    print(f"Received reply: {reply}")
    assert reply and reply.status == Errors.SW_SUCCESS


def test_sign_valid_tx(
    backend: BackendInterface,
    device: Device,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
    raw_tx_path: str,
):
    if raw_tx_path.endswith("19-really-stupid-tx.raw"):
        pytest.skip(f"skip invalid tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("22-xrp-reserved-ticker.raw"):
        pytest.skip(f"skip rejected-currency tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("24-invalid-path-step-type.raw"):
        pytest.skip(f"skip invalid-path-step tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("03-invalid-vector-length.raw"):
        pytest.skip(f"skip invalid-vector-length tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("25-nested-transaction-type.raw"):
        pytest.skip(f"skip nested-transaction-type tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("26-duplicate-transaction-type.raw"):
        pytest.skip(f"skip duplicate-transaction-type tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("06-unknown-flag.raw"):
        pytest.skip(f"skip unknown-flag tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("07-trustline-flag.raw"):
        pytest.skip(f"skip trustline-flag tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("08-duplicate-flags.raw"):
        pytest.skip(f"skip duplicate-flags tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("27-unrecognized-field.raw"):
        pytest.skip(f"skip unrecognized-field tx from '{Path(raw_tx_path).stem}'")
    if raw_tx_path.endswith("28-all-zero-currency-issued-amount.raw"):
        pytest.skip(f"skip all-zero-currency tx from '{Path(raw_tx_path).stem}'")

    print(f"Raw transaction path: {raw_tx_path}")

    xrp = XRPClient(backend, navigator)

    with open(raw_tx_path, "rb") as fp:
        tx = fp.read()

    index = raw_tx_path.index("/testcases/") + len("/testcases/")
    snapdir = str(Path(raw_tx_path[index:]).with_suffix(""))

    _send_descriptors(xrp, raw_tx_path)

    backend.wait_for_home_screen()
    if not device.touchable:
        text = "^Sign transaction?"
    else:
        text = "^Hold to sign$"
    with xrp.sign(DEFAULT_BIP32_PATH + tx):
        scenario_navigator.review_approve(test_name=snapdir, custom_screen_text=text)

    reply = xrp.get_async_response()
    assert reply and reply.status == Errors.SW_SUCCESS

    # Verify signature
    verify_ecdsa_secp256k1(tx, reply.data, raw_tx_path)


def test_sign_rejected_currency(backend: BackendInterface, navigator: Navigator):
    """Currency with standard-code structure but reserved 'XRP' ticker must be rejected."""
    xrp = XRPClient(backend, navigator)

    tx_path = Path(__file__).parent / "testcases/01-payment/22-xrp-reserved-ticker.raw"
    with open(tx_path, "rb") as fp:
        tx = fp.read()

    backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.sign(DEFAULT_BIP32_PATH + tx):
            pass  # error is synchronous — returned before yield
    assert err.value.status != Errors.SW_SUCCESS


def test_sign_invalid_path_step_type(backend: BackendInterface, navigator: Navigator):
    """Composite path step type 0x11 (account|currency bitmask) is forbidden by the XRPL
    spec; only 0x01, 0x10, 0x20, 0x30 are valid. The parser must reject it."""
    xrp = XRPClient(backend, navigator)

    tx_path = Path(__file__).parent / "testcases/01-payment/24-invalid-path-step-type.raw"
    with open(tx_path, "rb") as fp:
        tx = fp.read()

    backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.sign(DEFAULT_BIP32_PATH + tx):
            pass  # error is synchronous — returned before yield
    assert err.value.status != Errors.SW_SUCCESS


def test_sign_all_zero_currency_issued_amount(backend: BackendInterface, navigator: Navigator):
    """An all-zero currency in a 48-byte issued Amount is the reserved native-XRP
    encoding, but this form always carries an issuer; it must not clear-sign as
    plain XRP with an attacker-chosen issuer."""
    xrp = XRPClient(backend, navigator)

    tx_path = Path(__file__).parent / "testcases/01-payment/28-all-zero-currency-issued-amount.raw"
    with open(tx_path, "rb") as fp:
        tx = fp.read()

    backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.sign(DEFAULT_BIP32_PATH + tx):
            pass  # error is synchronous — returned before yield
    assert err.value.status != Errors.SW_SUCCESS


def test_sign_rejected_tx(backend: BackendInterface, navigator: Navigator, rejected_raw_tx_path: str):
    """Every vector in testcases/rejected/ is invalid: the app must return an
    error before any review screen."""
    xrp = XRPClient(backend, navigator)
    with open(rejected_raw_tx_path, "rb") as fp:
        tx = fp.read()

    _send_descriptors(xrp, rejected_raw_tx_path)
    backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
    with pytest.raises(ExceptionRAPDU) as err:
        with xrp.sign(DEFAULT_BIP32_PATH + tx):
            pass  # error is synchronous — returned before yield
    assert err.value.status != Errors.SW_SUCCESS


# The SDK checks the descriptor structure, the signature, the version and the
# application name. The app then checks the coin type, ticker, scale and TUID.
INVALID_DESCRIPTORS: dict[str, dict[str, Any]] = {
    "wrong-coin-type": {"chain_id": 0x8000003C},
    "wrong-app-name": {"app_name": "Ethereum"},
    "corrupt-signature": {"corrupt_signature": True},
    "empty-ticker": {"ticker": ""},
    "ticker-with-space": {"ticker": "T T"},
    "ticker-too-long": {"ticker": "ABCDEFGHIJKLM"},
    "scale-too-large": {"scale": 20},
    "short-issuance-id": {"tuid": format_tlv(0x10, bytes(23))},
    "unknown-tuid-tag": {"tuid": format_tlv(0x11, bytes(24))},
}


@pytest.mark.parametrize("case", INVALID_DESCRIPTORS)
def test_provide_mpt_descriptor_invalid(backend: BackendInterface, navigator: Navigator, case: str):
    xrp = XRPClient(backend, navigator)
    backend.raise_policy = RaisePolicy.RAISE_NOTHING

    args: dict[str, Any] = {"ticker": "TST", "scale": 2, "issuance_id": bytes(24)} | INVALID_DESCRIPTORS[case]
    reply = xrp.provide_mpt_descriptor(**args)
    assert reply.status == Errors.SW_INCORRECT_DATA


def test_provide_mpt_descriptor_wrong_p1(backend: BackendInterface, navigator: Navigator):
    xrp = XRPClient(backend, navigator)
    backend.raise_policy = RaisePolicy.RAISE_NOTHING

    reply = xrp.provide_mpt_descriptor(ticker="TST", scale=2, issuance_id=bytes(24), p1=0x01)
    assert reply.status == Errors.SW_INVALIDP1P2


def test_provide_mpt_descriptor_pool_full(backend: BackendInterface, navigator: Navigator):
    """The app stores 2 descriptors. An invalid descriptor deletes the stored ones."""
    xrp = XRPClient(backend, navigator)
    backend.raise_policy = RaisePolicy.RAISE_NOTHING

    def send(index: int) -> int:
        return xrp.provide_mpt_descriptor(ticker="TST", scale=2, issuance_id=bytes([index]) * 24).status

    # Another command first, so that no descriptor stays from a previous test
    xrp.get_configuration()
    assert send(1) == Errors.SW_SUCCESS
    assert send(2) == Errors.SW_SUCCESS
    assert send(3) == Errors.SW_INSUFFICIENT_MEMORY

    # The invalid descriptor empties the pool, so two descriptors fit again
    reply = xrp.provide_mpt_descriptor(ticker="TST", scale=20, issuance_id=bytes(24))
    assert reply.status == Errors.SW_INCORRECT_DATA
    assert send(4) == Errors.SW_SUCCESS
    assert send(5) == Errors.SW_SUCCESS

    # Another command deletes the stored descriptors, so that the next test
    # starts with an empty pool
    xrp.get_configuration()


@pytest.mark.parametrize("interruption", ["other-command", "truncated-sign"])
def test_mpt_descriptor_dropped_by_other_command(
    backend: BackendInterface,
    device: Device,
    navigator: Navigator,
    scenario_navigator: NavigateWithScenario,
    interruption: str,
):
    """The app keeps a descriptor only for the SIGN command right after it. With
    another command or a truncated SIGN in between, the MPT Payment must go to
    blind signing."""
    if backend.device.is_nano:
        pytest.skip("This feature does not exist on Nano devices")
    xrp = XRPClient(backend, navigator)
    tx_path = Path(__file__).parent / "testcases/blind-sign/05-mpt-payment-no-descriptor.raw"
    with open(tx_path, "rb") as fp:
        tx = fp.read()

    _enable_blind_signing(device, navigator)
    backend.wait_for_home_screen()

    # Same descriptor as testcases/01-payment/29-mpt-amount.descriptors.json
    xrp.provide_mpt_descriptor(
        ticker="TST", scale=2, issuance_id=bytes.fromhex("0631381B71048C4D35D2044917EE3C26F60E6CA8FC954A71")
    )
    if interruption == "other-command":
        xrp.get_configuration()
    else:
        # Lc is 5 but only 1 data byte follows
        backend.raise_policy = RaisePolicy.RAISE_NOTHING
        reply = backend.exchange_raw(bytes([XRPClient.CLA, Ins.SIGN, 0x00, 0x00, 0x05, 0x00]))
        backend.raise_policy = RaisePolicy.RAISE_ALL_BUT_0x9000
        assert reply.status != Errors.SW_SUCCESS

    # The screens are the same as for the vector without a descriptor
    with xrp.sign(DEFAULT_BIP32_PATH + tx):
        scenario_navigator.review_approve_with_warning(test_name="blind-sign/05-mpt-payment-no-descriptor")
    reply = xrp.get_async_response()
    assert reply and reply.status == Errors.SW_SUCCESS
