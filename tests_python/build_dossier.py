"""Genera el PDF del dossier final (S5.3) desde ``docs/dossier_final.md``.

No requiere dependencias de Python: convierte el subconjunto de Markdown que usa
el dossier (títulos, párrafos, listas, tablas, código, citas e imágenes) a HTML
con formato A4 y lo imprime con Chrome o Edge en modo *headless*.

Uso:
  python tests_python/build_dossier.py                 # HTML + PDF
  python tests_python/build_dossier.py --html-only     # solo HTML (sin navegador)
  python tests_python/build_dossier.py --browser "C:/ruta/chrome.exe"
"""
import argparse
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "docs/dossier_final.md"
OUTPUT = ROOT / "docs/dossier_final.pdf"
BROWSER_CANDIDATES = (
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    "google-chrome", "chromium", "chromium-browser", "microsoft-edge",
)

CSS = """
@page { size: A4; margin: 2.3cm 2.2cm 2.4cm 2.5cm;
        @bottom-center { content: counter(page); font: 10pt 'Times New Roman', serif; color: #444; } }
@page :first { @bottom-center { content: none; } }
body { font-family: 'Times New Roman', Times, serif; font-size: 11.5pt; line-height: 1.42; color: #111;
       text-align: justify; hyphens: auto; }
h1, h2, h3, h4 { font-family: Arial, Helvetica, sans-serif; color: #6b1d1d; text-align: left;
                 page-break-after: avoid; break-after: avoid; }
h1 { font-size: 18pt; margin: 0 0 .6em; }
h2 { font-size: 14.5pt; border-bottom: 1.5px solid #6b1d1d; padding-bottom: 3px; margin: 1.4em 0 .6em; }
h3 { font-size: 12pt; margin: 1.1em 0 .4em; }
h4 { font-size: 11pt; margin: .9em 0 .3em; color: #333; }
p { margin: .45em 0; }
ul, ol { margin: .35em 0 .5em 1.4em; padding: 0; }
li { margin: .12em 0; }
code { font-family: Consolas, 'Courier New', monospace; font-size: 9.5pt; background: #f3f4f6;
       padding: 0 2px; border-radius: 2px; }
pre { font-family: Consolas, 'Courier New', monospace; font-size: 8.6pt; line-height: 1.3; background: #f6f7f9;
      border: 1px solid #d9dce1; border-radius: 3px; padding: 7px 9px; white-space: pre-wrap;
      text-align: left; page-break-inside: avoid; break-inside: avoid; }
pre code { background: none; padding: 0; font-size: inherit; }
table { border-collapse: collapse; width: 100%; margin: .6em 0 .8em; font-size: 9.4pt; line-height: 1.28;
        text-align: left; page-break-inside: auto; }
tr { page-break-inside: avoid; break-inside: avoid; }
th { background: #6b1d1d; color: #fff; font-family: Arial, sans-serif; font-weight: 600; }
th, td { border: 1px solid #b9bec7; padding: 3px 5px; vertical-align: top; }
tr:nth-child(even) td { background: #f8f8fa; }
td.r, th.r { text-align: right; } td.c, th.c { text-align: center; }
blockquote { margin: .6em 0; padding: .3em .8em; border-left: 4px solid #6b1d1d; background: #faf5f5; }
figure { margin: .8em 0; text-align: center; page-break-inside: avoid; break-inside: avoid; }
figure img { max-width: 100%; max-height: 9.3cm; }
figcaption { font-size: 9.5pt; color: #444; margin-top: 3px; font-style: italic; }
a { color: #1d4ed8; text-decoration: none; }
.pagebreak { page-break-after: always; break-after: page; }
.cover { text-align: center; height: 24.5cm; display: flex; flex-direction: column; justify-content: space-between; }
.cover .inst { font-family: Arial, sans-serif; font-size: 12.5pt; font-weight: 600; color: #6b1d1d; line-height: 1.5; }
.cover .title { font-family: Arial, sans-serif; font-size: 25pt; font-weight: 700; color: #111; margin: .2em 0; }
.cover .subtitle { font-size: 14pt; color: #333; }
.cover table { width: 80%; margin: 0 auto; font-size: 10.5pt; }
.cover td { background: #fff !important; }
.cover table.team { width: 78%; font-size: 11.5pt; border-collapse: collapse; }
.cover table.team th { background: #7a0000; padding: 7px 10px; }
.cover table.team td { border: none; border-bottom: 1px solid #e3c9c9; padding: 7px 10px; }
.cover table.team tr:nth-child(odd) td { background: #fbf1f1 !important; }
.cover table.team tr:last-child td { border-bottom: 1.5px solid #7a0000; }
.toc { font-size: 10.5pt; line-height: 1.3; }
.toc ol { list-style: none; margin-left: 0; }
.toc li { margin: .06em 0; }
.toc ol ol { margin-left: 1.3em; }
"""

INLINE_CODE = re.compile(r"`([^`]+)`")
LINK = re.compile(r"\[([^\]]+)\]\(([^)\s]+)\)")
BOLD = re.compile(r"\*\*(.+?)\*\*")
ITALIC = re.compile(r"(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])")


def inline(text):
    """Escapa HTML y aplica código, enlaces, negrita y cursiva."""
    codes = []

    def keep_code(match):
        codes.append(f"<code>{html.escape(match.group(1))}</code>")
        return f"\x00{len(codes) - 1}\x00"

    text = INLINE_CODE.sub(keep_code, text)
    text = html.escape(text, quote=False)
    text = LINK.sub(lambda m: f'<a href="{html.escape(m.group(2))}">{m.group(1)}</a>', text)
    text = BOLD.sub(r"<strong>\1</strong>", text)
    text = ITALIC.sub(r"<em>\1</em>", text)
    return re.sub("\x00(\\d+)\x00", lambda m: codes[int(m.group(1))], text)


def slug(text):
    text = re.sub(r"<[^>]+>", "", text).lower()
    return re.sub(r"[^\w]+", "-", text, flags=re.UNICODE).strip("-")


def _cells(line):
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def _table(lines):
    header, aligns, *rows = lines
    classes = []
    for spec in _cells(aligns):
        classes.append(' class="r"' if spec.endswith(":") and not spec.startswith(":")
                       else ' class="c"' if spec.startswith(":") and spec.endswith(":") else "")
    out = ["<table><thead><tr>"]
    out += [f"<th{classes[i] if i < len(classes) else ''}>{inline(c)}</th>" for i, c in enumerate(_cells(header))]
    out.append("</tr></thead><tbody>")
    for row in rows:
        out.append("<tr>" + "".join(f"<td{classes[i] if i < len(classes) else ''}>{inline(c)}</td>"
                                    for i, c in enumerate(_cells(row))) + "</tr>")
    out.append("</tbody></table>")
    return "".join(out)


def markdown_to_html(markdown):
    """Convierte el subconjunto de Markdown del dossier; devuelve (html, títulos)."""
    lines = markdown.replace("\r\n", "\n").split("\n")
    out, headings, paragraph, index = [], [], [], 0

    def flush():
        if paragraph:
            out.append(f"<p>{inline(' '.join(paragraph))}</p>")
            paragraph.clear()

    while index < len(lines):
        line = lines[index]
        stripped = line.strip()
        if stripped == "<!-- raw -->":
            flush()
            end = lines.index("<!-- /raw -->", index + 1)
            out.append("\n".join(lines[index + 1:end]))
            index = end + 1
            continue
        if stripped == "<!-- pagebreak -->":
            flush()
            out.append('<div class="pagebreak"></div>')
        elif stripped == "<!-- toc -->":
            flush()
            out.append("\x01TOC\x01")
        elif stripped.startswith("```"):
            flush()
            end = index + 1
            while end < len(lines) and not lines[end].strip().startswith("```"):
                end += 1
            out.append(f"<pre><code>{html.escape(chr(10).join(lines[index + 1:end]))}</code></pre>")
            index = end + 1
            continue
        elif re.match(r"^#{1,4} ", stripped):
            flush()
            level = len(stripped) - len(stripped.lstrip("#"))
            text = inline(stripped[level + 1:])
            anchor = slug(text)
            headings.append((level, text, anchor))
            out.append(f'<h{level} id="{anchor}">{text}</h{level}>')
        elif stripped.startswith("|"):
            flush()
            end = index
            while end < len(lines) and lines[end].strip().startswith("|"):
                end += 1
            out.append(_table(lines[index:end]))
            index = end
            continue
        elif re.match(r"^!\[[^\]]*\]\([^)]+\)$", stripped):
            flush()
            alt, src = re.match(r"^!\[([^\]]*)\]\(([^)]+)\)$", stripped).groups()
            out.append(f'<figure><img src="{html.escape(src)}" alt="{html.escape(alt)}">'
                       f"<figcaption>{inline(alt)}</figcaption></figure>")
        elif re.match(r"^(\d+\.|-) ", stripped):
            flush()
            ordered = stripped[0].isdigit()
            items, end = [], index
            while end < len(lines):
                current = lines[end]
                if re.match(r"^(\d+\.|-) ", current.strip()) and not current.startswith("   "):
                    items.append(re.sub(r"^(\d+\.|-) ", "", current.strip()))
                elif current.startswith("  ") and current.strip() and items:
                    items[-1] += " " + current.strip()
                else:
                    break
                end += 1
            tag = "ol" if ordered else "ul"
            out.append(f"<{tag}>" + "".join(f"<li>{inline(item)}</li>" for item in items) + f"</{tag}>")
            index = end
            continue
        elif stripped.startswith("> "):
            flush()
            quote = []
            while index < len(lines) and lines[index].strip().startswith(">"):
                quote.append(lines[index].strip()[1:].strip())
                index += 1
            out.append(f"<blockquote>{inline(' '.join(quote))}</blockquote>")
            continue
        elif not stripped:
            flush()
        else:
            paragraph.append(stripped)
        index += 1
    flush()
    body = "\n".join(out)
    if "\x01TOC\x01" in body:
        body = body.replace("\x01TOC\x01", table_of_contents(headings))
    return body, headings


def table_of_contents(headings):
    out, open_sub = ['<nav class="toc"><ol>'], False
    for level, text, anchor in headings:
        if level not in (2, 3) or anchor == "índice":
            continue
        if level == 2:
            if open_sub:
                out.append("</ol></li>")
                open_sub = False
            elif len(out) > 1:
                out.append("</li>")
            out.append(f'<li><a href="#{anchor}">{text}</a>')
        else:
            if not open_sub:
                out.append("<ol>")
                open_sub = True
            out.append(f'<li><a href="#{anchor}">{text}</a></li>')
    out.append("</ol></li>" if open_sub else "</li>")
    out.append("</ol></nav>")
    return "".join(out)


def render_document(markdown, base_dir, title="YacheOS — Dossier final"):
    body, _ = markdown_to_html(markdown)
    base = Path(base_dir).resolve().as_uri() + "/"
    return (f'<!DOCTYPE html><html lang="es"><head><meta charset="utf-8"><base href="{base}">'
            f"<title>{html.escape(title)}</title><style>{CSS}</style></head><body>{body}</body></html>\n")


def find_browser(explicit=None):
    for candidate in ([explicit] if explicit else []) + list(BROWSER_CANDIDATES):
        path = shutil.which(candidate) or (candidate if os.path.isfile(candidate) else None)
        if path:
            return path
    return None


def print_pdf(browser, html_path, pdf_path):
    with tempfile.TemporaryDirectory() as profile:
        completed = subprocess.run([browser, "--headless", "--disable-gpu", "--no-first-run",
                                    f"--user-data-dir={profile}", "--no-pdf-header-footer",
                                    "--allow-file-access-from-files", f"--print-to-pdf={Path(pdf_path).resolve()}",
                                    Path(html_path).resolve().as_uri()],
                                   capture_output=True, text=True, timeout=180)
    if completed.returncode != 0 or not Path(pdf_path).is_file():
        raise RuntimeError(f"El navegador no generó el PDF: {completed.stderr.strip()[:400]}")


def main(argv=None):
    parser = argparse.ArgumentParser(description="Genera el dossier final en HTML y PDF")
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--browser")
    parser.add_argument("--title", default="YacheOS — Dossier final")
    parser.add_argument("--html-only", action="store_true")
    args = parser.parse_args(argv)
    document = render_document(args.source.read_text(encoding="utf-8"), args.source.parent, args.title)
    html_path = args.output.with_suffix(".html")
    html_path.write_text(document, encoding="utf-8")
    if args.html_only:
        print(html_path)
        return 0
    browser = find_browser(args.browser)
    if browser is None:
        print("No se encontró Chrome/Edge; usa --browser o --html-only", file=sys.stderr)
        return 2
    try:
        print_pdf(browser, html_path, args.output)
    finally:
        html_path.unlink(missing_ok=True)
    print(args.output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
