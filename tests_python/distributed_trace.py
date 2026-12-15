"""Validador de trazas de paso de mensajes entre nodos (S5.0, M6).

Comprueba una traza JSON producida por los nodos Go contra el caso base
``data/distributed_case.json``. Cada evento de la traza tiene la forma:

  {"seq": 1, "node": "A", "event": "SEND"|"RECEIVE"|"TIMEOUT"|"ERROR",
   "message_id": "m-001", "from": "A", "to": "B", "type": "REQUEST"|"REPLY",
   "in_reply_to": "m-001"?, "content": "...", "elapsed_ms": 3?}

Reglas: identificadores únicos por mensaje; todo RECEIVE corresponde a un SEND
previo con el mismo origen, destino, tipo y contenido; una REPLY responde a una
REQUEST recibida; el caso de fallo registra TIMEOUT (o ERROR) en el emisor sin
RECEIVE y dentro del plazo + margen; la secuencia es estrictamente creciente.

Uso: python tests_python/distributed_trace.py --trace traza.json [--case data/distributed_case.json]
"""
import argparse
import json
import sys
from pathlib import Path

CASE = Path(__file__).resolve().parents[1] / "data/distributed_case.json"
EVENTS = {"SEND", "RECEIVE", "TIMEOUT", "ERROR"}
TYPES = {"REQUEST", "REPLY"}
TIMEOUT_MARGIN_MS = 1000


def load_case(path=CASE):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def validate(trace, case):
    """Devuelve la lista de problemas encontrados (vacía si la traza es válida)."""
    problems = []
    if not isinstance(trace, list) or not trace:
        return ["La traza debe ser una lista no vacía de eventos"]
    node_ids = {node["id"] for node in case["nodes"]}
    if len({(n["host"], n["port"]) for n in case["nodes"]}) != len(case["nodes"]):
        problems.append("Los nodos deben usar direcciones distintas")
    sent, received, previous_seq = {}, {}, None
    for position, event in enumerate(trace):
        where = f"evento {position}"
        if not isinstance(event, dict):
            problems.append(f"{where}: debe ser un objeto")
            continue
        seq = event.get("seq")
        if type(seq) is not int or (previous_seq is not None and seq <= previous_seq):
            problems.append(f"{where}: seq debe ser entero y estrictamente creciente")
        previous_seq = seq if type(seq) is int else previous_seq
        kind = event.get("event")
        if kind not in EVENTS:
            problems.append(f"{where}: evento desconocido {kind!r}")
            continue
        if event.get("from") not in node_ids or event.get("to") not in node_ids or event["from"] == event["to"]:
            problems.append(f"{where}: origen/destino inválidos")
            continue
        message_id = event.get("message_id")
        if not isinstance(message_id, str) or not message_id:
            problems.append(f"{where}: falta message_id")
            continue
        if kind == "SEND":
            if event.get("node") != event["from"]:
                problems.append(f"{where}: SEND debe registrarlo el emisor")
            if event.get("type") not in TYPES:
                problems.append(f"{where}: tipo de mensaje inválido")
            if message_id in sent:
                problems.append(f"{where}: message_id duplicado {message_id}")
            if event.get("type") == "REPLY":
                original = received.get(event.get("in_reply_to"))
                if original is None or original["to"] != event["from"] or original["from"] != event["to"]:
                    problems.append(f"{where}: REPLY sin REQUEST recibida que la origine")
            sent[message_id] = event
        elif kind == "RECEIVE":
            if event.get("node") != event["to"]:
                problems.append(f"{where}: RECEIVE debe registrarlo el destino")
            origin = sent.get(message_id)
            if origin is None:
                problems.append(f"{where}: RECEIVE de {message_id} sin SEND previo")
            elif any(origin.get(k) != event.get(k) for k in ("from", "to", "type", "content", "in_reply_to")):
                problems.append(f"{where}: el mensaje {message_id} cambió en tránsito")
            if message_id in received:
                problems.append(f"{where}: {message_id} recibido dos veces")
            received[message_id] = event
        else:
            if event.get("node") != event["from"] or message_id not in sent:
                problems.append(f"{where}: {kind} debe registrarlo el emisor de un mensaje enviado")
            elapsed = event.get("elapsed_ms")
            if kind == "TIMEOUT" and (type(elapsed) is not int
                                      or elapsed > case["timeout_ms"] + TIMEOUT_MARGIN_MS):
                problems.append(f"{where}: TIMEOUT sin elapsed_ms o fuera del plazo configurado")

    for expected in case["exchanges"]:
        message_id = expected["message_id"]
        got = received.get(message_id)
        if got is None:
            problems.append(f"Falta la entrega de {message_id} ({expected['from']}→{expected['to']})")
            continue
        for key in ("from", "to", "type", "content", "in_reply_to"):
            if got.get(key) != expected.get(key):
                problems.append(f"{message_id}: {key} esperado={expected.get(key)!r} obtenido={got.get(key)!r}")

    failure = case.get("failure_case")
    if failure:
        message_id = failure["message_id"]
        reported = [e for e in trace if isinstance(e, dict) and e.get("message_id") == message_id
                    and e.get("event") in ("TIMEOUT", "ERROR")]
        if message_id not in sent:
            problems.append(f"Caso de fallo: {message_id} no se envió")
        if not reported:
            problems.append(f"Caso de fallo: el emisor no informó TIMEOUT/ERROR para {message_id}")
        if message_id in received:
            problems.append(f"Caso de fallo: {message_id} no debió entregarse con {failure['stopped_node']} detenido")
    return problems


def main(argv=None):
    parser = argparse.ArgumentParser(description="Valida una traza de mensajes entre nodos")
    parser.add_argument("--trace", type=Path, required=True)
    parser.add_argument("--case", type=Path, default=CASE)
    args = parser.parse_args(argv)
    try:
        problems = validate(json.loads(args.trace.read_text(encoding="utf-8")), load_case(args.case))
    except (OSError, json.JSONDecodeError, KeyError, TypeError) as error:
        print(json.dumps({"valid": False, "error": str(error)}, ensure_ascii=False), file=sys.stderr)
        return 2
    print(json.dumps({"valid": not problems, "problems": problems}, ensure_ascii=False, indent=2))
    return 0 if not problems else 1


if __name__ == "__main__":
    raise SystemExit(main())
