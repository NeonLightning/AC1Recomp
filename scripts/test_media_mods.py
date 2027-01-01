#!/usr/bin/env python3
"""Check the two real AC media activation hooks with synthetic, offline packages."""
import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def compile_driver(path):
    rt = ROOT / "psxrecomp/runtime"
    cmd = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run([*cmd, "-std=c++17", "-Wall", "-Wextra", "-I" + str(rt / "include"),
                    "-I" + str(ROOT / "psxrecomp/recompiler/include"),
                    ROOT / "scripts/test_media_mods.cpp", ROOT / "launcher/media_mod_loader.cpp",
                    rt / "third_party/json11/json11.cpp", "-o", path], check=True)


def query(driver, disc, mods, sectors, **options):
    env = {k: v for k, v in os.environ.items() if k not in ("AC1_RL_MOVIES", "AC1_RL_TEXTURES")}
    command = [driver, disc, *(kind + str(root) for kind, root in mods)]
    result = subprocess.run(command, check=True, text=True, capture_output=True,
                            input=" ".join(map(str, sectors)), env={**env, **options})
    movies, textures = {}, []
    for line in result.stdout.splitlines():
        if line.startswith("texture "):
            textures.append(Path(line[8:]))
        else:
            lba, fmt, filename = line.split(" ", 2)
            movies[int(lba)] = (int(fmt), Path(filename))
    return movies, textures


def run(driver, tmp):
    first, second = "armored-core-1.0", "armored-core-1.1"
    base, addon, exact = (tmp / name for name in ("GameBanana 42", "alt/1.0.0", "exact"))
    for folder in (base, addon, exact):
        (folder / "fmv").mkdir(parents=True)
        (folder / "textures" / first).mkdir(parents=True)
    intro = base / "fmv/157932.mp4"
    credits = addon / "fmv/192620.webm"
    shifted = exact / "fmv/158787.mp4"
    for movie in (intro, credits, shifted):
        movie.touch()

    def table(folder, slots):
        (folder / "fmv.json").write_text(json.dumps({"format": 1, "movies": slots}))

    table(base, {first: {"157932": intro.name}, second: {"157932": intro.name}})
    table(addon, {second: {"192620": credits.name}})
    table(exact, {first: {"158787": shifted.name}})
    mods = [("M", base), ("M", addon), ("T", base), ("T", addon)]
    sectors = [157932, 158787, 192620, 193475, 900]
    a = {157932: (1, intro), 158787: (1, intro)}
    b = {**a, 192620: (2, credits), 193475: (2, credits)}
    images = [root / "textures" / first for root in (base, addon)]
    assert query(driver, first, mods, sectors) == (a, images)
    assert query(driver, second, mods[::-1], sectors) == (b, [])
    assert query(driver, second, [("M", base)], sectors) == (a, [])
    assert query(driver, first, mods + [("M", exact)], sectors)[0][158787] == (1, shifted)
    # The higher-ranked supplier owns each sector independently, including
    # shifted US 1.1 Undub lookups. The exact shifted sector still wins.
    (addon / "fmv/321.webm").touch()
    table(addon, {second: {"192620": credits.name, "157932": "321.webm"}})
    preferred = addon / "fmv/321.webm"
    for pair in ([("M@3@", addon), ("M@1@", base)], [("M@1@", base), ("M@3@", addon)]):
        result, _ = query(driver, second, pair, sectors)
        assert result == {**b, 157932: (2, preferred), 158787: (2, preferred)}
    assert query(driver, second, [("M", base), ("M", addon)], sectors) == (b, [])
    assert query(driver, first, [("T@2@", base), ("T@3@", addon)], sectors) == ({}, images[::-1])
    assert query(driver, first, [("M@1@", base), ("M@1@", base)], sectors) == ({}, [])
    assert query(driver, first, [("T@1@", base)] + [("T@" + str(i) + "@", addon)
                 for i in range(2, 66)], sectors) == ({}, [images[1]] * 64)
    table(addon, {second: {"192620": credits.name}})
    assert query(driver, first, mods, sectors, AC1_RL_MOVIES="off") == ({}, images)
    assert query(driver, first, mods, sectors, AC1_RL_TEXTURES="off") == (a, [])
    assert query(driver, first, [("B", base)], sectors) == ({}, [])
    for other in ("project-phantasma", "master-of-arena"):
        assert query(driver, other, mods, sectors) == ({}, [])
    for invalid in (b"{}", b"[]" + b" " * 65536, b"not JSON", b'{"format":1}\x00'):
        (base / "fmv.json").write_bytes(invalid)
        assert query(driver, first, mods, sectors) == ({}, images)
    for name in ("../157932.mp4", "/157932.mp4", "missing.mp4", "999.mp4", "10.exe"):
        table(base, {first: {"157932": name}})
        assert query(driver, first, mods, sectors) == ({}, images)
    if os.name != "nt":
        (base / "fmv/999.mp4").symlink_to(intro)
        assert query(driver, first, mods, sectors) == ({}, images)
        table(base, {first: {"157932": "999.mp4"}})
        assert query(driver, first, mods, sectors) == ({}, images)
    print("Passed disc selection, add-ons, global order, duplicates, managed switches, fallback and session reset.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", type=Path, help="Keep the compiled driver at this path for local checks.")
    args = parser.parse_args()
    with TemporaryDirectory() as folder:
        temp = Path(folder)
        binary = (args.driver or temp / "media-test").resolve()
        compile_driver(binary)
        run(binary, temp)
