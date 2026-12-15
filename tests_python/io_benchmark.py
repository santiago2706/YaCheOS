"""Benchmark de Round Robin con ráfagas de E/S frecuentes (S4.4, M1/M4).

Evalúa cómo varían throughput, tiempo de respuesta, retorno y despachos según
el quantum cuando los procesos alternan ráfagas de CPU y de E/S. Cada corrida
usa el motor C real (``scheduler --algo RR``) y se contrasta tick a tick con
un oráculo Python independiente antes de aceptar sus métricas.

Modelo (el mismo que el motor C de S4.1): ticks enteros, E/S en paralelo sin
contención de dispositivo, interrupciones de fin de E/S y llegadas se encolan
antes de reinsertar al proceso desalojado por quantum, empates por PID.
El motor C no modela el costo del cambio de contexto; el throughput con
sobrecarga es una estimación analítica: n / (tiempo_total + c * despachos).

Uso:
  python tests_python/io_benchmark.py --output-dir docs/benchmarks
  python tests_python/io_benchmark.py --binary bin/scheduler.exe --switch-cost 0.5
"""
import argparse
import json
import random
import subprocess
import sys
import tempfile
from collections import deque
from html import escape
from pathlib import Path

from c_build import SCHEDULER_SOURCES, CBuildError, build_c

PROFILES = {
    # nombre: (ráfagas de CPU por proceso, duración CPU, duración E/S)
    "io_intensivo": ((4, 6), (1, 4), (10, 25)),
    "mixto": ((3, 4), (2, 8), (4, 10)),
    "cpu_intensivo": ((1, 2), (8, 16), (1, 3)),
}
PROFILE_COLORS = {"io_intensivo": "#2563eb", "mixto": "#059669", "cpu_intensivo": "#db2777"}
DEFAULT_QUANTA = (1, 2, 3, 4, 5, 6, 8, 10, 12, 16)
DEFAULT_SEED = 2026
DEFAULT_PROCESSES = 10
DEFAULT_SWITCH_COST = 0.5


# --------------------------------------------------------------------- cargas
def generate_workload(profile, seed=DEFAULT_SEED, count=DEFAULT_PROCESSES):
    """Procesos deterministas CPU, E/S, CPU, ... que terminan siempre en CPU."""
    if profile not in PROFILES:
        raise ValueError(f"Perfil desconocido: {profile}")
    if type(count) is not int or not 1 <= count <= 128:
        raise ValueError("La cantidad de procesos debe estar entre 1 y 128")
    (min_cpu_bursts, max_cpu_bursts), cpu_range, io_range = PROFILES[profile]
    rng = random.Random(f"{profile}:{seed}")
    processes = []
    for pid in range(1, count + 1):
        bursts = []
        for index in range(rng.randint(min_cpu_bursts, max_cpu_bursts)):
            if index:
                bursts.append({"type": "IO", "duration": rng.randint(*io_range)})
            bursts.append({"type": "CPU", "duration": rng.randint(*cpu_range)})
        processes.append({"pid": pid, "name": f"P{pid}", "arrival_time": rng.randint(0, 2 * count),
                          "priority": 1, "bursts": bursts})
    return processes


# -------------------------------------------------------------------- oráculo
def rr_with_io(processes, quantum):
    """Oráculo de RR con E/S; devuelve traza, eventos y métricas como el motor C."""
    if type(quantum) is not int or quantum < 1:
        raise ValueError("El quantum debe ser un entero positivo")
    rows = []
    for raw in processes:
        bursts = [(b["type"].upper(), b["duration"]) for b in raw["bursts"]]
        if (not bursts or any(kind not in ("CPU", "IO") or type(d) is not int or d < 1 for kind, d in bursts)
                or not any(kind == "CPU" for kind, _ in bursts)):
            raise ValueError(f"Ráfagas inválidas para PID {raw.get('pid')}")
        rows.append({"pid": raw["pid"], "name": raw.get("name", f"P{raw['pid']}"),
                     "arrival": raw["arrival_time"], "bursts": bursts, "index": 0,
                     "remaining": bursts[0][1], "state": "NEW", "start": None, "completion": None,
                     "cpu": sum(d for k, d in bursts if k == "CPU"),
                     "io": sum(d for k, d in bursts if k == "IO")})
    if len({r["pid"] for r in rows}) != len(rows):
        raise ValueError("PID duplicado")

    timeline, events = [], []
    ready = deque()
    clock = completed = busy = 0

    def event(row, kind, duration):
        events.append({"time": clock, "pid": row["pid"], "name": row["name"], "event": kind, "duration": duration})

    def advance(row, from_io):
        """Pasa a la siguiente ráfaga; True si queda READY para CPU."""
        nonlocal completed
        if from_io:
            event(row, "IO_INTERRUPT", row["bursts"][row["index"]][1])
        row["index"] += 1
        if row["index"] >= len(row["bursts"]):
            row.update(state="DONE", completion=clock)
            completed += 1
            return False
        kind, duration = row["bursts"][row["index"]]
        row["remaining"] = duration
        if kind == "IO":
            row["state"] = "BLOCKED"
            event(row, "IO_BLOCK", duration)
            return False
        row["state"] = "READY"
        return True

    def io_completions():
        while True:
            finished = [r for r in rows if r["state"] == "BLOCKED" and r["remaining"] == 0]
            if not finished:
                return
            row = min(finished, key=lambda r: r["pid"])
            if advance(row, True):
                ready.append(row)

    def arrivals():
        for row in sorted((r for r in rows if r["state"] == "NEW" and r["arrival"] <= clock),
                          key=lambda r: (r["arrival"], r["pid"])):
            if row["bursts"][0][0] == "IO":
                row["state"] = "BLOCKED"
                event(row, "IO_BLOCK", row["remaining"])
            else:
                row["state"] = "READY"
                ready.append(row)

    arrivals()
    current, used = None, 0
    while completed < len(rows):
        if current is None:
            if not ready:
                wakeups = [r["arrival"] for r in rows if r["state"] == "NEW"]
                wakeups += [clock + r["remaining"] for r in rows if r["state"] == "BLOCKED"]
                delta = max(1, min(wakeups) - clock)
                for row in rows:
                    if row["state"] == "BLOCKED":
                        row["remaining"] = max(0, row["remaining"] - delta)
                clock += delta
                io_completions()
                arrivals()
                continue
            current, used = ready.popleft(), 0
            current["state"] = "RUNNING"
            if current["start"] is None:
                current["start"] = clock
        if timeline and timeline[-1]["pid"] == current["pid"] and timeline[-1]["end"] == clock:
            timeline[-1]["end"] += 1
        else:
            timeline.append({"pid": current["pid"], "start": clock, "end": clock + 1})
        busy += 1
        current["remaining"] -= 1
        used += 1
        for row in rows:
            if row["state"] == "BLOCKED":
                row["remaining"] -= 1
        clock += 1
        io_completions()
        arrivals()
        if current["remaining"] == 0:
            if not advance(current, False):
                current = None
            elif used >= quantum:
                current["state"] = "READY"
                ready.append(current)
                current = None
        elif used >= quantum:
            current["state"] = "READY"
            ready.append(current)
            current = None

    processes_out = []
    for row in rows:
        turnaround = row["completion"] - row["arrival"]
        processes_out.append({"pid": row["pid"], "start_time": row["start"], "completion_time": row["completion"],
                              "io_time": row["io"], "burst_time": row["cpu"],
                              "waiting_time": max(0, turnaround - row["cpu"] - row["io"]),
                              "turnaround_time": turnaround, "response_time": row["start"] - row["arrival"]})
    total = max(row["completion"] for row in rows)
    count = len(rows)
    return {"total_time": total, "timeline": timeline, "io_events": events, "processes": processes_out,
            "cpu_busy_time": busy,
            "average_waiting_time": sum(p["waiting_time"] for p in processes_out) / count,
            "average_turnaround_time": sum(p["turnaround_time"] for p in processes_out) / count,
            "average_response_time": sum(p["response_time"] for p in processes_out) / count,
            "cpu_utilization": busy * 100 / total, "throughput": count / total}


# ------------------------------------------------------------------ motor C
def run_c(binary, processes, quantum):
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "io_case.json"
        output = Path(tmp) / "cpu_timeline.json"
        source.write_text(json.dumps(processes), encoding="utf-8")
        completed = subprocess.run([str(binary), "--algo", "RR", "--quantum", str(quantum),
                                    "--file", str(source), "--out", str(output)],
                                   capture_output=True, text=True, timeout=60)
        if completed.returncode != 0:
            raise RuntimeError(f"El planificador C falló (código {completed.returncode}): {completed.stderr}")
        return json.loads(completed.stdout)


def audit(c_result, oracle):
    """Lista de diferencias entre el motor C y el oráculo (vacía si coinciden)."""
    problems = []
    if c_result["total_time"] != oracle["total_time"]:
        problems.append(f"total_time C={c_result['total_time']} oráculo={oracle['total_time']}")
    c_timeline = [{k: s[k] for k in ("pid", "start", "end")} for s in c_result["timeline"]]
    if c_timeline != oracle["timeline"]:
        index = next((i for i, (a, b) in enumerate(zip(c_timeline, oracle["timeline"])) if a != b),
                     min(len(c_timeline), len(oracle["timeline"])))
        problems.append(f"timeline difiere desde el segmento {index}")
    if c_result["io_events"] != oracle["io_events"]:
        problems.append("io_events difiere")
    keys = ("start_time", "completion_time", "io_time", "burst_time", "waiting_time",
            "turnaround_time", "response_time")
    c_rows = {p["pid"]: {k: p[k] for k in keys} for p in c_result["processes"]}
    for expected in oracle["processes"]:
        actual = c_rows.get(expected["pid"])
        wanted = {k: expected[k] for k in keys}
        if actual != wanted:
            problems.append(f"PID {expected['pid']}: C={actual} oráculo={wanted}")
    for key, digits in (("average_waiting_time", 2), ("average_turnaround_time", 2),
                        ("average_response_time", 2), ("cpu_utilization", 2), ("throughput", 4)):
        if abs(c_result[key] - oracle[key]) > 0.5 * 10 ** -digits + 1e-9:
            problems.append(f"{key} C={c_result[key]} oráculo={oracle[key]:.6f}")
    return problems


# ---------------------------------------------------------------- benchmark
def sweep(binary, profiles=tuple(PROFILES), quanta=DEFAULT_QUANTA, seed=DEFAULT_SEED,
          count=DEFAULT_PROCESSES, switch_cost=DEFAULT_SWITCH_COST):
    rows, workloads = [], {}
    for profile in profiles:
        processes = generate_workload(profile, seed, count)
        workloads[profile] = processes
        for quantum in quanta:
            c_result = run_c(binary, processes, quantum)
            oracle = rr_with_io(processes, quantum)
            problems = audit(c_result, oracle)
            if problems:
                raise AssertionError(f"{profile} q={quantum}: " + "; ".join(problems))
            dispatches = len(c_result["timeline"])
            rows.append({
                "profile": profile, "quantum": quantum, "total_time": c_result["total_time"],
                "throughput": round(oracle["throughput"], 6),
                "throughput_with_overhead": round(count / (c_result["total_time"] + switch_cost * dispatches), 6),
                "average_response_time": round(oracle["average_response_time"], 4),
                "average_turnaround_time": round(oracle["average_turnaround_time"], 4),
                "average_waiting_time": round(oracle["average_waiting_time"], 4),
                "cpu_utilization": round(oracle["cpu_utilization"], 4),
                "dispatches": dispatches,
                "io_interrupts": sum(e["event"] == "IO_INTERRUPT" for e in c_result["io_events"]),
            })
    return {"seed": seed, "processes_per_profile": count, "switch_cost": switch_cost,
            "quanta": list(quanta), "workloads": workloads, "results": rows}


# --------------------------------------------------------------------- gráficos
def render_line_chart(title, y_label, series, x_label="Quantum (ticks)"):
    """SVG sin dependencias: ``series`` = [(etiqueta, color, punteada, [(x, y), ...])]."""
    width, height = 760, 420
    left, right, top, bottom = 70, 190, 50, 60
    xs = [x for *_, points in series for x, _ in points]
    ys = [y for *_, points in series for _, y in points]
    if not xs:
        raise ValueError("No hay datos para graficar")
    x_min, x_max = min(xs), max(xs)
    y_max = max(ys) * 1.1 or 1
    plot_w, plot_h = width - left - right, height - top - bottom

    def px(x):
        return left + (x - x_min) / ((x_max - x_min) or 1) * plot_w

    def py(y):
        return top + plot_h - y / y_max * plot_h

    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
           f'viewBox="0 0 {width} {height}" font-family="Segoe UI, Arial, sans-serif" font-size="12">',
           f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
           f'<text x="{left}" y="28" font-size="16" font-weight="600" fill="#111827">{escape(title)}</text>']
    for step in range(6):
        value = y_max * step / 5
        y = py(value)
        out.append(f'<line x1="{left}" y1="{y:.1f}" x2="{left + plot_w}" y2="{y:.1f}" stroke="#e5e7eb"/>')
        out.append(f'<text x="{left - 8}" y="{y + 4:.1f}" text-anchor="end" fill="#374151">{value:.3g}</text>')
    for x in sorted(set(xs)):
        out.append(f'<line x1="{px(x):.1f}" y1="{top + plot_h}" x2="{px(x):.1f}" y2="{top + plot_h + 5}" stroke="#374151"/>')
        out.append(f'<text x="{px(x):.1f}" y="{top + plot_h + 20}" text-anchor="middle" fill="#374151">{x}</text>')
    out.append(f'<line x1="{left}" y1="{top}" x2="{left}" y2="{top + plot_h}" stroke="#374151"/>')
    out.append(f'<line x1="{left}" y1="{top + plot_h}" x2="{left + plot_w}" y2="{top + plot_h}" stroke="#374151"/>')
    out.append(f'<text x="{left + plot_w / 2:.1f}" y="{height - 15}" text-anchor="middle" fill="#111827">{escape(x_label)}</text>')
    out.append(f'<text transform="translate(18 {top + plot_h / 2:.1f}) rotate(-90)" text-anchor="middle" '
               f'fill="#111827">{escape(y_label)}</text>')
    for index, (label, color, dashed, points) in enumerate(series):
        path = " ".join(f"{'M' if i == 0 else 'L'}{px(x):.1f},{py(y):.1f}" for i, (x, y) in enumerate(points))
        dash = ' stroke-dasharray="6 4"' if dashed else ""
        out.append(f'<path d="{path}" fill="none" stroke="{color}" stroke-width="2.2"{dash}/>')
        for x, y in points:
            out.append(f'<circle cx="{px(x):.1f}" cy="{py(y):.1f}" r="3" fill="{color}">'
                       f'<title>{escape(label)}: q={x}, {y:.4g}</title></circle>')
        legend_y = top + 10 + index * 22
        out.append(f'<line x1="{width - right + 15}" y1="{legend_y}" x2="{width - right + 45}" y2="{legend_y}" '
                   f'stroke="{color}" stroke-width="2.2"{dash}/>')
        out.append(f'<text x="{width - right + 52}" y="{legend_y + 4}" fill="#111827">{escape(label)}</text>')
    out.append("</svg>")
    return "\n".join(out) + "\n"


CHARTS = {
    "throughput_vs_quantum.svg": ("Throughput vs quantum (RR con E/S)", "Procesos por tick", "throughput"),
    "respuesta_vs_quantum.svg": ("Tiempo de respuesta promedio vs quantum", "Ticks", "average_response_time"),
    "retorno_vs_quantum.svg": ("Tiempo de retorno promedio vs quantum", "Ticks", "average_turnaround_time"),
    "despachos_vs_quantum.svg": ("Despachos de CPU vs quantum", "Despachos (segmentos de CPU)", "dispatches"),
}


def charts(report):
    by_profile = {}
    for row in report["results"]:
        by_profile.setdefault(row["profile"], []).append(row)
    rendered = {}
    for filename, (title, y_label, key) in CHARTS.items():
        series = [(profile, PROFILE_COLORS.get(profile, "#374151"), False,
                   [(r["quantum"], r[key]) for r in rows]) for profile, rows in by_profile.items()]
        if key == "throughput":
            series += [(f"{profile} (c={report['switch_cost']})", PROFILE_COLORS.get(profile, "#374151"), True,
                        [(r["quantum"], r["throughput_with_overhead"]) for r in rows])
                       for profile, rows in by_profile.items()]
        rendered[filename] = render_line_chart(title, y_label, series)
    return rendered


def markdown_table(report):
    lines = ["| Perfil | q | Tiempo total | Throughput | Throughput con c | Respuesta | Retorno | Espera | CPU % | Despachos |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in report["results"]:
        lines.append(f"| {r['profile']} | {r['quantum']} | {r['total_time']} | {r['throughput']:.4f} | "
                     f"{r['throughput_with_overhead']:.4f} | {r['average_response_time']:.2f} | "
                     f"{r['average_turnaround_time']:.2f} | {r['average_waiting_time']:.2f} | "
                     f"{r['cpu_utilization']:.2f} | {r['dispatches']} |")
    return "\n".join(lines) + "\n"


def write_outputs(report, output_dir):
    output_dir = Path(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    (output_dir / "io_benchmark.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n",
                                                  encoding="utf-8")
    (output_dir / "io_benchmark_tabla.md").write_text(markdown_table(report), encoding="utf-8")
    for filename, svg in charts(report).items():
        (output_dir / filename).write_text(svg, encoding="utf-8")


def main(argv=None):
    parser = argparse.ArgumentParser(description="Benchmark RR con ráfagas de E/S")
    parser.add_argument("--binary", type=Path, help="planificador C ya compilado; por defecto se compila")
    parser.add_argument("--output-dir", type=Path, default=Path(__file__).resolve().parents[1] / "docs/benchmarks")
    parser.add_argument("--seed", type=int, default=DEFAULT_SEED)
    parser.add_argument("--processes", type=int, default=DEFAULT_PROCESSES)
    parser.add_argument("--switch-cost", type=float, default=DEFAULT_SWITCH_COST)
    parser.add_argument("--quanta", default=",".join(map(str, DEFAULT_QUANTA)))
    args = parser.parse_args(argv)
    try:
        quanta = tuple(int(q) for q in args.quanta.split(","))
        if any(q < 1 for q in quanta) or args.switch_cost < 0:
            raise ValueError("Quantum y costo de cambio deben ser positivos")
        with tempfile.TemporaryDirectory() as tmp:
            binary = args.binary or build_c(tmp, "scheduler", SCHEDULER_SOURCES)
            report = sweep(binary, quanta=quanta, seed=args.seed, count=args.processes,
                           switch_cost=args.switch_cost)
        write_outputs(report, args.output_dir)
    except (ValueError, RuntimeError, CBuildError, AssertionError, OSError) as error:
        print(json.dumps({"error": str(error)}, ensure_ascii=False), file=sys.stderr)
        return 2
    print(markdown_table(report), end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
