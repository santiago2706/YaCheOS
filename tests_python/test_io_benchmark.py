"""S4.4: oráculo RR con E/S frente al motor C y reproducibilidad del benchmark."""
import json
import subprocess
from pathlib import Path

import pytest

from c_build import SCHEDULER_SOURCES, compile_c
from io_benchmark import (DEFAULT_QUANTA, PROFILES, audit, charts, generate_workload, markdown_table,
                          render_line_chart, rr_with_io, run_c, sweep)

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs/benchmarks"


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    return compile_c(tmp_path_factory.mktemp("io_scheduler"), "scheduler", SCHEDULER_SOURCES)


def cpu(duration):
    return {"type": "CPU", "duration": duration}


def io(duration):
    return {"type": "IO", "duration": duration}


HAND_CASES = {
    # El proceso que pide E/S cede la CPU y el otro la aprovecha (sin ociosidad).
    "cede_cpu": [{"pid": 1, "arrival_time": 0, "bursts": [cpu(2), io(4), cpu(2)]},
                 {"pid": 2, "arrival_time": 0, "bursts": [cpu(4)]}],
    # Todos bloqueados: la CPU queda ociosa hasta la interrupción.
    "cpu_ociosa": [{"pid": 1, "arrival_time": 0, "bursts": [cpu(1), io(5), cpu(1)]},
                   {"pid": 2, "arrival_time": 0, "bursts": [cpu(1), io(7), cpu(1)]}],
    # Proceso que llega directamente a E/S y dos interrupciones simultáneas.
    "inicia_en_es": [{"pid": 3, "arrival_time": 0, "bursts": [io(3), cpu(2)]},
                     {"pid": 1, "arrival_time": 0, "bursts": [cpu(3), io(1), cpu(1)]},
                     {"pid": 2, "arrival_time": 1, "bursts": [cpu(1), io(2), cpu(2)]}],
    # Llegada tardía tras un periodo sin procesos.
    "llegada_tardia": [{"pid": 1, "arrival_time": 0, "bursts": [cpu(2)]},
                       {"pid": 2, "arrival_time": 10, "bursts": [cpu(3), io(2), cpu(3)]}],
    # Ráfagas de E/S consecutivas y CPU consecutivas.
    "rafagas_consecutivas": [{"pid": 1, "arrival_time": 0, "bursts": [cpu(2), io(1), io(2), cpu(1)]},
                             {"pid": 2, "arrival_time": 0, "bursts": [cpu(3), cpu(2)]}],
}


@pytest.mark.parametrize("quantum", [1, 2, 3, 4, 100])
@pytest.mark.parametrize("name", sorted(HAND_CASES))
def test_c_matches_io_oracle(binary, name, quantum):
    processes = HAND_CASES[name]
    assert audit(run_c(binary, processes, quantum), rr_with_io(processes, quantum)) == []


def test_oracle_reproduces_s41_no_idle_case():
    result = rr_with_io(HAND_CASES["cede_cpu"], 4)
    assert result["timeline"] == [{"pid": 1, "start": 0, "end": 2}, {"pid": 2, "start": 2, "end": 6},
                                  {"pid": 1, "start": 6, "end": 8}]
    assert result["cpu_utilization"] == 100
    assert [e["event"] for e in result["io_events"]] == ["IO_BLOCK", "IO_INTERRUPT"]
    assert result["io_events"][0]["time"] == 2 and result["io_events"][1]["time"] == 6


def test_oracle_accounts_waiting_as_ready_time_only():
    result = rr_with_io(HAND_CASES["cpu_ociosa"], 4)
    assert result["timeline"] == [{"pid": 1, "start": 0, "end": 1}, {"pid": 2, "start": 1, "end": 2},
                                  {"pid": 1, "start": 6, "end": 7}, {"pid": 2, "start": 9, "end": 10}]
    rows = {p["pid"]: p for p in result["processes"]}
    assert rows[1]["waiting_time"] == 0 and rows[2]["waiting_time"] == 1
    assert result["cpu_utilization"] == pytest.approx(40.0)


@pytest.mark.parametrize("profile", sorted(PROFILES))
def test_generated_workloads_match_c_for_every_quantum(binary, profile):
    processes = generate_workload(profile)
    assert generate_workload(profile) == processes, "la carga debe ser determinista"
    for process in processes:
        assert process["bursts"][0]["type"] == "CPU" and process["bursts"][-1]["type"] == "CPU"
    for quantum in DEFAULT_QUANTA:
        assert audit(run_c(binary, processes, quantum), rr_with_io(processes, quantum)) == []


def test_sweep_invariants(binary):
    report = sweep(binary, quanta=(1, 4, 16))
    for row in report["results"]:
        processes = report["workloads"][row["profile"]]
        total_cpu = sum(b["duration"] for p in processes for b in p["bursts"] if b["type"] == "CPU")
        assert row["cpu_utilization"] == pytest.approx(total_cpu * 100 / row["total_time"], abs=1e-3)
        assert row["throughput"] == pytest.approx(len(processes) / row["total_time"], abs=1e-6)
        assert row["throughput_with_overhead"] < row["throughput"]
        assert row["io_interrupts"] == sum(b["type"] == "IO" for p in processes for b in p["bursts"])
    # Quantum 1 maximiza los despachos y minimiza la respuesta en cada perfil.
    for profile in PROFILES:
        rows = {r["quantum"]: r for r in report["results"] if r["profile"] == profile}
        assert rows[1]["dispatches"] >= rows[4]["dispatches"] >= rows[16]["dispatches"]
        assert rows[1]["average_response_time"] <= rows[16]["average_response_time"]


def test_committed_benchmark_is_up_to_date(binary):
    """Si cambian el motor, los perfiles o el gráfico, se debe regenerar docs/benchmarks."""
    report = sweep(binary)
    committed = json.loads((DOCS / "io_benchmark.json").read_text(encoding="utf-8"))
    assert committed == report, "Ejecuta: python tests_python/io_benchmark.py"
    assert (DOCS / "io_benchmark_tabla.md").read_text(encoding="utf-8") == markdown_table(report)
    for filename, svg in charts(report).items():
        assert (DOCS / filename).read_text(encoding="utf-8") == svg, filename


def test_invalid_inputs_are_rejected():
    with pytest.raises(ValueError):
        rr_with_io(HAND_CASES["cede_cpu"], 0)
    with pytest.raises(ValueError):
        rr_with_io([{"pid": 1, "arrival_time": 0, "bursts": [io(2)]}], 2)
    with pytest.raises(ValueError):
        rr_with_io([{"pid": 1, "arrival_time": 0, "bursts": [cpu(1)]},
                    {"pid": 1, "arrival_time": 0, "bursts": [cpu(1)]}], 2)
    with pytest.raises(ValueError):
        generate_workload("desconocido")
    with pytest.raises(ValueError):
        render_line_chart("vacío", "y", [])


def test_chart_escapes_labels():
    svg = render_line_chart("A <b>", "y & z", [("<script>", "#000", False, [(1, 1.0), (2, 2.0)])])
    assert "<script>" not in svg and "&lt;script&gt;" in svg and "A &lt;b&gt;" in svg


@pytest.mark.parametrize("bursts", [[cpu(3), {"type": "IO", "duration": 0}],
                                    [cpu(3), {"type": "DISK", "duration": 2}, cpu(1)],
                                    [io(3)], []],
                         ids=["duracion_cero", "tipo_desconocido", "sin_cpu", "vacia"])
def test_c_rejects_malformed_bursts_without_result(binary, tmp_path, bursts):
    source = tmp_path / "malformed.json"
    output = tmp_path / "cpu_timeline.json"
    source.write_text(json.dumps([{"pid": 1, "arrival_time": 0, "burst_time": 5, "bursts": bursts}]),
                      encoding="utf-8")
    completed = subprocess.run([str(binary), "--algo", "RR", "--file", str(source), "--out", str(output)],
                               capture_output=True, text=True, timeout=30)
    assert completed.returncode != 0
    assert not completed.stdout and not output.exists()
