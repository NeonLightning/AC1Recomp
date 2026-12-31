"""Reduce a staged x64 release before computing SDK and cache hashes."""
import filecmp
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def strip_binary(path, windows):
    # Never change Unity binaries, patched Python ELF files or developer builds.
    if path.is_symlink() or not path.is_file():
        raise ValueError(f"Expected a staged binary: {path}")
    tool = "x86_64-w64-mingw32-strip" if windows and os.name != "nt" else "strip"
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        output = Path(tmp) / "stripped"
        subprocess.run([tool, "--strip-unneeded", "-o", output, path], check=True)
        # Clang has multiple hard-linked driver names. Preserve their inode.
        if output.stat().st_size < path.stat().st_size:
            shutil.copyfile(output, path)


def compact_runtime(root, windows):
    ext = ".exe" if windows else ""
    for name in ("AC1", "ArmoredCoreMasterOfArena", "ArmoredCoreProjectPhantasma",
                 "ArmoredCoreLauncher"):
        strip_binary(root / (name + ext), windows)
    for directory in ("overlay_toolchain", "psxrecomp/recompiler/build"):
        for tool in ("psxrecomp-game", "psxrecomp-bios"):
            strip_binary(root / directory / (tool + ext), windows)
    if windows:
        strip_binary(root / "unity-player/AC1Frontend.dll", True)


def compact_toolchain(root, windows):
    spec = json.loads((root / "retcomm-toolchain.json").read_text())
    target = "windows-x64" if windows else "linux-x64"
    if (spec.get("id"), spec.get("os"), spec.get("version")) != ("cmake-clang-v1", target, "1.0.14"):
        raise ValueError("Review compact packaging for the new RetComM layout")
    if windows:
        # The pinned Windows pack includes cross-target sysroots and Linux
        # runtimes. Only x86_64-w64-mingw32 is used by setup and overlays.
        for arch in ("i686", "armv7", "arm64ec", "aarch64"):
            shutil.rmtree(root / (arch + "-w64-mingw32"))
        resources = root / "lib/clang/22/lib"
        shutil.rmtree(resources / "linux")
        runtime_keep = {"libclang_rt.builtins-x86_64.a",
                        "libclang_rt.profile-x86_64.a"}
        for lib in (resources / "windows").glob("*.a"):
            if lib.name not in runtime_keep:
                lib.unlink()
        for pattern in ("lldb*.exe", "liblldb.dll", "clangd.exe", "clang-tidy.exe",
                        "llvm-cov.exe", "llvm-pdbutil.exe", "llvm-objdump.exe",
                        "llvm-readelf.exe", "llvm-readobj.exe", "widl.exe",
                        "*-w64-mingw32-widl.exe", "*-w64-mingw32uwp-widl.exe",
                        "libclang_rt.asan_dynamic-*.dll"):
            for path in (root / "bin").glob(pattern):
                path.unlink()
        # The offline interpreter uses the standard library, never pip or Tk.
        for path in (root / "python/Lib/site-packages").glob("pip*"):
            shutil.rmtree(path)
        shutil.rmtree(root / "python/Lib/ensurepip")
        for path in (root / "python/Lib").rglob("__pycache__"):
            shutil.rmtree(path)
        shutil.rmtree(root / "python/tcl", ignore_errors=True)
        shutil.rmtree(root / "python/Lib/tkinter", ignore_errors=True)
        for path in (root / "python/DLLs").glob("_tkinter*.pyd"):
            path.unlink()
    else:
        for name in ("clang", "ld.lld", "llvm-nm", "llvm-ar", "llvm-objcopy"):
            strip_binary(root / "bin" / name, False)
        (root / "lib/clang/22/lib/x86_64-unknown-linux-gnu/libflang_rt.runtime.a").unlink()
        lib = root / "python/lib/libpython3.12.so.1.0"
        alias = lib.with_name("libpython3.12.so")
        if not alias.is_symlink() and not alias.samefile(lib) and filecmp.cmp(lib, alias, shallow=False):
            alias.unlink()
            alias.hardlink_to(lib)


if __name__ == "__main__":
    platform, path = sys.argv[1:]
    if platform not in ("linux", "windows"):
        raise ValueError(platform)
    compact_toolchain(Path(path), platform == "windows")
