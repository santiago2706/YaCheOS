"""S5.0 (validación Rol 4): reglas de la traza de mensajes entre dos nodos.

Estas pruebas fijan el contrato con trazas de referencia y, además, validan la
traza real de los nodos Go (``cmd/node``) ejecutados como dos procesos:
``go run ./cmd/node demo -trace-only > traza.json`` y luego
``python tests_python/distributed_trace.py --trace traza.json``.
"""
import copy
import json
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from distributed_trace import load_case, validate

SCRIPT = Path(__file__).resolve().parent / "distributed_trace.py"
ROOT = Path(__file__).resolve().parents[1]


def valid_trace():
    return [
        {"seq": 1, "node": "A", "event": "SEND", "message_id": "m-001", "from": "A", "to": "B",
         "type": "REQUEST", "content": "ping desde A"},
        {"seq": 2, "node": "B", "event": "RECEIVE", "message_id": "m-001", "from": "A", "to": "B",
         "type": "REQUEST", "content": "ping desde A"},
        {"seq": 3, "node": "B", "event": "SEND", "message_id": "m-002", "from": "B", "to": "A",
         "type": "REPLY", "in_reply_to": "m-001", "content": "pong desde B"},
        {"seq": 4, "node": "A", "event": "RECEIVE", "message_id": "m-002", "from": "B", "to": "A",
         "type": "REPLY", "in_reply_to": "m-001", "content": "pong desde B"},
        {"seq": 5, "node": "A", "event": "SEND", "message_id": "m-003", "from": "A", "to": "B",
         "type": "REQUEST", "content": "B detenido"},
        {"seq": 6, "node": "A", "event": "TIMEOUT", "message_id": "m-003", "from": "A", "to": "B",
         "elapsed_ms": 2004},
    ]


@pytest.fixture(scope="module")
def case():
    return load_case()


def test_case_file_defines_two_distinct_nodes(case):
    assert [node["id"] for node in case["nodes"]] == ["A", "B"]
    assert case["nodes"][0]["port"] != case["nodes"][1]["port"]
    assert case["timeout_ms"] > 0 and case["failure_case"]["expected_status"] == "TIMEOUT"


def test_reference_trace_is_valid(case):
    assert validate(valid_trace(), case) == []


def mutate(index, **changes):
    trace = copy.deepcopy(valid_trace())
    for key, value in changes.items():
        if value is None:
            trace[index].pop(key, None)
        else:
            trace[index][key] = value
    return trace


@pytest.mark.parametrize("trace,fragment", [
    (mutate(1, content="ping alterado"), "cambió en tránsito"),
    (mutate(1, node="A"), "RECEIVE debe registrarlo el destino"),
    (valid_trace()[1:], "sin SEND previo"),
    (mutate(2, in_reply_to="m-999"), "REPLY sin REQUEST"),
    (mutate(3, seq=2), "estrictamente creciente"),
    (mutate(4, message_id="m-001"), "duplicado"),
    (valid_trace()[:5], "no informó TIMEOUT"),
    (mutate(5, elapsed_ms=60000), "fuera del plazo"),
    (mutate(0, to="C"), "origen/destino"),
    (mutate(0, event="BROADCAST"), "evento desconocido"),
    (valid_trace()[:2] + valid_trace()[4:], "Falta la entrega de m-002"),
], ids=["contenido_alterado", "receptor_equivocado", "sin_envio", "respuesta_huerfana", "seq_desordenada",
        "id_duplicado", "sin_timeout", "timeout_excesivo", "nodo_desconocido", "evento_desconocido",
        "sin_respuesta"])
def test_invalid_traces_are_reported(case, trace, fragment):
    problems = validate(trace, case)
    assert any(fragment in problem for problem in problems), problems


def test_delivery_while_node_is_stopped_is_rejected(case):
    trace = valid_trace()
    trace.insert(5, {"seq": 5.5, "node": "B", "event": "RECEIVE", "message_id": "m-003", "from": "A", "to": "B",
                     "type": "REQUEST", "content": "B detenido"})
    for seq, event in enumerate(trace, start=1):
        event["seq"] = seq
    assert any("no debió entregarse" in problem for problem in validate(trace, case))


def test_empty_or_malformed_trace(case):
    assert validate([], case) == ["La traza debe ser una lista no vacía de eventos"]
    assert any("objeto" in p for p in validate(["texto"], case))


def test_cli_exit_codes(tmp_path):
    good = tmp_path / "good.json"
    good.write_text(json.dumps(valid_trace()), encoding="utf-8")
    completed = subprocess.run([sys.executable, str(SCRIPT), "--trace", str(good)], capture_output=True, text=True)
    assert completed.returncode == 0 and json.loads(completed.stdout)["valid"] is True
    bad = tmp_path / "bad.json"
    bad.write_text(json.dumps(valid_trace()[:4]), encoding="utf-8")
    completed = subprocess.run([sys.executable, str(SCRIPT), "--trace", str(bad)], capture_output=True, text=True)
    assert completed.returncode == 1 and json.loads(completed.stdout)["valid"] is False
    broken = tmp_path / "broken.json"
    broken.write_text("{", encoding="utf-8")
    completed = subprocess.run([sys.executable, str(SCRIPT), "--trace", str(broken)], capture_output=True, text=True)
    assert completed.returncode == 2 and not completed.stdout


@pytest.mark.skipif(shutil.which("go") is None, reason="Go no está instalado")
def test_real_go_nodes_produce_a_valid_trace(case):
    """Los dos nodos reales (procesos separados) cumplen el contrato del oráculo."""
    completed = subprocess.run(["go", "run", "./cmd/node", "demo", "-trace-only"], cwd=ROOT,
                               capture_output=True, text=True, encoding="utf-8", timeout=180)
    assert completed.returncode == 0, completed.stderr
    trace = json.loads(completed.stdout)
    assert validate(trace, case) == []
    assert [e["event"] for e in trace] == ["SEND", "RECEIVE", "SEND", "RECEIVE", "SEND", "TIMEOUT"]
    assert {e["node"] for e in trace} == {"A", "B"}
