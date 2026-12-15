"""Compila ejecutables C del núcleo para pruebas de caja negra y benchmarks.

Cada uso compila en un directorio temporal: no depende de binarios locales ni
de ``make`` (en Windows suele faltar) y falla con un mensaje accionable.
"""
import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE_DIR = Path(os.environ.get("YACHEOS_CORE_C_DIR", ROOT / "src/core_c"))
SCHEDULER_SOURCES = ["queue.c", "scheduler_nonpreemptive.c", "scheduler_preemptive.c", "scheduler.c"]


class CBuildError(RuntimeError):
    """No se pudo compilar un ejecutable C (fuentes, GCC o errores de compilación)."""


def build_c(output_dir, name, sources, defines=()):
    paths = [CORE_DIR / source for source in sources]
    missing = [str(path) for path in paths if not path.is_file()]
    if missing:
        raise CBuildError("Faltan fuentes C del equipo: " + ", ".join(missing))
    if shutil.which("gcc") is None:
        raise CBuildError("No se encontró gcc en PATH; instala GCC o añade su carpeta bin a PATH")
    binary = Path(output_dir) / (name + (".exe" if os.name == "nt" else ""))
    command = ["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
               *[f"-D{define}" for define in defines], *map(str, paths), "-o", str(binary)]
    try:
        subprocess.run(command, check=True, capture_output=True, text=True)
    except subprocess.CalledProcessError as error:
        raise CBuildError(f"No se pudo compilar {name}:\n{error.stderr}") from error
    except OSError as error:
        raise CBuildError(f"No se pudo iniciar GCC: {error}") from error
    return binary


def compile_c(output_dir, name, sources, defines=()):
    """Variante para pytest: convierte el error de compilación en un fallo legible."""
    import pytest

    try:
        return build_c(output_dir, name, sources, defines)
    except CBuildError as error:
        pytest.fail(str(error), pytrace=False)
