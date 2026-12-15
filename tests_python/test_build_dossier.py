"""S5.3: el conversor del dossier produce HTML válido y seguro sin dependencias."""
import re
from pathlib import Path

from build_dossier import SOURCE, inline, markdown_to_html, render_document


def test_inline_escapes_html_and_keeps_code_literal():
    assert inline("a < b & **c**") == "a &lt; b &amp; <strong>c</strong>"
    assert inline("`<script>` *x*") == "<code>&lt;script&gt;</code> <em>x</em>"
    assert inline("ver [plan](docs/plan.md)") == 'ver <a href="docs/plan.md">plan</a>'
    assert inline("2 * 3 * 4") == "2 * 3 * 4"


def test_tables_lists_code_and_figures():
    body, headings = markdown_to_html(
        "## 1. Título\n\n| A | B |\n|---|---:|\n| x | 1 |\n\n- uno\n- dos\n  continúa\n\n"
        "1. a\n2. b\n\n```text\n<pre> & raw\n```\n\n![Gantt FCFS](gantt/gantt_fcfs.svg)\n")
    assert headings == [(2, "1. Título", "1-título")]
    assert '<th>A</th><th class="r">B</th>' in body and '<td class="r">1</td>' in body
    assert "<ul><li>uno</li><li>dos continúa</li></ul>" in body
    assert "<ol><li>a</li><li>b</li></ol>" in body
    assert "<pre><code>&lt;pre&gt; &amp; raw</code></pre>" in body
    assert '<img src="gantt/gantt_fcfs.svg" alt="Gantt FCFS">' in body


def test_raw_blocks_toc_and_pagebreaks():
    body, _ = markdown_to_html("<!-- raw -->\n<div class=\"cover\">X</div>\n<!-- /raw -->\n## Índice\n\n"
                               "<!-- toc -->\n\n<!-- pagebreak -->\n## 1. A\n### 1.1 B\n## 2. C\n")
    assert body.startswith('<div class="cover">X</div>')
    assert '<nav class="toc"><ol><li><a href="#1-a">1. A</a><ol><li><a href="#1-1-b">1.1 B</a></li></ol></li>' in body
    assert '<li><a href="#2-c">2. C</a></li></ol></nav>' in body
    assert 'href="#índice"' not in body
    assert '<div class="pagebreak"></div>' in body


def test_real_dossier_renders_and_references_existing_images():
    markdown = SOURCE.read_text(encoding="utf-8")
    document = render_document(markdown, SOURCE.parent)
    assert document.startswith("<!DOCTYPE html>") and "\x01" not in document
    for line in markdown.splitlines():
        match = re.match(r"^!\[[^\]]*\]\(([^)]+)\)$", line.strip())
        if match:
            image = match.group(1)
            assert (SOURCE.parent / image).is_file(), image
    assert "__PYTEST__" not in markdown and "__GOTEST__" not in markdown, "faltan los conteos de pruebas"
    assert Path(SOURCE.with_suffix(".pdf")).is_file(), "regenera el PDF con build_dossier.py"
