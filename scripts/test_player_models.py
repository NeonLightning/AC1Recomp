"""Compile and exercise the packaged model hooks on synthetic input and the original sample meshes.

Run with Python 3.11+ and a C++17 host compiler. No game, graphics device or network is required.
"""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory
import tomllib

from setup_release import EXAMPLE_FILES, ROOT


def require(condition, message):
    if not condition:
        raise ValueError(message)


def models():
    ids = set()
    files = {}
    for name, names in EXAMPLE_FILES.items():
        if name == "hangar-clock":
            continue
        base = ROOT / "examples" / name
        package = tomllib.loads((base / "manifest.toml").read_text(encoding="utf-8"))
        require(package["id"] not in ids, f"Duplicate package {name}")
        ids.add(package["id"])
        require(package["save_compatibility"] == "shared", name)
        require({t["game_id"] for t in package["target"]} == {"SCUS-94182", "SLUS-00670", "SLUS-01030"}, name)
        feature, = package["feature"]
        plugin, = package["plugin"]
        hook = "ac.model.head.v1" if name == "solstice" else "ac.model.parts.v1"
        require(plugin["id"] == hook and plugin["feature"] == feature["id"], name)
        require(feature["default_enabled"] and plugin["netplay"] == "host_only", name)
        require("For AC1Recomp by NeonLightning" in (base / "README.txt").read_text(encoding="utf-8"), name)
        require({p.name for p in base.iterdir()} == {*names, "manifest.toml", "README.txt"}, name)
        for filename in names:
            require(filename not in files and not (base / filename).is_symlink(), filename)
            files[filename] = base / filename
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true", help="Enable address and undefined behavior checks")
    args = parser.parse_args()
    meshes = models()
    json = Path("psxrecomp/runtime/third_party/json11")
    cxx = shlex.split(os.environ.get("CXX", "c++"))
    cxx += ["-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-DAC1_MODEL_MODS=1", "-I.", "-Ilauncher",
            "-Ipsxrecomp/runtime/include", "-Ipsxrecomp/recompiler/include", "-Irecomp-ui/src",
            "-Irecomp-ui/src/common", "-I" + str(json)]
    if args.sanitize:
        cxx += ["-g", "-fno-omit-frame-pointer", "-fsanitize=address,undefined"]
    with TemporaryDirectory() as tmp:
        def run(*argv):
            subprocess.run(argv, cwd=ROOT, check=True)

        def build(name, *sources):
            dest = Path(tmp) / name
            run(*cxx, "scripts/test_model_" + name + ".cpp", *sources, "-o", dest)
            return dest

        run(build("parts"))
        run(build("fx"))
        run(build("albedo", json / "json11.cpp"), Path(tmp) / "sidecars")
        codec = build("glb", json / "json11.cpp")
        run(codec, meshes["head.glb"])
        run(codec, "--examples", *meshes.values())
        run(build("head", "launcher/model_mod_loader.cpp", json / "json11.cpp"), meshes["head.glb"].parent)
    print(f"Passed all model tests for {len(meshes)} meshes in {len(EXAMPLE_FILES)-1} packages.")


if __name__ == "__main__":
    main()
