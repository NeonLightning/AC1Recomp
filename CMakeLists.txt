cmake_minimum_required(VERSION 3.20)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp" CACHE PATH
    "Path to psxrecomp")
if(NOT EXISTS "${PSXRECOMP_ROOT}/runtime/runtime.cmake")
    message(FATAL_ERROR
        "PSXRecomp runtime is missing: ${PSXRECOMP_ROOT}/runtime/runtime.cmake\n"
        "This project expects the psxrecomp framework checkout at ${PSXRECOMP_ROOT}.\n"
        "Run: git submodule update --init --recursive\n"
        "If psxrecomp/ is not a submodule, set -DPSXRECOMP_ROOT=<path-to-psxrecomp>.")
endif()

project(AC1 LANGUAGES C CXX)

# Setup hosts and the generated players installed with them have a local
# compiler. Do not offer or fetch a separate toolchain from those binaries.
if(PSXRECOMP_FORCE_SETUP_HOST OR AC1_OFFLINE_SDK)
    set_property(SOURCE "${PSXRECOMP_ROOT}/host/psxrecomp_codegen_host.c"
        APPEND PROPERTY COMPILE_DEFINITIONS PSX_BUNDLED_TOOLCHAIN=1)
endif()

# Standalone Generate & rebuild uses these defaults. Keep it aligned with
# the managed release and scripts/build.sh while honoring explicit overrides.
option(PSX_NATIVE_STATIC_CALLS "Use validated native calls in enhanced builds" ON)
option(PSX_NATIVE_TAIL_CHAINS "Use guaranteed tail transfers when supported" ON)
# Leave the normal execution identity intact pending save and geometry checks.
option(AC1_PP_LAZY_PGXP "Trial reduced register copies in Linux ENHANCED Phantasma" OFF)
option(AC1_FMV_WINDOW "Opening and precision path for the three Linux game players" ON)

# Keep fetched dependency sources and their CMake build trees outside the
# disposable per-build directory. FETCHCONTENT_BASE_DIR can still be overridden.
if(NOT DEFINED FETCHCONTENT_BASE_DIR OR FETCHCONTENT_BASE_DIR STREQUAL "" OR
    FETCHCONTENT_BASE_DIR STREQUAL "${CMAKE_BINARY_DIR}/_deps")
    set(_ac1_fetchcontent_key
        "${CMAKE_SYSTEM_NAME}-${CMAKE_C_COMPILER_ID}-${CMAKE_C_COMPILER_VERSION}-${CMAKE_GENERATOR}")
    string(MD5 _ac1_build_tree_id "${CMAKE_BINARY_DIR}")
    string(APPEND _ac1_fetchcontent_key "-${_ac1_build_tree_id}")
    if(CMAKE_BUILD_TYPE)
        string(APPEND _ac1_fetchcontent_key "-${CMAKE_BUILD_TYPE}")
    endif()
    if(DEFINED ENV{XDG_CACHE_HOME} AND NOT "$ENV{XDG_CACHE_HOME}" STREQUAL "")
        set(_ac1_fetchcontent_root "$ENV{XDG_CACHE_HOME}")
    elseif(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        set(_ac1_fetchcontent_root "$ENV{HOME}/.cache")
    elseif(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
        set(_ac1_fetchcontent_root "$ENV{USERPROFILE}/AppData/Local")
    else()
        set(_ac1_fetchcontent_root "${CMAKE_BINARY_DIR}")
    endif()
    set(FETCHCONTENT_BASE_DIR
        "${_ac1_fetchcontent_root}/ac1recomp/fetchcontent/${_ac1_fetchcontent_key}"
        CACHE PATH "FetchContent cache for AC1 dependencies" FORCE)
endif()

# --- Opt-in product surfaces (OFF by default in the framework) -------------
# Scaffold prompts / flags fill these. Without recomp-ui, PSX_RECOMP_UI is OFF.
# The wizard (WIZARD_CMAKE_BLOCK / ENABLE_SETUP_WIZARD) is the first-run disc
# picker; releases are compiled from the committed generated/ C, so it never
# needs to generate or rebuild anything on a player's machine.
# recomp-ui submodule present (PSX_RECOMP_UI defaults ON).
# Full netplay UI — enable after adding recomp-ui + testing:
# if(EXISTS "${PSXRECOMP_ROOT}/lib/recomp-net/CMakeLists.txt")
#     set(PSX_NETPLAY ON CACHE BOOL "…" FORCE)
# endif()
set(PSX_SETUP_WIZARD ON CACHE BOOL
    "Advertise first-run setup wizard + Generate & rebuild in recomp-ui" FORCE)
# Avoid instrumenting guest memory accesses and block edges in player builds.
# Keep explicit CMake choices and diagnostic configurations available.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT PSXRECOMP_FORCE_SETUP_HOST)
    option(PSX_HEADROOM_COUNTERS "Record per-frame runtime cost counters" OFF)
endif()
# The settings editor and the runtime must expose the same feature channels.
# A local debug build can opt in, a packaged/offline Release stays consistent
# even when the user's CI environment differs from the setup host's.
if(NOT DEFINED PSX_MOD_DEVELOPER_CHANNEL)
    if(CMAKE_BUILD_TYPE STREQUAL "Release" OR NOT "$ENV{CI}" STREQUAL "")
        set(PSX_MOD_DEVELOPER_CHANNEL OFF)
    else()
        set(PSX_MOD_DEVELOPER_CHANNEL ON)
    endif()
endif()
include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")

# This project's own mod catalog. The FRAMEWORK stages it -- together with its
# builtin psx.* packages -- into <exe-dir>/features/bundled, and refuses to
# configure if a catalog exists here but is not declared. Never copy it by
# hand: five titles did, and framework 4cc04be3's rename of the staged
# directory broke all five silently (bead beads-eio.3.101).
set(PSX_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp/runtime/features/preloaded")
if(NOT IS_DIRECTORY "${PSX_PRELOADED_MODS}")
    set(PSX_PRELOADED_MODS "NONE")
endif()

set(AC_ICON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets")

psxrecomp_add_game_runtime(psx-armored-core
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    # ENABLE_NETPLAY_IF_PRESENT
    # NETPLAY_LOBBY_URL "ws://netplay.retcomm.net:8765"
    ENABLE_SETUP_WIZARD
    PGXP
    WINDOW_TITLE "AC1"
    DEFAULT_GAME_CONFIG_PATH "games/armored-core/game.toml"
    MAX_PLAYERS 1
    # LAUNCHER_BOXART "${CMAKE_CURRENT_SOURCE_DIR}/launcher_assets/img/boxart.tga"
    APP_ICON "${AC_ICON_DIR}/ac1.ico"
    # Game C is generated locally from the user's legal disc and deliberately
    # ignored by Git. A clean checkout builds a setup host that runs Generate &
    # rebuild; public releases always force setup hosts.
    GEN_MARKER "games/armored-core/generated/SCUS_941.82_dispatch.c"
    GEN_FULL_GLOB "games/armored-core/generated/SCUS_941.82_full_*.c"
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/games/armored-core/codegen_setup.c"
    CODEGEN_SETUP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/games/armored-core"
)

# Only the AC1 game executable uses the SCUS-94182 timer wait.
if(NOT PSXRECOMP_FORCE_SETUP_HOST)
    target_compile_definitions(psx-armored-core PRIVATE
        PSX_TURBO_WAIT_HEADER="mission_wait.h" PSX_QUIET_DISPLAY_HISTORY=1)
endif()

psxrecomp_add_game_runtime(psx-project-phantasma
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    ENABLE_SETUP_WIZARD
    PGXP
    WINDOW_TITLE "Armored Core: Project Phantasma"
    EXE_NAME "ArmoredCoreProjectPhantasma"
    DEFAULT_GAME_CONFIG_PATH "games/project-phantasma/game.toml"
    MAX_PLAYERS 2
    APP_ICON "${AC_ICON_DIR}/ac1.ico"
    GEN_MARKER "games/project-phantasma/generated/SLUS_006.70_dispatch.c"
    GEN_FULL_GLOB "games/project-phantasma/generated/SLUS_006.70_full_*.c"
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/games/project-phantasma/codegen_setup.c"
    CODEGEN_SETUP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/games/project-phantasma"
)

# Generated Linux Project Phantasma builds share the passive history policy.
# A missing dispatch marker selects a setup host even without the force flag.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_BUILD_TYPE STREQUAL "Release"
   AND NOT PSXRECOMP_FORCE_SETUP_HOST)
    get_target_property(_pp_defs psx-project-phantasma COMPILE_DEFINITIONS)
    if("PSX_HAS_GAME_DISPATCH=1" IN_LIST _pp_defs AND "PSX_NO_DEBUG_TOOLS=1" IN_LIST _pp_defs
       AND NOT "PSX_COSIM=1" IN_LIST _pp_defs)
        target_compile_definitions(psx-project-phantasma PRIVATE PSX_QUIET_DISPLAY_HISTORY=1)
    endif()
    unset(_pp_defs)
endif()

psxrecomp_add_game_runtime(psx-master-of-arena
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    ENABLE_SETUP_WIZARD
    PGXP
    WINDOW_TITLE "Armored Core: Master of Arena"
    EXE_NAME "ArmoredCoreMasterOfArena"
    DEFAULT_GAME_CONFIG_PATH "games/master-of-arena/game.toml"
    MAX_PLAYERS 1
    APP_ICON "${AC_ICON_DIR}/ac1.ico"
    GEN_MARKER "games/master-of-arena/generated/SLUS_010.30_dispatch.c"
    GEN_FULL_GLOB "games/master-of-arena/generated/SLUS_010.30_full_*.c"
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/games/master-of-arena/codegen_setup.c"
    CODEGEN_SETUP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/games/master-of-arena"
)

# Keep standalone PSXRecomp drive tests independent of the game-specific mixer.
set_property(SOURCE psxrecomp/runtime/src/cdrom.c psxrecomp/runtime/src/spu.c
             APPEND PROPERTY COMPILE_DEFINITIONS AC_UNDUB_XA=1)
set_property(SOURCE psxrecomp/runtime/src/cdrom.c psxrecomp/runtime/src/iso_reader_c.cpp
                    psxrecomp/runtime/src/savestate.c psxrecomp/runtime/src/spu_shadow.c
             APPEND PROPERTY COMPILE_DEFINITIONS AC_CUSTOM_MUSIC=1)

# Hub launcher: game picker, per-game disc and shared settings.
set(AC_IMGUI "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party/imgui")
# Match the runtime's dynamic Vulkan loader. Builds without SDK headers
# still use the existing OpenGL provider and Vulkan stub.
foreach(game_target psx-armored-core psx-project-phantasma psx-master-of-arena)
    target_sources(${game_target} PRIVATE launcher/hud_mod_loader.cpp)
    # A user-built player provides the model hook. Setup hosts never render
    # a game and the standalone framework has no dependency on AC layouts.
    if(NOT PSXRECOMP_FORCE_SETUP_HOST)
        target_sources(${game_target} PRIVATE launcher/model_mod_loader.cpp launcher/media_mod_loader.cpp)
        target_compile_definitions(${game_target} PRIVATE AC1_MODEL_MODS=1 AC1_MEDIA_MODS=1)
    endif()
    get_target_property(game_defs ${game_target} COMPILE_DEFINITIONS)
    if("PSX_HAVE_VULKAN=1" IN_LIST game_defs)
        target_sources(${game_target} PRIVATE ${AC_IMGUI}/backends/imgui_impl_vulkan.cpp)
    endif()
endforeach()
set_property(SOURCE ${AC_IMGUI}/backends/imgui_impl_vulkan.cpp
             APPEND PROPERTY COMPILE_DEFINITIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
add_executable(psx-launcher
    launcher/main.cpp
    launcher/mod_settings.cpp
    psxrecomp/runtime/src/iso_reader.cpp
    psxrecomp/runtime/src/cue_sheet.cpp
    psxrecomp/runtime/src/psx_sha256.c
    recomp-ui/src/third_party/tinyfiledialogs.c
    ${AC_IMGUI}/imgui.cpp
    ${AC_IMGUI}/imgui_draw.cpp
    ${AC_IMGUI}/imgui_tables.cpp
    ${AC_IMGUI}/imgui_widgets.cpp
    ${AC_IMGUI}/backends/imgui_impl_sdl3.cpp
    ${AC_IMGUI}/backends/imgui_impl_opengl3.cpp)
set_target_properties(psx-launcher PROPERTIES
    OUTPUT_NAME ArmoredCoreLauncher CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(psx-launcher PRIVATE $<$<BOOL:${PSX_MOD_DEVELOPER_CHANNEL}>:PSX_MOD_DEVELOPER_CHANNEL=1>)
target_include_directories(psx-launcher PRIVATE psxrecomp/runtime/include psxrecomp/recompiler/include ${AC_IMGUI} ${AC_IMGUI}/backends
    ${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party)
target_link_libraries(psx-launcher PRIVATE chdr-static ${PSX_SDL_LIBRARIES} ${CMAKE_DL_LIBS})
add_library(ac-music STATIC psxrecomp/runtime/src/music_decoder.c)
foreach(host psx-launcher psx-armored-core psx-project-phantasma psx-master-of-arena)
    target_link_libraries(${host} PRIVATE ac-music)
endforeach()
if(MINGW)
    # The standalone launcher lives above the setup hosts and their DLLs.
    target_link_options(psx-launcher PRIVATE -static)
endif()

# Parallel target builds each stage into these; create them before any runs.
foreach(_PSX_STAGE_DIR bios assets features packs mods/installed)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${_PSX_STAGE_DIR}")
endforeach()

# Stage each game's config next to its settings in <build>/games/<id>/.
foreach(_PSX_AC_CONFIG game.toml game_options.toml)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/games/armored-core")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/games/armored-core/${_PSX_AC_CONFIG}"
        "${CMAKE_CURRENT_BINARY_DIR}/games/armored-core/${_PSX_AC_CONFIG}"
        COPYONLY)
endforeach()

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/games/project-phantasma")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/games/project-phantasma/game.toml"
    "${CMAKE_CURRENT_BINARY_DIR}/games/project-phantasma/game.toml"
    COPYONLY)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/games/master-of-arena")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/games/master-of-arena/game.toml"
    "${CMAKE_CURRENT_BINARY_DIR}/games/master-of-arena/game.toml"
    COPYONLY)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui")
    add_custom_command(TARGET psx-armored-core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui"
            "$<TARGET_FILE_DIR:psx-armored-core>/assets/ui"
        COMMENT "Staging custom UI assets"
        VERBATIM)
endif()

if(WIN32 AND TARGET psx-armored-core_app_icon)
    target_sources(psx-launcher PRIVATE $<TARGET_OBJECTS:psx-armored-core_app_icon>)
endif()
if(EXISTS "${AC_ICON_DIR}/ac1.png")
    add_custom_command(TARGET psx-launcher POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:psx-launcher>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${AC_ICON_DIR}/ac1.png" "$<TARGET_FILE_DIR:psx-launcher>/assets/ac1.png"
        VERBATIM)
endif()

# Optional RetroAchievements client shared by the launcher and game processes.
option(AC1_RETROACHIEVEMENTS "Enable casual RetroAchievements support" ON)
if(AC1_RETROACHIEVEMENTS AND NOT WIN32)
    find_package(CURL QUIET)
    if(NOT CURL_FOUND)
        message(WARNING "RetroAchievements disabled because libcurl development files are missing")
        set(AC1_RETROACHIEVEMENTS OFF)
    endif()
endif()
if(AC1_RETROACHIEVEMENTS)
    add_subdirectory(launcher/ra)
    set_property(SOURCE launcher/main.cpp psxrecomp/runtime/src/main.cpp APPEND
                 PROPERTY COMPILE_DEFINITIONS AC1_RETROACHIEVEMENTS)
endif()

# The Unity games have SDL and ImGui already. Reuse the hub panels in-process.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp/runtime/src/input.inc"))
    add_library(ac-title-launcher OBJECT launcher/main.cpp launcher/mod_settings.cpp)
    target_compile_definitions(ac-title-launcher PRIVATE AC1_TITLE_LAUNCHER
        $<$<BOOL:${PSX_MOD_DEVELOPER_CHANNEL}>:PSX_MOD_DEVELOPER_CHANNEL=1>)
    set_target_properties(ac-title-launcher PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_include_directories(ac-title-launcher PRIVATE
        $<TARGET_PROPERTY:psx-launcher,INCLUDE_DIRECTORIES>)
    foreach(game psx-armored-core psx-project-phantasma psx-master-of-arena)
        target_sources(${game} PRIVATE $<TARGET_OBJECTS:ac-title-launcher>)
    endforeach()
endif()
