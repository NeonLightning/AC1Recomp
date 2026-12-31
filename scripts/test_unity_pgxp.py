"""Test the staged AC1-only PGXP optimization without a game or graphics driver."""
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PSX = ROOT / "psxrecomp"
sys.path.insert(0, str(ROOT / "unity"))
from prepare import stage_ac1_pgxp

# The AC1 adaptation of 86e8c3989 is an input to AC1's execution ID.
# Review the ID and the offline save tests before approving a new hash.
AC1_SOURCE = "ffa1c655b96aa50af526460382217ce43807624311cab0f6856b17723ff21af1"

CHECK_HISTORY = r"""
extern "C" { int ac1_unity_quiet_writes = 1; }
#define main check_numeric_pgxp
#include "test_pgxp.cpp"
#undef main

int main() {
    if (check_numeric_pgxp()) return 1;
    PGXPTriRecord record{};
    pgxp_note_triangle_detail(&record);
    const PGXPStoreRecord *stores;
    const PGXPTriRecord *triangles;
    const PGXPWordMiss *misses;
    uint32_t capacity;
    const uint64_t writes = pgxp_store_ring(&stores, &capacity);
    const uint64_t tris = pgxp_tri_ring(&triangles, &capacity);
    const uint64_t misses_seen = pgxp_word_miss_ring(&misses, &capacity);
#if defined(PSX_NO_DEBUG_TOOLS) && defined(TEST_AC1_QUIET_PGXP)
    CHECK(writes == 0);
    CHECK(tris == 0);
    CHECK(misses_seen == 0);
    // A trace can be requested between frames, even in this fork's release.
    ac1_unity_quiet_writes = 0;
    pgxp_set_enabled(1);
    produce_at(ADDR_A);
    pgxp_note_triangle_detail(&record);
    CHECK(pgxp_store_ring(&stores, &capacity) > 0);
    CHECK(pgxp_tri_ring(&triangles, &capacity) == 1);
    ac1_unity_quiet_writes = 1;
    const auto before = pgxp_store_ring(&stores, &capacity);
    produce_at(ADDR_A);
    pgxp_note_triangle_detail(&record);
    CHECK(pgxp_store_ring(&stores, &capacity) == before);
    CHECK(pgxp_tri_ring(&triangles, &capacity) == 1);
#else
    CHECK(stores && writes > 0);
    CHECK(triangles && tris > 0);
    CHECK(misses && misses_seen > 0);
#endif
    return g_failures != 0;
}
"""


def stage(root):
    psx = root / "psxrecomp"
    for name in ("runtime/src/pgxp.cpp", "runtime/src/gpu.c", "runtime/runtime.cmake",
                 "cmake/psx_execution_profile.cmake"):
        path = psx / name
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(PSX / name, path)
    stage_ac1_pgxp(root)
    src = psx / "runtime/src"
    if (src / "pgxp.cpp").read_bytes() != (PSX / "runtime/src/pgxp.cpp").read_bytes():
        raise RuntimeError("The shared PGXP source changed")
    if sha256((src / "ac1_pgxp.cpp").read_bytes()).hexdigest() != AC1_SOURCE:
        raise RuntimeError("Review the AC1 PGXP execution and save IDs")
    if sha256((src / "opening/pgxp.cpp").read_bytes()).hexdigest() != (
            "7878093845861f550d524dc3f04f4bd5212f8661fb9f63df5d22e6e193ec0e3a"):
        raise RuntimeError("Review the opening-window PGXP execution and save IDs")
    return src


def main():
    runtime = PSX / "runtime"
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        src = stage(work)
        source = work / "check.cpp"
        source.write_text(CHECK_HISTORY)
        base = ["-O2", "-DPSX_PGXP=1", "-I", runtime / "include"]
        ram = work / "ram.o"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", *base,
                        "-c", runtime / "src/psx_ram_geometry.c", "-o", ram], check=True)
        for name, flags in (("pgxp.cpp", ["-DPSX_NO_DEBUG_TOOLS"]),
                            ("ac1_pgxp.cpp", []),
                            ("opening/pgxp.cpp", []),
                            ("opening/pgxp.cpp", ["-DPSX_NO_DEBUG_TOOLS", "-DTEST_AC1_QUIET_PGXP"]),
                            ("ac1_pgxp.cpp", ["-DPSX_NO_DEBUG_TOOLS", "-DTEST_AC1_QUIET_PGXP"])):
            exe = work / "check"
            subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", *base, *flags,
                            "-I", runtime / "tests", source, src / name,
                            runtime / "tests/pgxp_test_mod_memory.cpp", ram, "-o", exe], check=True)
            subprocess.run([exe], check=True)
    print("PGXP numeric results, debug history and release isolation passed")


if __name__ == "__main__":
    main()
