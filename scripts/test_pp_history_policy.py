"""Check Project Phantasma history selection without a disc, build or renderer."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
TARGET = "psx-project-phantasma"


def selection():
    source = (ROOT / "CMakeLists.txt").read_text()
    start = source.index("psxrecomp_add_game_runtime(" + TARGET + "\n")
    start = source.index("\n)\n", start) + 3
    return source[start:source.index("\npsxrecomp_add_game_runtime(", start)]


# Compile definitions on the real target distinguish a generated player from
# an automatically selected setup host. Both carry PSX_HAS_GAME_CODEGEN.
FIXTURE = r"""
cmake_minimum_required(VERSION 3.20)
project(PhantasmaHistory LANGUAGES NONE)
add_library(psx-project-phantasma OBJECT empty.txt)
add_library(control OBJECT empty.txt)
function(check platform config force generated release_tools cosim)
    set(CMAKE_SYSTEM_NAME "${platform}")
    set(CMAKE_BUILD_TYPE "${config}")
    set(PSXRECOMP_FORCE_SETUP_HOST "${force}")
    set(defs PSX_HAS_GAME_CODEGEN=1)
    if(generated)
        list(APPEND defs PSX_HAS_GAME_DISPATCH=1)
    else()
        list(APPEND defs PSX_GAME_SETUP_HOST=1)
    endif()
    if(release_tools OR cosim)
        list(APPEND defs PSX_NO_DEBUG_TOOLS=1)
    endif()
    if(cosim)
        list(APPEND defs PSX_COSIM=1)
    endif()
    set_property(TARGET psx-project-phantasma PROPERTY COMPILE_DEFINITIONS "${defs}")
    @REAL_POLICY@
    set(expected "${defs}")
    if(platform STREQUAL "Linux" AND config STREQUAL "Release" AND NOT force
       AND generated AND release_tools AND NOT cosim)
        list(APPEND expected PSX_QUIET_DISPLAY_HISTORY=1)
    endif()
    get_target_property(actual psx-project-phantasma COMPILE_DEFINITIONS)
    get_target_property(public psx-project-phantasma INTERFACE_COMPILE_DEFINITIONS)
    get_target_property(other control COMPILE_DEFINITIONS)
    if(NOT actual STREQUAL expected OR public OR other)
        message(FATAL_ERROR "Wrong history policy for ${ARGV}. Got ${actual}, expected ${expected}")
    endif()
endfunction()
foreach(platform Linux Windows Darwin)
    foreach(config Release Debug RelWithDebInfo)
        foreach(force ON OFF)
            foreach(generated ON OFF)
                foreach(release_tools ON OFF)
                    foreach(cosim ON OFF)
                        check("${platform}" "${config}" ${force} ${generated} ${release_tools} ${cosim})
                    endforeach()
                endforeach()
            endforeach()
        endforeach()
    endforeach()
endforeach()
"""


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "empty.txt").touch()
        (root / "CMakeLists.txt").write_text(FIXTURE.replace("@REAL_POLICY@", selection()))
        subprocess.run(["cmake", "-S", str(root), "-B", str(root / "build")], check=True)
    print("Project Phantasma history policy passed 144 CMake configurations")


if __name__ == "__main__":
    main()
