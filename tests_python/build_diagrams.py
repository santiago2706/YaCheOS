"""Genera los diagramas SVG del informe final en ``docs/diagramas``.

Los diagramas se dibujan con SVG plano (sin dependencias) para que el informe
se pueda regenerar en cualquier equipo. El diagrama de asignación de bloques se
calcula ejecutando el oráculo ``file_allocation.py``.
"""

from html import escape
from pathlib import Path

from file_allocation import METHODS, run_scenario

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "docs" / "diagramas"

CHERRY, NAVY, CYAN, AMBER = "#8B1A1A", "#0B1324", "#0284C7", "#D97706"
GREEN, VIOLET, GRAY, LIGHT, TEXT = "#059669", "#7C3AED", "#64748B", "#F1F3F7", "#1F2937"


class Svg:
    def __init__(self, width, height):
        self.w, self.h, self.parts = width, height, []

    def box(self, x, y, w, h, fill, lines, color="#fff", size=15, bold_first=True, rx=10, stroke=None, dash=False):
        extra = f' stroke="{stroke}" stroke-width="2"' + (' stroke-dasharray="7 5"' if dash else "") if stroke else ""
        self.parts.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}"{extra}/>')
        lines = [lines] if isinstance(lines, str) else lines
        step = size * 1.35
        top = y + h / 2 - step * (len(lines) - 1) / 2 + size * 0.35
        for i, line in enumerate(lines):
            weight = "700" if (i == 0 and bold_first) else "400"
            fs = size if i == 0 else size - 2
            self.parts.append(f'<text x="{x + w / 2}" y="{top + i * step}" text-anchor="middle" font-size="{fs}" '
                              f'font-weight="{weight}" fill="{color}">{escape(line)}</text>')

    def text(self, x, y, value, size=14, color=TEXT, anchor="middle", weight="400", italic=False):
        style = ' font-style="italic"' if italic else ""
        self.parts.append(f'<text x="{x}" y="{y}" text-anchor="{anchor}" font-size="{size}" font-weight="{weight}" '
                          f'fill="{color}"{style}>{escape(value)}</text>')

    def arrow(self, x1, y1, x2, y2, color=GRAY, label=None, dash=False, both=False, lx=None, ly=None, width=2.5):
        dashes = ' stroke-dasharray="8 6"' if dash else ""
        start = ' marker-start="url(#a-start)"' if both else ""
        self.parts.append(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="{width}"'
                          f'{dashes} marker-end="url(#a-end)"{start} style="color:{color}"/>')
        if label:
            self.text(lx if lx is not None else (x1 + x2) / 2, ly if ly is not None else (y1 + y2) / 2 - 8, label, 13, color)

    def raw(self, fragment):
        self.parts.append(fragment)

    def render(self):
        defs = ('<defs><marker id="a-end" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto">'
                '<path d="M0,0 L10,5 L0,10 z" fill="context-stroke"/></marker>'
                '<marker id="a-start" viewBox="0 0 10 10" refX="1" refY="5" markerWidth="7" markerHeight="7" orient="auto">'
                '<path d="M10,0 L0,5 L10,10 z" fill="context-stroke"/></marker></defs>')
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" width="{self.w}" height="{self.h}" '
                f'font-family="Arial, Helvetica, sans-serif">{defs}<rect width="100%" height="100%" fill="#fff"/>'
                + "".join(self.parts) + "</svg>\n")


def arquitectura():
    s = Svg(900, 470)
    s.box(40, 20, 820, 80, CYAN, ["Navegador: lo que ve el estudiante", "escritorio, terminal, Task Manager, Bloc de Notas, Sincronización y MMU"])
    s.arrow(450, 100, 450, 145, GRAY, "pedidos y respuestas en formato JSON", both=True, lx=610, ly=128)
    s.box(40, 145, 820, 80, NAVY, ["Servidor en Go: el coordinador", "recuerda el estado de la sesión y llama al motor que corresponde"])
    s.arrow(450, 225, 450, 270, GRAY, "ejecuta los motores y lee su resultado", both=True, lx=620, ly=253)
    s.box(40, 270, 260, 90, CHERRY, ["Motores en C", "CPU, memoria, archivos"])
    s.box(320, 270, 260, 90, VIOLET, ["Sincronización en Go", "semáforos y filósofos"])
    s.box(600, 270, 260, 90, AMBER, ["Módulos en Python", "reemplazo de páginas, cifrado"])
    s.box(40, 385, 820, 70, "#E8F5EF", ["Oráculos y pruebas automáticas", "repiten cada cálculo por su cuenta y avisan si un motor se equivoca"],
          color=GREEN, stroke=GREEN, dash=True)
    return s


def estados_proceso():
    s = Svg(900, 300)
    pos = {"NEW": (30, "Nuevo"), "READY": (230, "Listo"), "RUNNING": (450, "En ejecución"), "TERMINATED": (690, "Terminado")}
    colors = {"NEW": GRAY, "READY": GREEN, "RUNNING": CYAN, "TERMINATED": NAVY}
    for key, (x, name) in pos.items():
        s.box(x, 60, 180, 70, colors[key], [name, key], size=16)
    s.box(340, 210, 180, 70, AMBER, ["Bloqueado", "BLOCKED"], size=16)
    s.arrow(210, 95, 228, 95, GRAY)
    s.arrow(410, 85, 448, 85, GRAY)
    s.text(430, 45, "el planificador lo elige", 13, GRAY)
    s.arrow(448, 112, 412, 112, GRAY)
    s.text(430, 150, "se acabó su turno (quantum)", 13, GRAY)
    s.arrow(630, 95, 688, 95, GRAY, "terminó", lx=660, ly=80)
    s.arrow(540, 130, 480, 208, AMBER, "pide E/S (disco, teclado…)", lx=640, ly=190)
    s.arrow(380, 208, 330, 132, GREEN, "la E/S terminó (interrupción)", lx=215, ly=190)
    return s


def flujo_trabajo():
    s = Svg(900, 200)
    steps = [("Rama propia", "una por tarea", NAVY), ("Commits", "cambios pequeños", NAVY), ("Pull request", "pedido de revisión", NAVY),
             ("Pruebas automáticas", "en GitHub Actions", GREEN), ("Rama principal", "main", CHERRY)]
    for i, (a, b, c) in enumerate(steps):
        x = 10 + i * 178
        s.box(x, 50, 160, 90, c, [a, b], size=14)
        if i < len(steps) - 1:
            s.arrow(x + 160, 95, x + 176, 95, GRAY)
    s.text(450, 180, "Si una prueba falla, el cambio no se integra hasta corregirlo.", 14, GRAY, italic=True)
    return s


def paginacion():
    s = Svg(900, 330)
    s.box(20, 40, 170, 80, NAVY, ["10000", "dirección virtual"], size=22)
    s.arrow(190, 80, 240, 80, GRAY)
    s.box(240, 20, 190, 55, CYAN, ["Página 2", "10000 ÷ 4096"], size=17)
    s.box(240, 85, 190, 55, AMBER, ["Desplazamiento 1808", "lo que sobra"], size=15)
    s.arrow(430, 47, 495, 47, GRAY)
    s.raw('<rect x="495" y="15" width="150" height="150" rx="8" fill="#fff" stroke="#7C3AED" stroke-width="2"/>')
    s.text(570, 37, "Tabla de páginas", 13, VIOLET, weight="700")
    for i, (p, m) in enumerate([(0, 5), (1, 2), (2, 7), (3, 0)]):
        y = 50 + i * 27
        fill = VIOLET if p == 2 else LIGHT
        color = "#fff" if p == 2 else TEXT
        s.raw(f'<rect x="503" y="{y}" width="134" height="23" rx="4" fill="{fill}"/>')
        s.text(570, y + 16, f"página {p} → marco {m}", 13, color, weight="700" if p == 2 else "400")
    s.arrow(645, 113, 700, 113, GRAY)
    s.raw('<path d="M430 112 L470 112 L470 200 L780 200 L780 160" fill="none" stroke="#64748B" stroke-width="2.5" marker-end="url(#a-end)" style="color:#64748B"/>')
    s.box(700, 70, 180, 90, GREEN, ["30480", "7 × 4096 + 1808"], size=24)
    s.text(450, 250, "La memoria se divide en páginas de 4096 bytes. La dirección se parte en dos: número de página y desplazamiento.", 14, TEXT)
    s.text(450, 275, "La tabla dice en qué marco (casillero de la memoria física) está la página; el desplazamiento se mantiene.", 14, TEXT)
    s.text(450, 305, "Página 2 está en el marco 7  →  7 × 4096 + 1808 = 30480", 15, CHERRY, weight="700")
    return s


def inodo():
    s = Svg(900, 260)
    s.box(20, 30, 210, 200, NAVY, ["Inodo (ficha del archivo)", "dueño: root", "permisos: 0644", "tamaño en bytes", "12 punteros directos", "1 puntero indirecto"], size=15)
    for i in range(12):
        x, y = 290 + (i % 6) * 62, 30 + (i // 6) * 62
        s.box(x, y, 52, 52, CYAN, [f"{i + 1}"], size=14, rx=5)
    s.text(475, 160, "12 bloques de datos de 1 KB, apuntados directamente", 13, CYAN)
    s.arrow(230, 80, 286, 56, GRAY)
    s.box(290, 180, 120, 52, AMBER, ["Bloque índice", "52 punteros"], size=13, rx=5)
    s.arrow(230, 200, 286, 206, GRAY)
    s.arrow(410, 206, 480, 206, GRAY)
    for i in range(6):
        s.box(484 + i * 40, 186, 34, 40, "#FCD34D", [""], rx=4)
    s.text(730, 212, "… hasta 52 más", 13, AMBER, anchor="start")
    s.text(450, 252, "12 + 52 = 64 bloques de 1 KB  →  un archivo puede medir hasta 64 KB", 14, CHERRY, weight="700")
    return s


def asignacion_bloques():
    names = {"CONTIGUOUS": "Contigua", "LINKED": "Enlazada", "INDEXED": "Indexada"}
    colors = {"A": CYAN, "C": VIOLET, "E": AMBER, "F": CHERRY}
    s = Svg(900, 330)
    s.text(450, 22, "Disco de 16 bloques: se crean A, B, C, D y E; se borran B y D; luego se pide F (6 bloques)", 14, TEXT)
    for row, method in enumerate(METHODS):
        result = run_scenario(method)
        cells = [""] * 16
        alive = {}
        for step in result["steps"]:
            if step["operation"] == "create" and step["ok"]:
                alive[step["file"]] = step["blocks"]
            elif step["operation"] == "delete":
                alive.pop(step["file"], None)
        for name, blocks in alive.items():
            for block in blocks:
                cells[block] = name
        y = 50 + row * 85
        s.text(20, y + 33, names[method], 16, NAVY, anchor="start", weight="700")
        for i, name in enumerate(cells):
            fill = colors.get(name, "#E5E7EB")
            s.box(125 + i * 37, y + 5, 33, 45, fill, [name], size=14, rx=4)
        final = result["steps"][-1]
        verdict, color = ("F no cabe", CHERRY) if not final["ok"] else ("F sí cabe", GREEN)
        s.text(730, y + 33, verdict, 16, color, anchor="start", weight="700")
    s.text(450, 315, "Gris = bloque libre. En la contigua sobran 11 bloques, pero ningún tramo seguido de 6: eso es fragmentación externa.", 13, GRAY)
    return s


def mensajes():
    s = Svg(900, 360)
    for x, label, color in [(200, "Nodo A (puerto 9101)", CYAN), (650, "Nodo B (puerto 9102)", VIOLET)]:
        s.box(x - 110, 15, 220, 45, color, [label], size=15)
        s.raw(f'<line x1="{x}" y1="60" x2="{x}" y2="340" stroke="#94A3B8" stroke-width="2" stroke-dasharray="6 6"/>')
    s.arrow(200, 105, 648, 105, CYAN, "m-001 · pedido: “ping desde A”", lx=425, ly=95)
    s.arrow(650, 160, 202, 160, VIOLET, "m-002 · respuesta a m-001: “pong desde B”", lx=425, ly=150)
    s.box(590, 195, 120, 36, "#E5E7EB", ["B se detiene"], color=GRAY, size=13, stroke=GRAY)
    s.arrow(200, 250, 560, 250, GRAY, "m-003 · pedido sin respuesta…", dash=True, lx=380, ly=240)
    s.box(80, 280, 240, 50, "#FBF1F1", ["A espera 2 segundos", "y avisa: TIMEOUT"], color=CHERRY, size=14, stroke=CHERRY)
    return s


def cifrado():
    s = Svg(900, 300)
    s.text(220, 25, "Simétrico (AES): una misma clave", 16, CHERRY, weight="700")
    s.box(20, 50, 120, 60, LIGHT, ["archivo"], color=TEXT, size=15)
    s.arrow(140, 80, 170, 80)
    s.box(170, 45, 110, 70, CHERRY, ["cifrar", "clave K"], size=15)
    s.arrow(280, 80, 310, 80)
    s.box(310, 50, 120, 60, "#334155", ["texto ilegible"], size=14)
    s.arrow(370, 110, 370, 150)
    s.box(310, 150, 120, 60, CHERRY, ["descifrar", "misma clave K"], size=14)
    s.arrow(310, 180, 140, 180)
    s.box(20, 150, 120, 60, LIGHT, ["archivo", "idéntico"], color=TEXT, size=15)
    s.text(680, 25, "Asimétrico (RSA): un par de claves", 16, VIOLET, weight="700")
    s.box(480, 50, 120, 60, LIGHT, ["mensaje", "(≤ 190 B)"], color=TEXT, size=15)
    s.arrow(600, 80, 630, 80)
    s.box(630, 45, 120, 70, VIOLET, ["cifrar", "clave pública"], size=14)
    s.arrow(750, 80, 770, 80)
    s.box(770, 50, 115, 60, "#334155", ["ilegible"], size=14)
    s.arrow(827, 110, 827, 150)
    s.box(760, 150, 130, 60, VIOLET, ["descifrar", "clave privada"], size=14)
    s.arrow(760, 180, 600, 180)
    s.box(480, 150, 120, 60, LIGHT, ["mensaje", "idéntico"], color=TEXT, size=15)
    s.text(450, 255, "Con una clave equivocada, o si se altera un solo bit, el descifrado se rechaza en lugar de devolver basura.", 14, TEXT)
    s.text(450, 280, "Para archivos grandes se combinan: RSA protege una clave AES, y AES cifra el archivo (cifrado híbrido).", 14, GRAY)
    return s


def oraculo():
    s = Svg(900, 250)
    s.box(20, 85, 170, 80, NAVY, ["Misma entrada", "p. ej. 4 procesos"], size=16)
    s.arrow(190, 110, 300, 60)
    s.arrow(190, 140, 300, 190)
    s.box(300, 20, 230, 80, CHERRY, ["Motor del simulador", "C o Go"], size=16)
    s.box(300, 150, 230, 80, GREEN, ["Oráculo", "Python, escrito desde la teoría"], size=16)
    s.arrow(530, 60, 640, 110)
    s.arrow(530, 190, 640, 140)
    s.box(640, 85, 240, 80, LIGHT, ["¿Coinciden número a número?", "sí → la prueba pasa", "no → señala la primera diferencia"],
          color=TEXT, size=15, stroke=GRAY)
    return s


DIAGRAMS = {"arquitectura": arquitectura, "estados_proceso": estados_proceso, "flujo_trabajo": flujo_trabajo,
            "paginacion": paginacion, "inodo": inodo, "asignacion_bloques": asignacion_bloques,
            "mensajes": mensajes, "cifrado": cifrado, "oraculo": oraculo}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, build in DIAGRAMS.items():
        (OUT / f"{name}.svg").write_text(build().render(), encoding="utf-8")
        print(OUT / f"{name}.svg")


if __name__ == "__main__":
    main()
