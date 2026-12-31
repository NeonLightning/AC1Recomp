#!/usr/bin/env python3
"""Structural guards for the [runtime] overlay_region_floor key and the bundled-toolchain gcc path.

- config_loader parses `overlay_region_floor` (hex string or integer) into the runtime config;
- main.cpp applies it before the PSX_OVERLAY_REGION_FLOOR env override, with the same kernel-window clamp;
- the bundled overlay_toolchain/ can drive gcc (not only tcc) when a gcc toolchain is on PATH.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOADER_H = (ROOT / "recompiler/src/config_loader.h").read_text(encoding="utf-8")
LOADER_CPP = (ROOT / "recompiler/src/config_loader.cpp").read_text(encoding="utf-8")
MAIN = (ROOT / "runtime/src/main.cpp").read_text(encoding="utf-8")

assert "has_overlay_region_floor" in LOADER_H and "overlay_region_floor" in LOADER_H
assert 'runtime.contains("overlay_region_floor")' in LOADER_CPP
assert 'parse_hex(v.as_string(), "runtime.overlay_region_floor")' in LOADER_CPP, "hex string form must be accepted"
# Raw integers must be validated at parse time (review on mstan/psxrecomp#242): a
# negative or >32-bit TOML integer must not wrap into a different address, and
# the value must name main RAM above the kernel window.
assert "raw < 0 || raw > 0xFFFFFFFFll" in LOADER_CPP, "integer form must reject wrap-around values"
assert "phys < 0x00010000u || phys >= 0x00800000u" in LOADER_CPP, "floor must be validated against the main-RAM decode window"
assert LOADER_CPP.count("overlay_region_floor out of range") == 2, "both rejections must fail loud"

cfg = MAIN.index("gc.runtime.has_overlay_region_floor")
env = MAIN.index('std::getenv("PSX_OVERLAY_REGION_FLOOR")')
assert cfg < env, "config key must be applied before the env override so env still wins"
window = MAIN[cfg:cfg + 300]
assert "0x00010000u" in window, "config floor must keep the kernel-window clamp"

assert "build_toolchain_cmd(\"gcc\")" in MAIN, "bundled toolchain must be able to drive gcc"
assert "build_toolchain_cmd(\"tcc\")" in MAIN
assert "(deferred_has_overlay_ac || tk_present)" in MAIN, "gcc availability must count the bundle"
assert 'std::getenv("PSX_OVERLAY_CACHE_DIR")' in MAIN, "stable AppImage cache root must reach the loader"
assert '" --out-dir " + cmd_quote(cache_dir)' in MAIN, "compiler and loader must share the selected cache"
assert '" --jobs 2"' in MAIN, "live overlay compilation must leave CPU headroom"
startup = MAIN.index("autocompile_configure(ac_cmd->c_str()")
# A worker launched by the short-lived initializer receives PDEATHSIG on
# Linux. The initializer selects work, then the game thread launches it.
start_flag = MAIN.index("prewarm_overlays = true;", startup)
join = MAIN.index("if (overlay_init_thread.joinable()) {", start_flag)
joined = MAIN.index("overlay_init_thread.join();", join)
launch = MAIN.index("if (prewarm_overlays)", joined)
request = MAIN.index("autocompile_request();", launch)
disc_check = MAIN.index("resolve_disc_for_runtime(", joined)
assert "bool prewarm_overlays = false;" in MAIN[:startup]
assert "if (!prepared && std::filesystem::is_regular_file(captures_path" in MAIN[startup:start_flag]
assert "std::filesystem::file_size(captures_path, captures_ec) > 2" in MAIN[startup:start_flag]
assert "autocompile_request();" not in MAIN[startup:launch], "prewarm must wait for the initializer"
assert MAIN[launch:request].strip() == "if (prewarm_overlays)" and request < disc_check
APPIMAGE = (ROOT.parent / "scripts/build_appimage.sh").read_text(encoding="utf-8")
assert 'export PSX_OVERLAY_CACHE_DIR="\\$TOOLS/overlays/cache"' in APPIMAGE
assert 'export PSX_OVERLAY_CAPTURE_ROOT="\\$TOOLS/overlays/captures"' in APPIMAGE
print("overlay cache policy + bundled-gcc guards: OK")
