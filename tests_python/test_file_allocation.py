"""Validación del oráculo de asignación contigua, enlazada e indexada (S3.5)."""
import json
import random
import subprocess
import sys
from pathlib import Path

import pytest

from file_allocation import METHODS, AllocationError, VirtualDisk, compare, run_scenario

SCRIPT = Path(__file__).resolve().parent / "file_allocation.py"


@pytest.mark.parametrize("method", METHODS)
def test_create_read_delete_same_file_recovers_every_block(method):
    disk = VirtualDisk(method, blocks=32, block_size=64)
    data = bytes(range(256)) * 3  # 768 B: varios bloques en los tres métodos
    assigned = disk.create("nota.txt", data)
    assert disk.read("nota.txt") == data
    assert disk.usage()["used_blocks"] == len(assigned) == disk.blocks_needed(len(data))
    released = disk.delete("nota.txt")
    assert sorted(released) == sorted(assigned)
    assert disk.usage()["used_blocks"] == 0
    assert disk.disk == bytearray(32 * 64), "los bloques liberados deben quedar limpios"
    with pytest.raises(AllocationError) as error:
        disk.read("nota.txt")
    assert error.value.code == "NOT_FOUND"


@pytest.mark.parametrize("method", METHODS)
def test_empty_file_and_duplicate_names(method):
    disk = VirtualDisk(method)
    disk.create("vacio", b"")
    assert disk.read("vacio") == b""
    with pytest.raises(AllocationError) as error:
        disk.create("vacio", b"x")
    assert error.value.code == "EXISTS"


def test_metadata_layout_matches_each_method():
    data = b"x" * 200
    contiguous, linked, indexed = (VirtualDisk(m, blocks=16, block_size=64) for m in METHODS)
    assert contiguous.create("f", data) == [0, 1, 2, 3]
    assert contiguous.directory["f"] == {"start": 0, "length": 4, "size": 200}
    # Enlazada: 62 B útiles por bloque (2 B de puntero) -> 4 bloques en cadena.
    assert linked.create("f", data) == [0, 1, 2, 3]
    assert linked.file_blocks("f") == [0, 1, 2, 3]
    assert linked.directory["f"] == {"start": 0, "end": 3, "size": 200}
    # Indexada: bloque 0 es el índice; 4 bloques de datos.
    assert indexed.create("f", data) == [0, 1, 2, 3, 4]
    assert indexed.file_blocks("f") == [1, 2, 3, 4]
    assert indexed.directory["f"] == {"index_block": 0, "size": 200}


def test_documented_scenario_shows_external_fragmentation_only_in_contiguous():
    result = compare()
    final_create = {m: result[m]["steps"][-1] for m in METHODS}
    assert final_create["CONTIGUOUS"] == {"operation": "create", "file": "F", "ok": False,
                                          "error": "NO_CONTIGUOUS_SPACE"}
    assert final_create["LINKED"]["ok"] and final_create["INDEXED"]["ok"]
    usage = result["CONTIGUOUS"]["usage"]
    assert usage["free_blocks"] == 11 and usage["largest_free_run"] == 5
    assert usage["external_fragmentation"] == pytest.approx(1 - 5 / 11, abs=1e-4)
    # Los bloques de F quedan dispersos en enlazada/indexada: ocupan los huecos de B y D.
    assert final_create["LINKED"]["blocks"] == [2, 3, 4, 7, 8, 9]
    assert final_create["INDEXED"]["blocks"] == [3, 4, 5, 6, 10, 11, 12]


def test_access_costs_reflect_theory():
    result = compare()
    assert result["CONTIGUOUS"]["access"]["A"] == {"sequential_reads": 2, "direct_reads_last_byte": 1}
    assert result["LINKED"]["access"]["F"] == {"sequential_reads": 6, "direct_reads_last_byte": 6}
    assert result["INDEXED"]["access"]["F"] == {"sequential_reads": 7, "direct_reads_last_byte": 2}


def test_indexed_rejects_files_larger_than_its_index_block():
    disk = VirtualDisk("INDEXED", blocks=64, block_size=8, ptr_size=2)  # índice de 4 punteros
    disk.create("max", b"a" * 32)
    with pytest.raises(AllocationError) as error:
        disk.create("big", b"a" * 33)
    assert error.value.code == "FILE_TOO_BIG"


@pytest.mark.parametrize("method", METHODS)
def test_random_workload_never_leaks_or_corrupts(method):
    rng = random.Random(2026)
    disk = VirtualDisk(method, blocks=48, block_size=32)
    live = {}
    for step in range(400):
        if live and rng.random() < 0.45:
            name = rng.choice(sorted(live))
            disk.delete(name)
            del live[name]
        else:
            name = f"f{step}"
            data = bytes(rng.randrange(256) for _ in range(rng.randrange(0, 160)))
            try:
                disk.create(name, data)
                live[name] = data
            except AllocationError as error:
                assert error.code in ("NO_SPACE", "NO_CONTIGUOUS_SPACE")
        for current, data in live.items():
            assert disk.read(current) == data
        expected_used = sum(disk.blocks_needed(len(data)) for data in live.values())
        assert disk.usage()["used_blocks"] == expected_used


def test_corrupt_linked_chain_is_detected():
    disk = VirtualDisk("LINKED", blocks=8, block_size=16)
    disk.create("f", b"z" * 40)
    disk.disk[0 * 16 + 14:0 * 16 + 16] = (0).to_bytes(2, "little")  # el bloque 0 apunta a sí mismo
    with pytest.raises(AllocationError) as error:
        disk.read("f")
    assert error.value.code == "CORRUPT"


def test_invalid_configuration_is_rejected():
    with pytest.raises(ValueError):
        VirtualDisk("FAT")
    with pytest.raises(ValueError):
        VirtualDisk("LINKED", blocks=1)
    with pytest.raises(ValueError):
        VirtualDisk("LINKED", block_size=3)
    with pytest.raises(ValueError):
        VirtualDisk("INDEXED", ptr_size="2")


def test_cli_emits_reproducible_json():
    first = subprocess.run([sys.executable, str(SCRIPT)], capture_output=True, text=True, check=True)
    second = subprocess.run([sys.executable, str(SCRIPT)], capture_output=True, text=True, check=True)
    assert first.stdout == second.stdout
    assert json.loads(first.stdout) == compare()
    assert run_scenario("LINKED") == compare()["LINKED"]


def test_cli_reports_invalid_parameters():
    completed = subprocess.run([sys.executable, str(SCRIPT), "--blocks", "1"], capture_output=True, text=True)
    assert completed.returncode == 2
    assert not completed.stdout
    assert "error" in json.loads(completed.stderr)
