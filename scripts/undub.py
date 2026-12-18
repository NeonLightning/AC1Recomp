"""Index known swosho v1.1-beta patches without reading or writing a disc."""
from bisect import bisect_right
import hashlib
import io
import lzma
from pathlib import Path
import struct
import sys
import tempfile

PATCHES = {
    "4b023120a0104930fd038606cdead4ec28dfcdbc2ff175c87c0e504bb5c6a691": "ac",
    "12e798bcad92555f2a222a0836d58783edac3d5b047c4a7e73e3673730394a7e": "pp",
    "fa310cd702650292b5201ebb130c324a0f156f73dfb7b422eedffd25547a6da2": "m1",
    "eab6326a7f5326fe8af66d5cae6d517f3eaadcd6cb11810bb72e2fcffa47066b": "m2",
}
LITERAL = 1 << 31


def number(stream):
    value = 0
    while True:
        byte = stream.read(1)[0]
        value = (value << 7) | (byte & 127)
        if byte < 128:
            return value


def code_table():
    # RFC 3284 default table. Negative modes denote RUN and ADD.
    table = [[(-2, 0)]] + [[(-1, n)] for n in range(18)]
    for mode in range(9):
        table.extend([(mode, n)] for n in [0, *range(4, 19)])
    for mode in range(9):
        for add in range(1, 5):
            for copy in range(4, 7 if mode < 6 else 5):
                table.append([(-1, add), (mode, copy)])
    return table + [[(mode, 4), (-1, 1)] for mode in range(9)]


def index(data, output):
    # Only called after matching the complete patch hash. These streams
    # use the default table, source windows and continuous XZ per section.
    patch = io.BytesIO(data)
    if patch.read(6) != b"\xd6\xc3\xc4\x00\x05\x02":
        raise ValueError("unexpected VCDIFF header")
    patch.seek(number(patch), 1)
    decoders = [lzma.LZMADecompressor() for _ in range(3)]
    table = code_table()
    literals = bytearray()
    records = bytearray()
    total = 0
    while flags := patch.read(1):
        if flags[0] not in (4, 5):
            raise ValueError("unsupported window")
        size, base = (number(patch), number(patch)) if flags[0] & 1 else (0, 0)
        number(patch)  # delta length
        target = number(patch)
        compressed = patch.read(1)[0]
        lengths = [number(patch) for _ in range(3)]
        patch.read(4)  # target Adler-32
        sections = []
        for i, length in enumerate(lengths):
            section = io.BytesIO(patch.read(length))
            if compressed & (1 << i):
                expected = number(section)
                raw = decoders[i].decompress(section.read())
                if len(raw) != expected:
                    raise ValueError("incomplete XZ section")
                section = io.BytesIO(raw)
            sections.append(section)
        data_in, instructions, addresses = sections
        near, same, slot = [0]*4, [0]*768, 0
        starts, refs = [], []
        pos = 0

        def emit(ref, count):
            nonlocal pos
            if not starts or refs[-1] + pos - starts[-1] != ref:
                starts.append(pos)
                refs.append(ref)
            pos += count

        for code in iter(lambda: instructions.read(1), b""):
            for mode, length in table[code[0]]:
                n = length or number(instructions)
                if mode < 0:
                    emit(LITERAL + len(literals), n)
                    literals.extend(data_in.read(n) if mode == -1 else data_in.read(1)*n)
                    continue
                if mode >= 6:
                    addr = same[(mode-6)*256 + addresses.read(1)[0]]
                else:
                    addr = number(addresses)
                    if mode == 1:
                        addr = size + pos - addr
                    elif mode >= 2:
                        addr += near[mode-2]
                near[slot] = same[addr % 768] = addr
                slot = (slot + 1) % 4
                if addr < size:
                    emit(base + addr, n)
                    continue
                # Flatten references to prior output, including overlapping copies.
                src = addr - size
                while n:
                    j = bisect_right(starts, src) - 1
                    end = starts[j+1] if j+1 < len(starts) else pos
                    chunk = min(n, end - src)
                    if j < 0 or chunk <= 0:
                        raise ValueError("invalid reference")
                    emit(refs[j] + src - starts[j], chunk)
                    src += chunk
                    n -= chunk
        if pos != target:
            raise ValueError("incomplete window")
        for start, ref in zip(starts, refs):
            records.extend(struct.pack("<II", total + start, ref))
        total += target
    output.write(struct.pack("<4sII", b"ACU1", total, len(records)//8))
    output.write(records)
    output.write(literals)


def install(path, folder):
    if path.stat().st_size > 32*1024*1024:
        raise ValueError("expected a patch file")
    data = path.read_bytes()
    name = PATCHES.get(hashlib.sha256(data).hexdigest())
    if not name:
        raise ValueError("unknown Undub patch")
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        ready = Path(temp) / (name + ".acu")
        with ready.open("wb") as out:
            index(data, out)
        ready.replace(folder / ready.name)


if __name__ == "__main__":
    install(Path(sys.argv[1]), Path(sys.argv[2]))
