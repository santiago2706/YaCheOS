"""Oráculo de asignación de archivos: contigua, enlazada e indexada (S3.5, M4).

Simula un disco virtual de bloques en memoria y guarda bytes reales en él, de
modo que cada método se puede comprobar escribiendo, leyendo y borrando el
mismo archivo. Sirve de referencia para validar la implementación C del VFS:

* CONTIGUOUS: el directorio guarda (inicio, longitud). Primer ajuste sobre una
  secuencia de bloques libres consecutivos; sufre fragmentación externa.
* LINKED: cada bloque reserva ``ptr_size`` bytes al final para el número del
  siguiente bloque (``0xFFFF`` = fin). Acceso directo recorre la cadena.
* INDEXED: un bloque índice contiene los punteros a los bloques de datos.
  Acceso directo en dos lecturas; el índice limita el tamaño máximo.

Uso: python tests_python/file_allocation.py [--blocks 16 --block-size 64 --ptr-size 2]
Imprime en JSON la comparación del escenario documentado en el informe.
"""
import argparse
import json
import sys

METHODS = ("CONTIGUOUS", "LINKED", "INDEXED")
END_OF_CHAIN = 0xFFFF


class AllocationError(Exception):
    """Error esperado del disco virtual con código estable para el contrato JSON."""

    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


class VirtualDisk:
    def __init__(self, method, blocks=16, block_size=64, ptr_size=2):
        if method not in METHODS:
            raise ValueError(f"Método no soportado: {method}")
        if type(blocks) is not int or not 2 <= blocks <= END_OF_CHAIN:
            raise ValueError("La cantidad de bloques debe estar entre 2 y 65535")
        if type(ptr_size) is not int or ptr_size < 2 or type(block_size) is not int or block_size < 2 * ptr_size:
            raise ValueError("Tamaño de bloque o de puntero inválido")
        self.method = method
        self.blocks = blocks
        self.block_size = block_size
        self.ptr_size = ptr_size
        self.disk = bytearray(blocks * block_size)
        self.used = [False] * blocks
        self.directory = {}  # nombre -> metadatos del método
        self.reads = 0

    # ----------------------------------------------------------------- bloques
    def _read_block(self, block):
        self.reads += 1
        start = block * self.block_size
        return bytes(self.disk[start:start + self.block_size])

    def _write_block(self, block, payload):
        assert len(payload) <= self.block_size
        start = block * self.block_size
        self.disk[start:start + self.block_size] = payload.ljust(self.block_size, b"\0")

    def _free_blocks(self):
        return [index for index, busy in enumerate(self.used) if not busy]

    def _payload_per_block(self):
        return self.block_size - self.ptr_size if self.method == "LINKED" else self.block_size

    def _encode_ptr(self, block):
        return block.to_bytes(self.ptr_size, "little")

    def _decode_ptr(self, raw):
        return int.from_bytes(raw, "little")

    def blocks_needed(self, size):
        data_blocks = max(1, -(-size // self._payload_per_block()))
        return data_blocks + (1 if self.method == "INDEXED" else 0)

    # -------------------------------------------------------------- operaciones
    def create(self, name, data):
        if not isinstance(name, str) or not name or "/" in name:
            raise AllocationError("INVALID_NAME", "Nombre de archivo inválido")
        if not isinstance(data, (bytes, bytearray)):
            raise AllocationError("INVALID_DATA", "El contenido debe ser bytes")
        if name in self.directory:
            raise AllocationError("EXISTS", f"{name} ya existe")
        data = bytes(data)
        payload = self._payload_per_block()
        data_blocks = max(1, -(-len(data) // payload))
        chunks = [data[i * payload:(i + 1) * payload] for i in range(data_blocks)]
        free = self._free_blocks()

        if self.method == "CONTIGUOUS":
            start = self._first_fit(data_blocks)
            if start is None:
                code = "NO_CONTIGUOUS_SPACE" if len(free) >= data_blocks else "NO_SPACE"
                raise AllocationError(code, f"No hay {data_blocks} bloques consecutivos libres")
            assigned = list(range(start, start + data_blocks))
            for block, chunk in zip(assigned, chunks):
                self._write_block(block, chunk)
            meta = {"start": start, "length": data_blocks}
        elif self.method == "LINKED":
            if len(free) < data_blocks:
                raise AllocationError("NO_SPACE", "Bloques libres insuficientes")
            assigned = free[:data_blocks]
            for position, (block, chunk) in enumerate(zip(assigned, chunks)):
                following = assigned[position + 1] if position + 1 < data_blocks else END_OF_CHAIN
                self._write_block(block, chunk.ljust(payload, b"\0") + self._encode_ptr(following))
            meta = {"start": assigned[0], "end": assigned[-1]}
        else:
            max_pointers = self.block_size // self.ptr_size
            if data_blocks > max_pointers:
                raise AllocationError("FILE_TOO_BIG", f"El índice admite como máximo {max_pointers} bloques")
            if len(free) < data_blocks + 1:
                raise AllocationError("NO_SPACE", "Bloques libres insuficientes")
            index_block, assigned_data = free[0], free[1:data_blocks + 1]
            for block, chunk in zip(assigned_data, chunks):
                self._write_block(block, chunk)
            self._write_block(index_block, b"".join(self._encode_ptr(b) for b in assigned_data))
            assigned = [index_block] + assigned_data
            meta = {"index_block": index_block}

        for block in assigned:
            self.used[block] = True
        meta["size"] = len(data)
        self.directory[name] = meta
        return list(assigned)

    def _first_fit(self, count):
        run = 0
        for index, busy in enumerate(self.used):
            run = 0 if busy else run + 1
            if run == count:
                return index - count + 1
        return None

    def file_blocks(self, name):
        """Bloques de datos del archivo, en orden lógico, leyendo los metadatos del disco."""
        meta = self._meta(name)
        count = max(1, -(-meta["size"] // self._payload_per_block()))
        if self.method == "CONTIGUOUS":
            return list(range(meta["start"], meta["start"] + meta["length"]))
        if self.method == "LINKED":
            chain, block = [], meta["start"]
            while block != END_OF_CHAIN:
                if block >= self.blocks or len(chain) > self.blocks:
                    raise AllocationError("CORRUPT", "Cadena de bloques inválida")
                chain.append(block)
                block = self._decode_ptr(self._read_block(block)[-self.ptr_size:])
            return chain
        raw = self._read_block(meta["index_block"])
        return [self._decode_ptr(raw[i * self.ptr_size:(i + 1) * self.ptr_size]) for i in range(count)]

    def read(self, name):
        meta = self._meta(name)
        payload = self._payload_per_block()
        if self.method == "LINKED":
            # Una sola pasada: cada lectura entrega los datos y el siguiente puntero.
            parts, block, visited = [], meta["start"], 0
            while block != END_OF_CHAIN:
                if block >= self.blocks or visited > self.blocks:
                    raise AllocationError("CORRUPT", "Cadena de bloques inválida")
                raw = self._read_block(block)
                parts.append(raw[:payload])
                block = self._decode_ptr(raw[-self.ptr_size:])
                visited += 1
            return b"".join(parts)[:meta["size"]]
        data = b"".join(self._read_block(block)[:payload] for block in self.file_blocks(name))
        return data[:meta["size"]]

    def delete(self, name):
        meta = self._meta(name)
        released = self.file_blocks(name)
        if self.method == "INDEXED":
            released = [meta["index_block"]] + released
        for block in released:
            self.used[block] = False
            self._write_block(block, b"")
        del self.directory[name]
        return released

    def direct_access_reads(self, name, offset):
        """Lecturas de disco para obtener el byte ``offset`` sin caché."""
        meta = self._meta(name)
        if type(offset) is not int or not 0 <= offset < meta["size"]:
            raise AllocationError("INVALID_OFFSET", "Desplazamiento fuera del archivo")
        logical = offset // self._payload_per_block()
        if self.method == "CONTIGUOUS":
            return 1  # inicio + desplazamiento se calcula sin leer otros bloques
        if self.method == "LINKED":
            return logical + 1  # recorrer la cadena hasta el bloque lógico
        return 2  # bloque índice + bloque de datos

    def _meta(self, name):
        if name not in self.directory:
            raise AllocationError("NOT_FOUND", f"{name} no existe")
        return self.directory[name]

    # ----------------------------------------------------------------- métricas
    def usage(self):
        free = self._free_blocks()
        largest_run = run = 0
        for busy in self.used:
            run = 0 if busy else run + 1
            largest_run = max(largest_run, run)
        files = {}
        for name, meta in self.directory.items():
            data_blocks = max(1, -(-meta["size"] // self._payload_per_block()))
            metadata_bytes = {"CONTIGUOUS": 0, "LINKED": data_blocks * self.ptr_size,
                              "INDEXED": self.block_size}[self.method]
            capacity = data_blocks * self._payload_per_block()
            files[name] = {"size": meta["size"], "data_blocks": data_blocks,
                           "disk_blocks": data_blocks + (1 if self.method == "INDEXED" else 0),
                           "metadata_bytes_on_disk": metadata_bytes,
                           "internal_fragmentation_bytes": capacity - meta["size"]}
        free_count = len(free)
        external = 0.0 if free_count == 0 else round(1 - largest_run / free_count, 4)
        return {"method": self.method, "total_blocks": self.blocks, "used_blocks": self.blocks - free_count,
                "free_blocks": free_count, "largest_free_run": largest_run,
                "external_fragmentation": external, "files": files}


# Tamaños en bytes elegidos para que, con 16 bloques de 64 B, los tres métodos
# alojen A-E y difieran en F: la contigua tiene 11 bloques libres pero ningún
# hueco de 6 consecutivos (fragmentación externa); enlazada e indexada sí la alojan.
SCENARIO = [
    ("create", "A", 120), ("create", "B", 180), ("create", "C", 120), ("create", "D", 180),
    ("create", "E", 60), ("delete", "B", None), ("delete", "D", None), ("create", "F", 360),
]


def run_scenario(method, blocks=16, block_size=64, ptr_size=2, scenario=SCENARIO):
    """Ejecuta el mismo escenario (tamaños en bytes) con el método indicado."""
    disk = VirtualDisk(method, blocks, block_size, ptr_size)
    steps, contents = [], {}
    for operation, name, size_bytes in scenario:
        entry = {"operation": operation, "file": name}
        try:
            if operation == "create":
                data = bytes((ord(name) * 31 + i) % 256 for i in range(size_bytes))
                entry["blocks"] = disk.create(name, data)
                contents[name] = data
            else:
                entry["released"] = disk.delete(name)
                contents.pop(name)
            entry["ok"] = True
        except AllocationError as error:
            entry.update(ok=False, error=error.code)
        steps.append(entry)
    for name, data in contents.items():
        if disk.read(name) != data:
            raise AssertionError(f"{method}: contenido de {name} no coincide")
    access = {}
    for name in contents:
        size = disk.directory[name]["size"]
        disk.reads = 0
        disk.read(name)
        sequential = disk.reads
        access[name] = {"sequential_reads": sequential,
                        "direct_reads_last_byte": disk.direct_access_reads(name, size - 1)}
    return {"method": method, "steps": steps, "usage": disk.usage(), "access": access}


def compare(blocks=16, block_size=64, ptr_size=2):
    return {method: run_scenario(method, blocks, block_size, ptr_size) for method in METHODS}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--blocks", type=int, default=16)
    parser.add_argument("--block-size", type=int, default=64)
    parser.add_argument("--ptr-size", type=int, default=2)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(compare(args.blocks, args.block_size, args.ptr_size), ensure_ascii=False, indent=2))
    except (ValueError, AllocationError) as error:
        print(json.dumps({"error": str(error)}, ensure_ascii=False), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
