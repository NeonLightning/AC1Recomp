#!/usr/bin/env python3
import importlib.util
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cli_path = root / "psxrecomp" / "psxrecomp_cli.py"
spec = importlib.util.spec_from_file_location("psxrecomp_cli", cli_path)
module = importlib.util.module_from_spec(spec)
assert spec.loader is not None
spec.loader.exec_module(module)

class Progress:
    def log(self, message):
        print(message)

if len(sys.argv) != 2:
    raise SystemExit(f"usage: {sys.argv[0]} <output-directory>")
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
toolchain = module.stage_overlay_toolchain_for_product(root, out, Progress())
if not toolchain:
    raise SystemExit("Failed to stage the native overlay compiler")
expected = out / "psxrecomp_codegen_include" / "overlay_codegen_hash.h"
actual = Path(toolchain) / "include" / "overlay_codegen_hash.h"
if expected.is_file() and expected.read_bytes() != actual.read_bytes():
    raise SystemExit("Overlay compiler and runtime codegen headers differ")

if sys.platform.startswith("linux"):
    from linux_overlay_sdk import stage_sdk
    stage_sdk(Path(toolchain))
    print("Local overlay compiler staged at clang-sdk/bin/clang")
