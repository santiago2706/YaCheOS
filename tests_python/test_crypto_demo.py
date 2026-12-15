"""S4.7: cifrado simétrico/asimétrico reproducible y contrato JSON para Go."""
import base64
import json
import subprocess
import sys
from pathlib import Path

import pytest

pytest.importorskip("cryptography", reason="instala tests_python/requirements.txt")

from crypto_demo import (ASYMMETRIC, SYMMETRIC, CryptoError, decrypt_asymmetric, decrypt_symmetric, demo,
                         derive_key, encrypt_asymmetric, encrypt_symmetric, generate_key, generate_keypair,
                         handle_request, max_asymmetric_bytes)

SCRIPT = Path(__file__).resolve().parent / "crypto_demo.py"
SAMPLE = Path(__file__).resolve().parents[1] / "data/crypto_sample.txt"


@pytest.fixture(scope="module")
def keypair():
    return generate_keypair()


@pytest.fixture(scope="module")
def other_keypair():
    return generate_keypair()


def ciphertext(envelope):
    return base64.b64decode(envelope["ciphertext_b64"])


def test_sample_file_fits_both_schemes():
    data = SAMPLE.read_bytes()
    assert 0 < len(data) <= max_asymmetric_bytes() == 190


@pytest.mark.parametrize("data", [b"", b"a", SAMPLE.read_bytes(), bytes(range(256)) * 256],
                         ids=["vacio", "un_byte", "muestra", "64kb"])
def test_symmetric_roundtrip_is_exact_and_ciphertext_differs(data):
    key = generate_key()
    envelope = encrypt_symmetric(data, key, aad="/home/alumno/a.txt")
    assert envelope["scheme"] == SYMMETRIC
    assert len(ciphertext(envelope)) == len(data) + 16  # etiqueta GCM de 16 bytes
    if data:
        assert data not in ciphertext(envelope)
    assert decrypt_symmetric(envelope, key) == data


def test_symmetric_rejects_wrong_key_tampering_and_aad_change():
    data = SAMPLE.read_bytes()
    key = generate_key()
    envelope = encrypt_symmetric(data, key, aad="/home/alumno/a.txt")
    raw = ciphertext(envelope)
    cases = [
        (envelope, generate_key()),
        (dict(envelope, ciphertext_b64=base64.b64encode(raw[:-1] + bytes([raw[-1] ^ 1])).decode()), key),
        (dict(envelope, aad="/home/root/a.txt"), key),
    ]
    for candidate, candidate_key in cases:
        with pytest.raises(CryptoError) as error:
            decrypt_symmetric(candidate, candidate_key)
        assert error.value.code == "AUTH_FAILED"


def test_nonce_is_fresh_for_each_encryption():
    key = generate_key()
    first, second = (encrypt_symmetric(b"mismo texto", key) for _ in range(2))
    assert first["nonce_b64"] != second["nonce_b64"]
    assert first["ciphertext_b64"] != second["ciphertext_b64"]


def test_shared_passphrase_derives_same_key_only_with_same_salt():
    key, salt = derive_key("clave compartida")
    assert derive_key("clave compartida", salt)[0] == key
    assert derive_key("clave compartida")[0] != key  # otra sal
    assert derive_key("otra frase", salt)[0] != key
    with pytest.raises(CryptoError):
        derive_key("", salt)
    with pytest.raises(CryptoError):
        derive_key("x", b"corta")


def test_asymmetric_roundtrip_and_wrong_private_key(keypair, other_keypair):
    private_pem, public_pem = keypair
    data = SAMPLE.read_bytes()
    sealed = encrypt_asymmetric(data, public_pem)
    assert sealed["scheme"] == ASYMMETRIC and len(ciphertext(sealed)) == 256
    assert data not in ciphertext(sealed)
    assert decrypt_asymmetric(sealed, private_pem) == data
    assert encrypt_asymmetric(data, public_pem)["ciphertext_b64"] != sealed["ciphertext_b64"]  # OAEP aleatorio
    with pytest.raises(CryptoError) as error:
        decrypt_asymmetric(sealed, other_keypair[0])
    assert error.value.code == "AUTH_FAILED"


def test_asymmetric_size_limit_is_explicit(keypair):
    private_pem, public_pem = keypair
    limit = max_asymmetric_bytes()
    assert decrypt_asymmetric(encrypt_asymmetric(b"z" * limit, public_pem), private_pem) == b"z" * limit
    with pytest.raises(CryptoError) as error:
        encrypt_asymmetric(b"z" * (limit + 1), public_pem)
    assert error.value.code == "MESSAGE_TOO_LARGE" and "190" in str(error.value)


def test_envelopes_do_not_leak_plaintext_digest(keypair):
    data = SAMPLE.read_bytes()
    for envelope in (encrypt_symmetric(data, generate_key()), encrypt_asymmetric(data, keypair[1])):
        assert not any("sha" in field for field in envelope)


def test_schemes_cannot_be_mixed(keypair):
    key = generate_key()
    symmetric = encrypt_symmetric(b"hola", key)
    with pytest.raises(CryptoError):
        decrypt_asymmetric(symmetric, keypair[0])
    with pytest.raises(CryptoError):
        decrypt_symmetric(encrypt_asymmetric(b"hola", keypair[1]), key)
    with pytest.raises(CryptoError):
        encrypt_symmetric(b"hola", b"corta")
    with pytest.raises(CryptoError):
        encrypt_asymmetric(b"hola", "no es PEM")


def test_demo_report_satisfies_dod():
    report = demo(SAMPLE.read_bytes())
    assert all(report["symmetric"][k] for k in ("ciphertext_differs", "roundtrip_exact", "wrong_key_rejected",
                                                 "tampering_rejected", "two_encryptions_differ"))
    assert all(report["asymmetric"][k] for k in ("ciphertext_differs", "roundtrip_exact",
                                                  "wrong_private_key_rejected", "oversized_file_rejected"))


def run_json(request):
    return subprocess.run([sys.executable, str(SCRIPT), "json"], input=json.dumps(request),
                          capture_output=True, text=True, timeout=60)


def test_json_contract_symmetric_roundtrip():
    key = json.loads(run_json({"op": "generate_key"}).stdout)["key_b64"]
    data_b64 = base64.b64encode(SAMPLE.read_bytes()).decode()
    encrypted = run_json({"op": "encrypt", "scheme": "symmetric", "data_b64": data_b64, "key_b64": key,
                          "aad": "/home/alumno/nota.txt"})
    assert encrypted.returncode == 0, encrypted.stderr
    envelope = json.loads(encrypted.stdout)
    decrypted = run_json({"op": "decrypt", "envelope": envelope, "key_b64": key})
    assert decrypted.returncode == 0, decrypted.stderr
    assert json.loads(decrypted.stdout)["data_b64"] == data_b64


def test_json_contract_asymmetric_roundtrip_in_process():
    pair = handle_request({"op": "generate_keypair"})
    data_b64 = base64.b64encode(b"secreto").decode()
    envelope = handle_request({"op": "encrypt", "scheme": "asymmetric", "data_b64": data_b64,
                               "public_key_pem": pair["public_key_pem"]})
    result = handle_request({"op": "decrypt", "envelope": envelope, "private_key_pem": pair["private_key_pem"]})
    assert result["data_b64"] == data_b64


@pytest.mark.parametrize("request_body,code", [
    ({"op": "desconocida"}, "INVALID_INPUT"),
    ({"op": "encrypt", "scheme": "symmetric", "data_b64": "%%%", "key_b64": "AA=="}, "INVALID_INPUT"),
    ({"op": "encrypt", "scheme": "symmetric", "data_b64": "aG9sYQ==", "key_b64": "AA=="}, "INVALID_KEY"),
    ({"op": "decrypt", "envelope": {"scheme": SYMMETRIC, "nonce_b64": base64.b64encode(b"0" * 12).decode(),
                                    "ciphertext_b64": base64.b64encode(b"x" * 20).decode()},
      "key_b64": base64.b64encode(b"k" * 32).decode()}, "AUTH_FAILED"),
], ids=["operacion", "base64", "clave_corta", "clave_incorrecta"])
def test_json_errors_go_to_stderr_without_partial_output(request_body, code):
    completed = run_json(request_body)
    assert completed.returncode == 2
    assert not completed.stdout
    assert json.loads(completed.stderr)["code"] == code


def test_invalid_json_input_is_reported():
    completed = subprocess.run([sys.executable, str(SCRIPT), "json"], input="{no json",
                               capture_output=True, text=True, timeout=60)
    assert completed.returncode == 2 and json.loads(completed.stderr)["code"] == "INVALID_INPUT"
