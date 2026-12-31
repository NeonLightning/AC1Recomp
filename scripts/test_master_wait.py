"""Check Master of Arena wait boundaries without a game, BIOS or graphics driver."""
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "games/master-of-arena/master_wait.h"
FIXTURE = Path(__file__).with_suffix(".c").resolve()


def synthetic_tag(first_word, count):
    """Fingerprint a synthetic first word followed by zeroes."""
    value = 2166136261
    for i in range(count):
        value = ((value ^ (first_word if i == 0 else 0)) * 16777619) & 0xFFFFFFFF
    return f"0x{value:08X}u"


def main():
    cc = os.environ.get("CC", "cc")
    cmd = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
           "-I", ROOT / "psxrecomp/runtime/include", FIXTURE]
    # First compile the unchanged file. Then substitute only the expected
    # fingerprints in a temporary copy, so no disc bytes enter this fixture.
    subprocess.run([*cmd, "-I", HEADER.parent, "-fsyntax-only"], check=True)
    source = HEADER.read_text()
    expected = (("3F185940", 15), ("81928BE2", 15), ("6A76B113", 16), ("FB7A2D33", 14))
    for i, (tag, count) in enumerate(expected, 1):
        marker = f"0x{tag}u"
        if source.count(marker) != 1:
            raise ValueError(f"Review changed Master fingerprint {tag}")
        source = source.replace(marker, synthetic_tag(i, count))
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp)
        (path / HEADER.name).write_text(source)
        binary = path / "check"
        subprocess.run([*cmd, "-I", path, "-o", binary], check=True)
        for value in (None, "on", "off", "unknown"):
            env = os.environ.copy()
            env.pop("AC1_MOA_WAIT", None)
            if value is not None:
                env["AC1_MOA_WAIT"] = value
            expected_mode = "enabled" if value in (None, "on") else "disabled"
            subprocess.run([binary, expected_mode], env=env, check=True)


if __name__ == "__main__":
    main()
