"""Exercise the Unity image scan using synthetic files and a controlled clock."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "unity/Bridge/loading.inc"

HARNESS = r"""
#include <cassert>
#include <cstdio>
#include "ac_preload_boot.hpp"
static unsigned ac_preload_revision=10;
struct Shared { unsigned showing=1; };
static Shared view, *ac_io=&view;
static uint64_t ticks, step, openCost, releaseCost;
static bool busy, frozen, fail;
static unsigned opened, disposed;
static bool autocompile_busy() { return busy; }
static bool overlay_loader_load_frozen() { return frozen; }
static uint64_t SDL_GetTicks() { auto t=ticks; ticks+=step; return t; }
struct OverlayPreparedImage {};
static OverlayPreparedImage* overlay_loader_prepare_published(const char*) {
    ++opened;
    ticks+=openCost;
    return fail ? nullptr : new OverlayPreparedImage;
}
static void overlay_loader_discard_prepared(OverlayPreparedImage* p) {
    delete p;
    ++disposed;
    ticks+=releaseCost;
}

#include "images.inc"
namespace fs=std::filesystem;
static uint64_t visit(unsigned serial, unsigned request=0) {
    return (uint64_t(serial)<<32) | (uint64_t(request)<<22) | (1ull<<28);
}
int main() {
    AcPreload::MissionTable table;
    table.folder=fs::current_path();
    table.files[0]={"missing", "first", "second", "empty", "linked", "noindex", "last"};
    auto touch=[](const char* name) { std::ofstream(name) << "xx"; };
    for (const auto& name:{"first","second","last"}) {
        touch((std::string(name)+".so").c_str());
        touch((std::string(name)+".ranges").c_str());
    }
    std::ofstream("empty.so").close();
    touch("empty.ranges");
    fs::create_symlink("first.so","linked.so");
    touch("linked.ranges");
    touch("noindex.so");
    fs::create_symlink("first.ranges","noindex.ranges");
    assert(table.missing(0)==4);
    assert(!table.regularBytes("missing") && !table.regularBytes("."));
    assert(!table.regularBytes("empty.so") && !table.regularBytes("linked.so"));
    assert(!table.regularBytes("noindex.ranges") && table.regularBytes("first.ranges")==2);

    {
        UnityImages s;
        s.sample(table,0);
        s.sample(table,visit(2));
        for (unsigned bit=29;bit<=31;++bit) s.sample(table,visit(1)|(1ull<<bit));
        busy=true; s.sample(table,visit(1)); busy=false;
        frozen=true; s.sample(table,visit(1)); frozen=false;
        assert(!s.serial && !s.held && !s.next && !opened);
        step=1; // A failed lookup crosses the first clock boundary.
        s.sample(table,visit(1));
        assert(s.next==1 && !opened);
        step=0; openCost=19;
        s.sample(table,visit(1));
        assert(s.next==2 && s.held==1 && s.bytes==2);
        assert(s.peakMs==19 && s.peakOpening==19 && s.peakAttempts==1);
        assert(s.peakFirst==2 && s.peakLast==2);
        openCost=0;
        s.sample(table,visit(1));
        assert(s.next==6 && s.held==2 && opened==2);
        s.sample(table,visit(1));
        s.sample(table,visit(1));
        assert(s.next==7 && s.held==3 && opened==3 && !disposed);
        s.sample(table,0); // A canceled visit must not prepare or unload images.
        assert(s.held==3 && !disposed);
        view.showing=2;
        releaseCost=6; fail=true;
        s.sample(table,visit(2));
        assert(disposed==3 && s.releaseMs==18 && s.serial==2);
        assert(s.next==4 && !s.held && !s.bytes && s.peakAttempts==2);
        fail=false;
        s.bytes=UnityImages::limit-1;
        s.sample(table,visit(2));
        assert(s.next==7 && !s.held && opened==5);
        table.files[21]={"first"};
        table.revision=12;
        view.showing=3;
        s.sample(table,visit(3,21)); // Wrong disc.
        assert(s.serial==2);
        ac_preload_revision=12;
        s.sample(table,visit(3,21));
        assert(s.serial==3 && s.held==1 && opened==6);
    }
    assert(disposed==4);
    std::puts("Image scan gates, pairing, time slicing, limits and visit turnover passed.");
}
"""


def main():
    text = SOURCE.read_text()
    start = text.index("struct UnityImages {")
    stop = text.index("// Briefing and sortie share", start)
    with tempfile.TemporaryDirectory(prefix="ac-image-scan-") as name:
        tmp = Path(name)
        (tmp / "images.inc").write_text("#include <memory>\n" + text[start:stop])
        (tmp / "scan.cpp").write_text(HARNESS)
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-Wall",
                        "-Wextra", "-Werror", "-I", ROOT / "psxrecomp/runtime/src",
                        "scan.cpp", "-o", "scan"], cwd=tmp, check=True)
        subprocess.run([tmp / "scan"], cwd=tmp, check=True)


if __name__ == "__main__":
    main()
