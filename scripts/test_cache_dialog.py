"""Exercise the native cache-status transition writer without a game or Unity."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
text = (ROOT / "unity/Bridge/performance.inc").read_text(encoding="utf-8")
start = text.index("static void unity_cache_status_sample(")
end = text.index("\nstatic void unity_perf_sample()", start)
function = text[start:end]

with tempfile.TemporaryDirectory(prefix="ac1-cache-dialog-") as tmp:
    root = Path(tmp)
    source = root / "test.cpp"
    source.write_text(r'''#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
static int busy;
static int work;
static int built;
int autocompile_has_work(void) { return work; }
static int exit_code;
static int result_seen = 1;
int autocompile_busy(void) { return busy; }
int autocompile_status_json(char* out, int cap) {
    return std::snprintf(out, cap, "{\"last_exit\":%d,\"shard_fail\":%d,\"shard_ok\":%d,\"shard_result_seen\":%d}",
                         exit_code, exit_code != 0, built, result_seen);
}
''' + function + r'''
static void expect(const std::string& path, const char* expected) {
    char data[64] = {};
    if (auto* file = std::fopen(path.c_str(), "r")) {
        std::fgets(data, sizeof(data), file);
        std::fclose(file);
    }
    if (std::strcmp(data, expected)) {
        std::fprintf(stderr, "expected %s, got %s\n", expected, data);
        std::exit(1);
    }
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    setenv("AC1_UI_DIR", argv[1], 1);
    const std::string path = std::string(argv[1]) + "/cache";
    unity_cache_status_sample();
    expect(path, "");
    busy = 1;
    unity_cache_status_sample();
    expect(path, "");
    busy = 0;
    unity_cache_status_sample();
    expect(path, "");
    busy = 1;
    unity_cache_status_sample();
    expect(path, "");
    work = built = 1;
    // Mapped work belongs only to the dedicated loading screen.
    unity_cache_status_sample(true);
    expect(path, "");
    // Simulate an unavailable UI folder and retry without a busy transition.
    setenv("AC1_UI_DIR", (path + "/absent").c_str(), 1);
    unity_cache_status_sample();
    setenv("AC1_UI_DIR", argv[1], 1);
    unity_cache_status_sample();
    expect(path, "building\n");
    busy = 0;
    unity_cache_status_sample();
    expect(path, "ready\n");
    work = built = 0;
    busy = 1;
    unity_cache_status_sample();
    busy = 0;
    unity_cache_status_sample();
    expect(path, "ready\n");
    work = 1;
    busy = 1;
    unity_cache_status_sample();
    expect(path, "building\n");
    busy = 0;
    exit_code = 1;
    unity_cache_status_sample();
    expect(path, "failed\n");
    busy = 1;
    unity_cache_status_sample();
    busy = 0;
    exit_code = 0;
    result_seen = 0;
    unity_cache_status_sample();
    expect(path, "unknown\n");
    std::puts("PASS: cache dialog idle/building/ready/failed/incomplete transitions");
}
''')
    exe = root / "test-cache-dialog"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", str(source),
                    "-o", str(exe)], check=True)
    subprocess.run([str(exe), str(root)], check=True)
