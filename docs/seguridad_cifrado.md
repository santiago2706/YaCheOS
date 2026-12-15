# M5 · Cifrado y descifrado de archivos (S4.7)

**Responsable:** Integrante 4 (Python, QA y analítica) · **Integración prevista:** Integrante 1 (Go, VFS)
**Código:** [`tests_python/crypto_demo.py`](../tests_python/crypto_demo.py) · **Pruebas:** [`tests_python/test_crypto_demo.py`](../tests_python/test_crypto_demo.py) · **Archivo de prueba:** [`data/crypto_sample.txt`](../data/crypto_sample.txt)

## 1. Objetivo y alcance

Demostrar, sobre un archivo pequeño, que el contenido cifrado difiere del original, que se recuperan **exactamente** los bytes originales con la clave correcta y que una clave incorrecta falla. Se usa la biblioteca `cryptography` (PyCA); no se diseña ningún algoritmo criptográfico propio. El simulador no toca el almacenamiento real del equipo: Go entrega los bytes del archivo virtual por JSON y guarda el sobre resultante en el VFS.

| Aspecto | Simétrico | Asimétrico |
|---|---|---|
| Algoritmo | AES-256-GCM (cifrado autenticado, AEAD) | RSA-2048 con relleno OAEP y SHA-256 |
| Claves | Una clave secreta de 256 bits **compartida** por quien cifra y quien descifra | Par de claves: la **pública** cifra; solo la **privada** descifra |
| Origen de la clave | Aleatoria (`AESGCM.generate_key`) o derivada de una frase con Scrypt (n = 2¹⁴, r = 8, p = 1, sal de 16 B) | `rsa.generate_private_key(65537, 2048)` |
| Tamaño máximo | 64 KB (límite de archivo del VFS) | k − 2·hLen − 2 = 256 − 64 − 2 = **190 bytes** |
| Tamaño del resultado | texto + 16 B de etiqueta (+ 12 B de nonce en el sobre) | siempre 256 B (tamaño del módulo) |
| Detección de manipulación | Sí: la etiqueta GCM falla si cambia un bit, la clave o el contexto (AAD) | No autentica por sí mismo; una clave privada que no corresponde produce error de descifrado |
| Uso típico | Cifrar datos (rápido, cualquier tamaño) | Intercambiar una clave o cifrar mensajes muy cortos |

**Límite asimétrico.** OAEP añade dos resúmenes SHA-256 y dos bytes de control dentro del bloque RSA; por eso un archivo de más de 190 bytes se rechaza con `MESSAGE_TOO_LARGE`. En sistemas reales se usa **cifrado híbrido**: RSA protege una clave AES aleatoria y AES cifra el archivo. El archivo de prueba tiene 60 bytes (63 con saltos de línea CRLF en Windows), de modo que cabe en ambos esquemas.

**Decisiones de seguridad.** El nonce GCM de 12 bytes es aleatorio en cada cifrado (nunca se reutiliza con la misma clave). La ruta del archivo virtual se usa como dato asociado (AAD): mover el sobre a otra ruta hace fallar la verificación. El sobre no incluye un hash del texto plano, porque en archivos pequeños permitiría adivinar el contenido.

## 2. Secuencia reproducible

```powershell
python -m pip install -r tests_python/requirements.txt
python tests_python/crypto_demo.py demo
python -m pytest -q tests_python/test_crypto_demo.py
```

`demo` ejecuta, sobre `data/crypto_sample.txt`:

1. Deriva una clave AES-256 desde la frase compartida `yacheos-demo` y una sal aleatoria.
2. Cifra con AES-GCM usando como AAD `/home/alumno/secreto.txt`; comprueba que el texto plano no aparece en el cifrado.
3. Descifra y compara byte a byte con el original (`roundtrip_exact`).
4. Intenta descifrar con la clave derivada de otra frase y con un bit alterado: ambas operaciones se rechazan (`AUTH_FAILED`).
5. Cifra dos veces el mismo archivo: los resultados difieren porque el nonce cambia.
6. Genera dos pares RSA; cifra con la pública del primero y descifra con su privada; la privada del segundo falla.
7. Intenta cifrar 191 bytes con RSA-OAEP y obtiene `MESSAGE_TOO_LARGE`.

Salida obtenida (las claves, la sal y los cifrados cambian en cada ejecución; los indicadores booleanos no):

| Comprobación | Simétrico | Asimétrico |
|---|---|---|
| Bytes del archivo / del cifrado | 60 / 76 (+12 nonce) | 60 / 256 |
| El cifrado difiere del original | ✔ | ✔ |
| Se recuperan exactamente los bytes | ✔ | ✔ |
| Clave incorrecta rechazada | ✔ | ✔ (privada de otro par) |
| Manipulación detectada | ✔ (1 bit alterado) | — |
| Dos cifrados del mismo archivo difieren | ✔ | ✔ (OAEP es aleatorio) |
| Archivo demasiado grande rechazado | — | ✔ (191 B > 190 B) |

Las 20 pruebas de `test_crypto_demo.py` cubren además archivos vacíos y de 64 KB, cambio de AAD, sal corta, frase vacía, mezcla de esquemas, PEM inválido y los errores del contrato JSON.

## 3. Contrato JSON para la integración con Go

Go invoca `python tests_python/crypto_demo.py json` (igual que `/api/v1/memory/replace` invoca `page_replacement.py`), escribe la solicitud en stdin y lee el resultado en stdout. Un error se escribe en stderr como `{"error", "code"}` con código de salida 2 y sin salida parcial.

| `op` | Entrada | Salida |
|---|---|---|
| `generate_key` | — | `key_b64` |
| `derive_key` | `passphrase`, `salt_b64` opcional | `key_b64`, `salt_b64` |
| `generate_keypair` | — | `private_key_pem`, `public_key_pem` |
| `encrypt` (`scheme: symmetric`) | `data_b64`, `key_b64`, `aad` opcional | sobre `{scheme, nonce_b64, aad, ciphertext_b64}` |
| `encrypt` (`scheme: asymmetric`) | `data_b64`, `public_key_pem` | sobre `{scheme, ciphertext_b64}` |
| `decrypt` | `envelope` y `key_b64` o `private_key_pem` | `data_b64`, `sha256` |

Códigos de error: `INVALID_INPUT`, `INVALID_KEY`, `AUTH_FAILED`, `MESSAGE_TOO_LARGE`, `IO_ERROR`.

**Pendiente de integración (Integrante 1):** exponer un endpoint que lea el archivo del VFS con los permisos del usuario autenticado (S4.3/S4.6), llame a este contrato y guarde el sobre como archivo `.enc`. Las claves privadas no deben guardarse en el VFS en texto plano junto al archivo cifrado.

## 4. Clave compartida frente a par pública/privada

- **Simétrica:** ambos extremos conocen el mismo secreto. Es eficiente y adecuada para archivos, pero exige un canal seguro para acordar la clave; si se filtra, se pueden leer y también **falsificar** mensajes.
- **Asimétrica:** la clave pública se puede distribuir libremente; solo el poseedor de la privada descifra. Resuelve la distribución de claves, pero es mucho más lenta y está limitada en tamaño, por eso se combina con la simétrica (esquema híbrido, como en TLS o PGP).

Referencias: Silberschatz, Galvin y Gagne, *Operating System Concepts*, cap. 16 (Seguridad); Tanenbaum y Bos, *Modern Operating Systems*, cap. 9; documentación de `cryptography` (AEAD y RSA/OAEP).
