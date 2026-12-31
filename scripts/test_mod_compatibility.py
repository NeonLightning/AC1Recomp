#!/usr/bin/env python3
"""Verify the original published mods against today's installer, launcher and hooks."""
import argparse
import hashlib
import os
from pathlib import Path
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory
import tomllib
import zipfile

import gamebanana

ROOT = Path(__file__).resolve().parents[1]
# Frozen release asset SHA-256, package ID and feature ID. Do not regenerate
# from the current examples. Add subsequent releases as separate fixtures.
RELEASE_042 = {
    "HangarClock-1.0.0.zip": (
        "3ea01e16efb6e9d737e9f4fd98a4ae7119baa12b281a485845c72f1e1cfa8115",
        "ac1.hangar-clock", "clock"),
    "Solstice-1.0.0.zip": (
        "804dcb742a72e14748f1ac7046c42682f02008643fa5e826300d20084fa6bef9",
        "example.solstice", "player-head"),
    "SolsticeArms-1.0.0.zip": (
        "fb0515b7f8764fadcc250cba2b6829106a24ba1c4ab5543a0638918616ba67e1",
        "example.solstice-arms", "solstice-arms"),
    "SolsticeBackLeft-1.0.0.zip": (
        "3b6c278f36da8feca81f9a4bc893fd78d89a06b1ce6ae3286fcf07edfa2abc5c",
        "example.solstice-back-left", "solstice-back-left"),
    "SolsticeBackRight-1.0.0.zip": (
        "a4d336e28a5aed2dd2e050f99e21b00f6379863ac4df90676adb6a094aeb1d64",
        "example.solstice-back-right", "solstice-back-right"),
    "SolsticeBlade-1.0.0.zip": (
        "05c1d7923362ec2c6a318fff6034a1c47b14a7cdbb74ce3361471ecd43a6118e",
        "example.solstice-blade", "solstice-blade"),
    "SolsticeBoosters-1.0.0.zip": (
        "11e967a1174e6d065aded13fa675640799e3b0063ad039eaae6d3d336bb5a02f",
        "example.solstice-boosters", "solstice-boosters"),
    "SolsticeCore-1.0.0.zip": (
        "a1c2a4bb2e0a5e46f0f8fc84b0f5ce736edb63919cd037d49ea1996027fb2ea5",
        "example.solstice-core", "solstice-core"),
    "SolsticeLegs-1.0.0.zip": (
        "32b6e071d040c547e2b3ae88a264500c8a1fc05b360b378b1ca3fc5ce57a13db",
        "example.solstice-legs", "solstice-legs"),
    "SolsticeRifle-1.0.0.zip": (
        "3eeea61c69778afbc88891c7797f718f1ee680f2a8590c11f3b9eb950635de02",
        "example.solstice-rifle", "solstice-rifle"),
    "SolsticeWeaponArms-1.0.0.zip": (
        "907c2ccdcad7ec86dbd45ff4626434a7d5764aadc3bf6db030d30e73f9a906e5",
        "example.solstice-weapon-arms", "solstice-weapon-arms"),
}
TITLES = ("SCUS-94182", "SLUS-00670", "SLUS-01030")


def require(value, message):
    if not value:
        raise RuntimeError(message)


def fixture(folder, name, digest):
    sources = [folder] if folder else [ROOT / ".cache/mod-compat/0.4.2", ROOT / "dist/mods"]
    for source in sources:
        candidate = source / name
        if candidate.is_file():
            with candidate.open("rb") as stream:
                require(hashlib.file_digest(stream, "sha256").hexdigest() == digest, f"Changed archive {candidate}")
            return candidate
    raise FileNotFoundError(f"Missing {name}. Get the original from the 0.4.2 release and pass --archives.")


def run(root, archives):
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    compiler += ["-std=c++17", "-I.", "-Ilauncher", "-Ipsxrecomp/runtime/include",
                 "-Ipsxrecomp/recompiler/include", "-Irecomp-ui/src", "-Irecomp-ui/src/common",
                 "-Ipsxrecomp/runtime/third_party/json11", "-DAC1_MODEL_MODS=1"]
    codec = "psxrecomp/runtime/third_party/json11/json11.cpp"

    def build(target, *sources):
        binary = root / target
        subprocess.run([*compiler, *sources, "-o", binary], cwd=ROOT, check=True)
        return binary

    settings = build("compat", "scripts/test_mod_compatibility.cpp", "launcher/mod_settings.cpp",
                     "launcher/hud_mod_loader.cpp")
    ids = [f"{package}/{feature}" for _, package, feature in RELEASE_042.values()]
    for serial in TITLES:
        for layout in ("flat", "versioned"):
            profile = root / serial / layout
            installed = profile / "mods/installed"
            for index, (name, (_, package, feature)) in enumerate(RELEASE_042.items()):
                archive = archives[name]
                with archive.open("rb") as source:
                    gamebanana.install(source, installed, serial)
                base = installed / package
                if layout == "flat":
                    target = installed / f"Store folder {index}"
                    base.rename(target)
                else:
                    target = base / "1.0.0"
                    staging = profile / "stage"
                    base.rename(staging)
                    base.mkdir()
                    staging.rename(target)
                with zipfile.ZipFile(archive) as zipped:
                    expected = {p.filename: zipped.read(p) for p in zipped.infolist() if not p.is_dir()}
                actual = {p.relative_to(target).as_posix(): p.read_bytes() for p in target.rglob("*") if p.is_file()}
                require(actual == expected, f"Modified payload for {package}")
                manifest = tomllib.loads(actual["manifest.toml"].decode())
                require(manifest["id"] == package and manifest["feature"][0]["id"] == feature, name)
                try:
                    with archive.open("rb") as source:
                        gamebanana.install(source, installed, serial)
                except gamebanana.Problem as error:
                    require("Already installed" in str(error), str(error))
                else:
                    raise RuntimeError(f"Duplicate accepted for {package} in {layout}")
                if serial == TITLES[0] and layout == "flat" and package.startswith("example."):
                    shutil.copytree(target, root / "archive-models" / package.split(".", 1)[1])
            subprocess.run([settings, profile, serial, *ids], check=True,
                           env={**os.environ, "AC1_UI_DIR": str(profile)})
            print(f"{serial} {layout} verified import, preferences and HUD output for {len(ids)} packages.")
    models = root / "archive-models"
    meshes = sorted(models.glob("*/*.glb"))
    require(len(meshes) == 41, f"Expected 41 archived GLB files, found {len(meshes)}")
    glb = build("glb", "scripts/test_model_glb.cpp", codec)
    subprocess.run([glb, "--examples", *meshes], check=True)
    head = build("head", "scripts/test_model_head.cpp", "launcher/model_mod_loader.cpp", codec)
    subprocess.run([head, models / "solstice"], check=True)
    print(f"Verified {len(ids)} released mods and {len(meshes)} meshes from the original archives.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archives", type=Path, help="Directory with unmodified 0.4.2 mod ZIPs")
    args = parser.parse_args()
    zips = {name: fixture(args.archives, name, digest) for name, (digest, _, _) in RELEASE_042.items()}
    with TemporaryDirectory() as temporary:
        run(Path(temporary).resolve(), zips)
