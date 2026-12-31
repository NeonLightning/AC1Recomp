"""Check Master opening and Extra Arena poll timing with synthetic words. Run from any working directory."""
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / "psxrecomp/runtime"
HEADER = RUNTIME / "src/ac_moa_boot_wait.h"
FIXTURE = Path(__file__).with_suffix(".c").resolve()


def sample(first, words):
    value = 2166136261
    for i in range(words):
        value = ((value ^ (0 if i else first)) * 16777619) & 0xffffffff
    return f"0x{value:08x}u"


def main():
    cc = os.environ.get("CC", "cc")
    cmd = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
           "-I", RUNTIME / "include", FIXTURE]
    subprocess.run([*cmd, "-I", HEADER.parent, "-fsyntax-only"], check=True)
    source = HEADER.read_text()
    # Test the original control flow. The stub bank has four toy markers.
    for index, (tag, length) in enumerate(
            (("9053ba03", 5), ("c3cd2652", 22), ("414b602e", 8), ("bfca34b1", 5)), 1):
        marker = f"0x{tag}u"
        if source.count(marker) != (2 if index in (2, 3) else 1):
            raise ValueError(f"Review changed opening poll fingerprint {tag}")
        source = source.replace(marker, sample(index, length))
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp)
        (path / HEADER.name).write_text(source)
        binary = path / "check"
        subprocess.run([*cmd, "-I", path, "-I", HEADER.parent, "-o", binary], check=True)
        subprocess.run([binary], check=True)


if __name__ == "__main__":
    main()
