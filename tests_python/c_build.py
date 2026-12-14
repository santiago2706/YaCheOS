"""Compila ejecutables C del núcleo para las pruebas de caja negra.

Cada suite compila en un directorio temporal: no depende de binarios locales
ni de ``make`` (en Windows suele faltar) y falla con un mensaje accionable.
"""
import os
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
CORE_DIR = Path(os.environ.get("YACHEOS_CORE_C_DIR", ROOT / "src/core_c"))


def compile_c(output_dir, name, sources, defines=()):
    paths = [CORE_DIR / source for source in sources]
    missing = [str(path) for path in paths if not path.is_file()]
    if missing:
        pytest.fail("Faltan fuentes C del equipo: " + ", ".join(missing), pytrace=False)
    if shutil.which("gcc") is None:
        pytest.fail("No se encontró gcc en PATH; instala GCC o añade su carpeta bin a PATH", pytrace=False)
    binary = Path(output_dir) / (name + (".exe" if os.name == "nt" else ""))
    command = ["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
               *[f"-D{define}" for define in defines], *map(str, paths), "-o", str(binary)]
    try:
        subprocess.run(command, check=True, capture_output=True, text=True)
    except subprocess.CalledProcessError as error:
        pytest.fail(f"No se pudo compilar {name}:\n{error.stderr}", pytrace=False)
    return binary
