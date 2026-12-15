"""Cifrado/descifrado simétrico y asimétrico de archivos pequeños (S4.7, M5).

Usa la biblioteca ``cryptography``; no implementa algoritmos propios.

* Simétrico autenticado: AES-256-GCM. Una sola clave compartida cifra y
  descifra; la etiqueta GCM detecta clave incorrecta o contenido alterado.
  La clave puede ser aleatoria o derivarse de una frase con Scrypt.
* Asimétrico: RSA-2048 con OAEP/SHA-256. La clave pública cifra y solo la
  privada descifra. OAEP limita el mensaje a k - 2·hLen - 2 bytes
  (256 - 64 - 2 = 190 bytes con RSA-2048 y SHA-256); por eso la demo usa un
  archivo pequeño y rechaza explícitamente los mayores. En la práctica los
  archivos grandes usan cifrado híbrido (RSA protege una clave AES).

Uso:
  python tests_python/crypto_demo.py demo [--file data/crypto_sample.txt]
  echo '{"op": "encrypt", "scheme": "symmetric", ...}' | python tests_python/crypto_demo.py json

Contrato JSON por stdin (para que Go lo invoque sobre un archivo del VFS):
  {"op": "generate_key"}                               -> {"key_b64"}
  {"op": "derive_key", "passphrase", "salt_b64"?}      -> {"key_b64", "salt_b64"}
  {"op": "generate_keypair"}                           -> {"private_key_pem", "public_key_pem"}
  {"op": "encrypt", "scheme": "symmetric", "data_b64", "key_b64", "aad"?}      -> sobre
  {"op": "encrypt", "scheme": "asymmetric", "data_b64", "public_key_pem"}      -> sobre
  {"op": "decrypt", "envelope", "key_b64" | "private_key_pem"}                 -> {"data_b64"}
Los errores se escriben en stderr como {"error", "code"} con código de salida 2.
"""
import argparse
import base64
import hashlib
import json
import os
import sys
from pathlib import Path

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.scrypt import Scrypt

ROOT = Path(__file__).resolve().parents[1]
SAMPLE = ROOT / "data/crypto_sample.txt"
SYMMETRIC = "AES-256-GCM"
ASYMMETRIC = "RSA-2048-OAEP-SHA256"
RSA_BITS = 2048
NONCE_BYTES = 12
KEY_BYTES = 32
MAX_SYMMETRIC_BYTES = 64 * 1024  # mismo límite que un archivo del VFS
OAEP_HASH_BYTES = hashes.SHA256.digest_size


class CryptoError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def b64(data):
    return base64.b64encode(data).decode("ascii")


def unb64(text, label):
    if not isinstance(text, str):
        raise CryptoError("INVALID_INPUT", f"{label} debe ser texto base64")
    try:
        return base64.b64decode(text, validate=True)
    except ValueError as error:
        raise CryptoError("INVALID_INPUT", f"{label} no es base64 válido") from error


def sha256(data):
    return hashlib.sha256(data).hexdigest()


# ----------------------------------------------------------------- simétrico
def generate_key():
    return AESGCM.generate_key(bit_length=KEY_BYTES * 8)


def derive_key(passphrase, salt=None):
    """Clave de 256 bits a partir de una frase compartida (Scrypt, n=2**14)."""
    if not isinstance(passphrase, str) or not passphrase:
        raise CryptoError("INVALID_INPUT", "La frase no puede estar vacía")
    salt = os.urandom(16) if salt is None else salt
    if len(salt) < 16:
        raise CryptoError("INVALID_INPUT", "La sal debe tener al menos 16 bytes")
    key = Scrypt(salt=salt, length=KEY_BYTES, n=2 ** 14, r=8, p=1).derive(passphrase.encode("utf-8"))
    return key, salt


def _check_key(key):
    if not isinstance(key, (bytes, bytearray)) or len(key) != KEY_BYTES:
        raise CryptoError("INVALID_KEY", f"La clave simétrica debe tener {KEY_BYTES} bytes")


def encrypt_symmetric(data, key, aad=""):
    _check_key(key)
    if len(data) > MAX_SYMMETRIC_BYTES:
        raise CryptoError("MESSAGE_TOO_LARGE", f"El archivo supera {MAX_SYMMETRIC_BYTES} bytes")
    nonce = os.urandom(NONCE_BYTES)  # único por cifrado: nunca reutilizar con la misma clave
    ciphertext = AESGCM(bytes(key)).encrypt(nonce, bytes(data), aad.encode("utf-8"))
    return {"scheme": SYMMETRIC, "nonce_b64": b64(nonce), "aad": aad,
            "ciphertext_b64": b64(ciphertext)}


def decrypt_symmetric(envelope, key):
    _check_key(key)
    _check_scheme(envelope, SYMMETRIC)
    nonce = unb64(envelope.get("nonce_b64"), "nonce_b64")
    if len(nonce) != NONCE_BYTES:
        raise CryptoError("INVALID_INPUT", "nonce de longitud inválida")
    try:
        return AESGCM(bytes(key)).decrypt(nonce, unb64(envelope.get("ciphertext_b64"), "ciphertext_b64"),
                                          str(envelope.get("aad", "")).encode("utf-8"))
    except InvalidTag as error:
        raise CryptoError("AUTH_FAILED", "Clave incorrecta o contenido alterado (etiqueta GCM inválida)") from error


# ---------------------------------------------------------------- asimétrico
def generate_keypair():
    private_key = rsa.generate_private_key(public_exponent=65537, key_size=RSA_BITS)
    private_pem = private_key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                            serialization.NoEncryption())
    public_pem = private_key.public_key().public_bytes(serialization.Encoding.PEM,
                                                       serialization.PublicFormat.SubjectPublicKeyInfo)
    return private_pem.decode("ascii"), public_pem.decode("ascii")


def max_asymmetric_bytes(key_bits=RSA_BITS):
    return key_bits // 8 - 2 * OAEP_HASH_BYTES - 2


def _oaep():
    return padding.OAEP(mgf=padding.MGF1(algorithm=hashes.SHA256()), algorithm=hashes.SHA256(), label=None)


def _load_public(pem):
    try:
        key = serialization.load_pem_public_key(pem.encode("ascii"))
    except (ValueError, TypeError, AttributeError) as error:
        raise CryptoError("INVALID_KEY", "Clave pública PEM inválida") from error
    if not isinstance(key, rsa.RSAPublicKey):
        raise CryptoError("INVALID_KEY", "Se requiere una clave pública RSA")
    return key


def _load_private(pem):
    try:
        key = serialization.load_pem_private_key(pem.encode("ascii"), password=None)
    except (ValueError, TypeError, AttributeError) as error:
        raise CryptoError("INVALID_KEY", "Clave privada PEM inválida") from error
    if not isinstance(key, rsa.RSAPrivateKey):
        raise CryptoError("INVALID_KEY", "Se requiere una clave privada RSA")
    return key


def encrypt_asymmetric(data, public_pem):
    key = _load_public(public_pem)
    limit = max_asymmetric_bytes(key.key_size)
    if len(data) > limit:
        raise CryptoError("MESSAGE_TOO_LARGE",
                          f"RSA-OAEP con {key.key_size} bits admite como máximo {limit} bytes; "
                          f"el archivo tiene {len(data)}. Para archivos grandes se usa cifrado híbrido.")
    # El sobre no publica un hash del texto plano: en archivos pequeños permitiría adivinarlo.
    return {"scheme": ASYMMETRIC, "ciphertext_b64": b64(key.encrypt(bytes(data), _oaep()))}


def decrypt_asymmetric(envelope, private_pem):
    _check_scheme(envelope, ASYMMETRIC)
    key = _load_private(private_pem)
    try:
        return key.decrypt(unb64(envelope.get("ciphertext_b64"), "ciphertext_b64"), _oaep())
    except ValueError as error:
        raise CryptoError("AUTH_FAILED", "La clave privada no corresponde o el texto cifrado fue alterado") from error


def _check_scheme(envelope, scheme):
    if not isinstance(envelope, dict) or envelope.get("scheme") != scheme:
        raise CryptoError("INVALID_INPUT", f"Se esperaba un sobre {scheme}")


# ----------------------------------------------------------------------- demo
def demo(data, passphrase="yacheos-demo"):
    """Secuencia reproducible del informe: roundtrip, diferencia y clave incorrecta."""
    report = {"file_bytes": len(data), "file_sha256": sha256(data)}

    key, salt = derive_key(passphrase)
    envelope = encrypt_symmetric(data, key, aad="/home/alumno/secreto.txt")
    ciphertext = unb64(envelope["ciphertext_b64"], "ciphertext_b64")
    wrong_key, _ = derive_key(passphrase + "-incorrecta", salt)
    tampered = dict(envelope, ciphertext_b64=b64(bytes([ciphertext[0] ^ 1]) + ciphertext[1:]))
    report["symmetric"] = {
        "scheme": SYMMETRIC, "key": "Scrypt(frase compartida, sal de 16 B)", "salt_b64": b64(salt),
        "ciphertext_bytes": len(ciphertext), "overhead_bytes": len(ciphertext) - len(data) + NONCE_BYTES,
        "ciphertext_differs": data not in ciphertext,
        "roundtrip_exact": decrypt_symmetric(envelope, key) == data,
        "wrong_key_rejected": _fails(lambda: decrypt_symmetric(envelope, wrong_key)),
        "tampering_rejected": _fails(lambda: decrypt_symmetric(tampered, key)),
        "two_encryptions_differ": encrypt_symmetric(data, key)["ciphertext_b64"] != envelope["ciphertext_b64"],
    }

    private_pem, public_pem = generate_keypair()
    other_private, _ = generate_keypair()
    sealed = encrypt_asymmetric(data, public_pem)
    sealed_bytes = unb64(sealed["ciphertext_b64"], "ciphertext_b64")
    report["asymmetric"] = {
        "scheme": ASYMMETRIC, "max_plaintext_bytes": max_asymmetric_bytes(), "ciphertext_bytes": len(sealed_bytes),
        "ciphertext_differs": data not in sealed_bytes,
        "roundtrip_exact": decrypt_asymmetric(sealed, private_pem) == data,
        "wrong_private_key_rejected": _fails(lambda: decrypt_asymmetric(sealed, other_private)),
        "oversized_file_rejected": _fails(lambda: encrypt_asymmetric(b"x" * (max_asymmetric_bytes() + 1),
                                                                     public_pem), "MESSAGE_TOO_LARGE"),
    }
    return report


def _fails(action, code="AUTH_FAILED"):
    try:
        action()
    except CryptoError as error:
        return error.code == code
    return False


# ----------------------------------------------------------------------- JSON
def handle_request(request):
    if not isinstance(request, dict):
        raise CryptoError("INVALID_INPUT", "La solicitud debe ser un objeto JSON")
    op = request.get("op")
    if op == "generate_key":
        return {"key_b64": b64(generate_key())}
    if op == "derive_key":
        salt = unb64(request["salt_b64"], "salt_b64") if "salt_b64" in request else None
        key, salt = derive_key(request.get("passphrase"), salt)
        return {"key_b64": b64(key), "salt_b64": b64(salt)}
    if op == "generate_keypair":
        private_pem, public_pem = generate_keypair()
        return {"private_key_pem": private_pem, "public_key_pem": public_pem}
    if op == "encrypt":
        data = unb64(request.get("data_b64"), "data_b64")
        if request.get("scheme") == "symmetric":
            aad = request.get("aad", "")
            if not isinstance(aad, str):
                raise CryptoError("INVALID_INPUT", "aad debe ser texto")
            return encrypt_symmetric(data, unb64(request.get("key_b64"), "key_b64"), aad)
        if request.get("scheme") == "asymmetric":
            return encrypt_asymmetric(data, _text(request, "public_key_pem"))
        raise CryptoError("INVALID_INPUT", "scheme debe ser symmetric o asymmetric")
    if op == "decrypt":
        envelope = request.get("envelope")
        if isinstance(envelope, dict) and envelope.get("scheme") == ASYMMETRIC:
            data = decrypt_asymmetric(envelope, _text(request, "private_key_pem"))
        else:
            data = decrypt_symmetric(envelope, unb64(request.get("key_b64"), "key_b64"))
        return {"data_b64": b64(data), "sha256": sha256(data)}
    raise CryptoError("INVALID_INPUT", f"Operación no soportada: {op!r}")


def _text(request, field):
    value = request.get(field)
    if not isinstance(value, str):
        raise CryptoError("INVALID_INPUT", f"Falta {field}")
    return value


def main(argv=None):
    parser = argparse.ArgumentParser(description="Demostración de cifrado simétrico y asimétrico")
    sub = parser.add_subparsers(dest="command", required=True)
    demo_parser = sub.add_parser("demo", help="secuencia reproducible sobre un archivo pequeño")
    demo_parser.add_argument("--file", type=Path, default=SAMPLE)
    sub.add_parser("json", help="lee una solicitud JSON de stdin")
    args = parser.parse_args(argv)
    try:
        if args.command == "demo":
            result = demo(args.file.read_bytes())
        else:
            try:
                request = json.load(sys.stdin)
            except json.JSONDecodeError as error:
                raise CryptoError("INVALID_INPUT", f"JSON inválido: {error}") from error
            result = handle_request(request)
    except CryptoError as error:
        print(json.dumps({"error": str(error), "code": error.code}, ensure_ascii=False), file=sys.stderr)
        return 2
    except OSError as error:
        print(json.dumps({"error": str(error), "code": "IO_ERROR"}, ensure_ascii=False), file=sys.stderr)
        return 2
    print(json.dumps(result, ensure_ascii=False, indent=2 if args.command == "demo" else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
