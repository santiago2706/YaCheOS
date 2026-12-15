"""Auditoría diferencial: reemplazo de páginas en C (S3.1) frente al oráculo Python."""
import json
import random
import subprocess

import pytest

from c_build import compile_c
from page_replacement import simulate

ALGORITHMS = ("FIFO", "LRU", "OPTIMAL")
BELADY = [1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5]


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    return compile_c(tmp_path_factory.mktemp("page_replacement"), "page_replacement", ["page_replacement.c"])


def run_c(binary, references, frames, *extra):
    completed = subprocess.run([str(binary), "--refs", ",".join(map(str, references)),
                                "--frames", str(frames), *extra],
                               capture_output=True, text=True, timeout=30)
    return completed


@pytest.mark.parametrize("frames,expected", [(3, {"FIFO": 9, "LRU": 10, "OPTIMAL": 7}),
                                             (4, {"FIFO": 10, "LRU": 8, "OPTIMAL": 6})])
def test_belady_case_matches_oracle(binary, frames, expected):
    completed = run_c(binary, BELADY, frames)
    assert completed.returncode == 0, completed.stderr
    actual = json.loads(completed.stdout)
    assert {algo: actual[algo]["faults"] for algo in ALGORITHMS} == expected
    for algo in ALGORITHMS:
        assert actual[algo] == simulate(BELADY, frames, algo)


def test_random_patterns_produce_identical_traces(binary):
    rng = random.Random(4)
    for case in range(150):
        pages = rng.randint(1, 9)
        references = [rng.randint(0, pages) for _ in range(rng.randint(1, 60))]
        frames = rng.randint(1, 6)
        completed = run_c(binary, references, frames)
        assert completed.returncode == 0, completed.stderr
        actual = json.loads(completed.stdout)
        for algo in ALGORITHMS:
            expected = simulate(references, frames, algo)
            assert actual[algo] == expected, f"caso {case}: {algo} refs={references} marcos={frames}"
            assert actual["OPTIMAL"]["faults"] <= actual[algo]["faults"]


def test_single_algorithm_and_json_input(binary, tmp_path):
    source = tmp_path / "refs.json"
    source.write_text(json.dumps({"references": BELADY, "frames": 3}), encoding="utf-8")
    completed = subprocess.run([str(binary), "--file", str(source), "--algo", "LRU"],
                               capture_output=True, text=True, timeout=30)
    assert completed.returncode == 0, completed.stderr
    assert json.loads(completed.stdout) == {"LRU": simulate(BELADY, 3, "LRU")}


@pytest.mark.parametrize("references,frames", [([1, 2], 0), ([1, -2], 3), ([], 3), ([1], 257)],
                         ids=["sin_marcos", "pagina_negativa", "vacia", "marcos_excesivos"])
def test_invalid_requests_fail_without_partial_result(binary, references, frames):
    completed = run_c(binary, references, frames) if references else subprocess.run(
        [str(binary), "--refs", "", "--frames", str(frames)], capture_output=True, text=True, timeout=30)
    assert completed.returncode != 0
    assert not completed.stdout
