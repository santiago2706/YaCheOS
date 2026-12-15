"""Caja negra del VFS C (S3.2): archivos de 64 KB, bloques sin fugas y límites."""
import base64
import json
import subprocess

import pytest

from c_build import compile_c

BLOCK = 1024
TOTAL_BLOCKS = 256


@pytest.fixture(scope="module")
def vfs(tmp_path_factory):
    binary = compile_c(tmp_path_factory.mktemp("vfs"), "vfs_cli", ["vfs_cli.c", "vfs.c"])

    def run(image, *args, expect_ok=True):
        completed = subprocess.run([str(binary), "--image", str(image), *map(str, args)],
                                   capture_output=True, text=True, timeout=30)
        stream = completed.stdout if completed.stdout.strip() else completed.stderr
        payload = json.loads(stream)
        assert (completed.returncode == 0) is payload["ok"], "código de salida y JSON difieren"
        if expect_ok is not None:
            assert payload["ok"] is expect_ok, payload
        return payload

    return run


@pytest.fixture
def image(vfs, tmp_path):
    path = tmp_path / "disk.img"
    vfs(path, "init")
    return path


def cat_bytes(vfs, image, path):
    payload = vfs(image, "cat", path)
    content = payload["content"]
    data = base64.b64decode(content) if payload["encoding"] == "base64" else content.encode("utf-8")
    assert payload["size"] == len(data)
    return data


def blocks_for(size):
    """Bloques de datos más el bloque indirecto cuando se superan 12 directos."""
    data = -(-size // BLOCK)
    return data + (1 if data > 12 else 0)


def used_blocks(vfs, image):
    payload = vfs(image, "stat")
    bitmap_bits = bin(int(payload["bitmap_hex"], 16)).count("1") if payload["bitmap_hex"] else 0
    assert bitmap_bits == payload["usage"]["used_blocks"], "bitmap y contador de bloques difieren"
    return payload["usage"]["used_blocks"]


def test_64kb_roundtrip_and_block_release(vfs, image, tmp_path):
    data = bytes((i * 7) % 251 for i in range(64 * BLOCK))
    local = tmp_path / "big.bin"
    local.write_bytes(data)
    vfs(image, "mkdir", "/docs")
    # El directorio reserva su bloque de entradas con el primer archivo; se crea
    # antes de medir para contar solo los bloques del archivo de 64 KB.
    vfs(image, "write", "/docs/.keep", "--content", "")
    before = used_blocks(vfs, image)
    vfs(image, "write", "/docs/big.bin", "--file", local)
    # 64 bloques de datos + 1 bloque indirecto (12 directos + 52 por indirecto).
    assert used_blocks(vfs, image) == before + blocks_for(len(data)) == before + 65
    stat = vfs(image, "stat")
    assert stat["usage"]["free_blocks"] == TOTAL_BLOCKS - stat["usage"]["used_blocks"]
    assert cat_bytes(vfs, image, "/docs/big.bin") == data, "el contenido leído debe ser idéntico"
    vfs(image, "rm", "/docs/big.bin")
    assert used_blocks(vfs, image) == before, "rm debe devolver todos los bloques"


def test_text_roundtrip_through_cat(vfs, image):
    vfs(image, "mkdir", "/a")
    vfs(image, "mkdir", "/a/b")
    vfs(image, "write", "/a/b/nota.txt", "--content", "hola YacheOS")
    assert cat_bytes(vfs, image, "/a/b/nota.txt") == "hola YacheOS".encode()
    listing = vfs(image, "ls", "/a/b")
    assert "nota.txt" in json.dumps(listing)


def test_rewrite_does_not_leak_blocks(vfs, image, tmp_path):
    vfs(image, "mkdir", "/tmp")
    vfs(image, "write", "/tmp/.keep", "--content", "")  # bloque de entradas del directorio
    base = used_blocks(vfs, image)
    for size in (10 * BLOCK, 3 * BLOCK, 40 * BLOCK, 1):
        local = tmp_path / f"f{size}.bin"
        local.write_bytes(b"x" * size)
        vfs(image, "rm", "/tmp/f", expect_ok=None)  # no existe en la primera vuelta
        vfs(image, "write", "/tmp/f", "--file", local)
        assert vfs(image, "stat")["usage"]["used_blocks"] == base + blocks_for(size)
    vfs(image, "rm", "/tmp/f")
    assert used_blocks(vfs, image) == base


def test_file_larger_than_64kb_is_rejected_without_side_effects(vfs, image, tmp_path):
    local = tmp_path / "huge.bin"
    local.write_bytes(b"x" * (64 * BLOCK + 1))
    before = vfs(image, "stat")["usage"]
    payload = vfs(image, "write", "/huge.bin", "--file", local, expect_ok=False)
    assert payload["error"]
    assert vfs(image, "stat")["usage"] == before


def test_disk_full_is_reported_and_recoverable(vfs, image, tmp_path):
    local = tmp_path / "chunk.bin"
    local.write_bytes(b"y" * (64 * BLOCK))
    written = []
    for index in range(10):
        payload = vfs(image, "write", f"/f{index}", "--file", local, expect_ok=None)
        if not payload["ok"]:
            assert payload["error"] == "NO_SPACE", payload
            break
        written.append(index)
    assert 1 <= len(written) < 10, "el disco de 256 KB debe llenarse antes de 10 archivos de 64 KB"
    for index in written:
        vfs(image, "rm", f"/f{index}")
    assert used_blocks(vfs, image) == 0


@pytest.mark.parametrize("args", [("cat", "/no/existe"), ("mkdir", "relativa"),
                                  ("rm", "/"), ("mkdir", "/../x")],
                         ids=["no_existe", "ruta_relativa", "borrar_raiz", "punto_punto"])
def test_invalid_operations_fail_cleanly(vfs, image, args):
    before = vfs(image, "stat")
    payload = vfs(image, *args, expect_ok=False)
    assert payload["error"] and payload["message"]
    assert vfs(image, "stat") == before
