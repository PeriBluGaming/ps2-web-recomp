cmake_minimum_required(VERSION 3.20)
project(ps2-web-recomp CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PS2_GENERATED "" CACHE PATH "Folder with the C++ generated for a game")

if(WIN32)
    # the CRT's "use fopen_s" deprecations; the code keeps the portable C functions
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    # threads start with the stack the executable reserves, 1 MiB unless set;
    # the emulation and VU threads get 16 MiB, as the web build gives them
    add_link_options(LINKER:/STACK:16777216)
endif()

if(EMSCRIPTEN)
    add_compile_options(-msimd128 -mtail-call -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -pthread)
    add_link_options(-msimd128 -mtail-call -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -pthread)
endif()

if(NOT EMSCRIPTEN)
    add_executable(eerecomp
        recomp/main.cpp
        recomp/r5900.cpp
        recomp/elf.cpp
        recomp/analysis.cpp
        recomp/codegen.cpp
        recomp/snr2.cpp)
    target_compile_options(eerecomp PRIVATE -Wall -Wextra)

    add_executable(eetemplates recomp/templates.cpp)
    target_compile_options(eetemplates PRIVATE -Wall -Wextra)

    find_package(ZLIB)
    if(ZLIB_FOUND)
        add_executable(mgs_stages recomp/mgs_stages.cpp)
        target_link_libraries(mgs_stages PRIVATE ZLIB::ZLIB)
    endif()

    add_executable(vujit_dump recomp/vujit_dump.cpp runtime/src/vu_jit.cpp)
    target_include_directories(vujit_dump PRIVATE runtime/include runtime/src)
    add_executable(vurecomp recomp/vurecomp.cpp)
    target_include_directories(vurecomp PRIVATE runtime/include)
    target_compile_options(vurecomp PRIVATE -Wall -Wextra)
endif()

add_library(ps2runtime STATIC
    runtime/src/memory.cpp
    runtime/src/dispatch.cpp
    runtime/src/interp.cpp
    recomp/r5900.cpp
    runtime/src/system.cpp
    runtime/src/kernel.cpp
    runtime/src/hw.cpp
    runtime/src/cop.cpp
    runtime/src/disc.cpp
    runtime/src/diag.cpp
    runtime/src/disc_check.cpp
    runtime/src/files.cpp
    runtime/src/sha256.cpp
    runtime/src/dmac.cpp
    runtime/src/vif.cpp
    runtime/src/vu_micro.cpp
    runtime/src/vu_jit.cpp
    runtime/src/vu_jit_web.cpp
    runtime/src/ipu/ipu.cpp
    runtime/src/gs/gs.cpp
    runtime/src/gs/gif.cpp
    runtime/src/gs/queue.cpp
    runtime/src/gs/raster.cpp
    runtime/src/iop/cpu.cpp
    runtime/src/iop/kernel.cpp
    runtime/src/iop/libs.cpp
    runtime/src/iop/hw.cpp
    runtime/src/iop/spu2.cpp
    runtime/src/iop/sio2.cpp
    runtime/src/iop/io.cpp
    runtime/src/iop/cdvd.cpp
    runtime/src/iop/sif.cpp
    runtime/src/iop/cdvdfsv.cpp)
target_include_directories(ps2runtime PUBLIC runtime/include)
target_include_directories(ps2runtime PRIVATE recomp)
target_compile_options(ps2runtime PRIVATE -Wall -Wextra)

set(PS2_WGPU_DIR "${CMAKE_SOURCE_DIR}/third_party/wgpu-native" CACHE PATH "wgpu-native release folder")
# the MSVC release of wgpu-native links through the import library of wgpu_native.dll
if(WIN32)
    set(PS2_WGPU_LIB "${PS2_WGPU_DIR}/lib/wgpu_native.dll.lib")
else()
    set(PS2_WGPU_LIB "${PS2_WGPU_DIR}/lib/libwgpu_native.a")
endif()
if(NOT EMSCRIPTEN AND NOT EXISTS "${PS2_WGPU_LIB}")
    message(STATUS "No wgpu-native at ${PS2_WGPU_LIB}: the native runner draws with the software rasterizer (scripts/fetch_wgpu.sh or, on Windows, scripts/port.py fetches it)")
endif()
if(EMSCRIPTEN OR EXISTS "${PS2_WGPU_LIB}")
    set(PS2_GS_WGSL "${CMAKE_BINARY_DIR}/gs_wgsl.cpp")
    add_custom_command(OUTPUT "${PS2_GS_WGSL}"
        COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}/runtime/src/gs/gpu/gs.wgsl -DOUT=${PS2_GS_WGSL} -DNAME=kGsShader -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS runtime/src/gs/gpu/gs.wgsl cmake/embed.cmake)
    set(PS2_BLIT_WGSL "${CMAKE_BINARY_DIR}/blit_wgsl.cpp")
    add_custom_command(OUTPUT "${PS2_BLIT_WGSL}"
        COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}/runtime/src/gs/gpu/blit.wgsl -DOUT=${PS2_BLIT_WGSL} -DNAME=kBlitShader -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS runtime/src/gs/gpu/blit.wgsl cmake/embed.cmake)
    target_sources(ps2runtime PRIVATE runtime/src/gs/gpu/gpu.cpp "${PS2_GS_WGSL}" "${PS2_BLIT_WGSL}")
    target_compile_definitions(ps2runtime PUBLIC PS2_GPU)
    if(EMSCRIPTEN)
        target_compile_options(ps2runtime PUBLIC --use-port=emdawnwebgpu)
        target_link_options(ps2runtime PUBLIC --use-port=emdawnwebgpu)
    else()
        target_include_directories(ps2runtime PRIVATE "${PS2_WGPU_DIR}/include")
        if(WIN32)
            target_link_libraries(ps2runtime PUBLIC "${PS2_WGPU_LIB}")
            # the runner and the tests are built beside the library and load the DLL from there
            add_custom_command(TARGET ps2runtime POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PS2_WGPU_DIR}/lib/wgpu_native.dll" "${CMAKE_BINARY_DIR}")
        else()
            target_link_libraries(ps2runtime PUBLIC "${PS2_WGPU_LIB}" dl pthread m)
        endif()
        if(APPLE)
            target_link_libraries(ps2runtime PUBLIC "-framework Metal" "-framework QuartzCore" "-framework Foundation" "-framework CoreFoundation" "-framework IOKit" "-framework IOSurface" objc)
        endif()
    endif()
endif()

# Performance and audio diagnostics (ps2/diag.hpp): counters in the runtime and the window host,
# recorded into CSV files when PS2_DIAG names a folder. Off by default; a diagnostics build is a
# separate build folder with this option on.
option(PS2_DIAGNOSTICS "Compile in the performance and audio diagnostics (recorded with PS2_DIAG=<folder>)" OFF)
if(PS2_DIAGNOSTICS)
    target_compile_definitions(ps2runtime PRIVATE PS2_DIAGNOSTICS)
endif()

option(PS2_BUILD_TESTS "Build native synthetic runtime tests (no game data required)" OFF)
if(PS2_BUILD_TESTS AND NOT EMSCRIPTEN)
    enable_testing()
    foreach(name IN ITEMS sif_scratchpad kernel_exit_delete_thread gt3_initialization gt3_state vu_clip_flag disc_check files memcard)
        add_executable(${name}_test tests/${name}_test.cpp)
        target_include_directories(${name}_test PRIVATE runtime/src)
        target_link_libraries(${name}_test PRIVATE ps2runtime)
        add_test(NAME ${name} COMMAND ${name}_test)
    endforeach()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME gt3_core COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/gt3_core_test.py")
    endif()
endif()

# A program without translated game code: the player's machine builds that code from the player's
# own disc into a library (ps2prepare, recomp/prepare.cpp), which the program loads at start
# (host/game_dll.cpp). Off by default; the usual build links the translated code in.
option(PS2_GAME_DLL_HOST "Build ps2run without game code, loading it from a library built on the player's machine" OFF)
if(PS2_GAME_DLL_HOST AND NOT EMSCRIPTEN)
    add_executable(ps2prepare recomp/prepare.cpp)
    target_include_directories(ps2prepare PRIVATE "${CMAKE_SOURCE_DIR}/third_party/json/single_include")
    target_link_libraries(ps2prepare PRIVATE ps2runtime)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # the release runs on other distributions than the one it was built on: the C++ runtime is
        # linked in, so only the C library comes from the system
        # (ps2run gets the same where it is defined)
        foreach(tool ps2prepare eerecomp vurecomp)
            if(TARGET ${tool})
                target_link_options(${tool} PRIVATE -static-libstdc++ -static-libgcc)
            endif()
        endforeach()
    endif()
    if(WIN32)
        # the player's folders may have any name: UTF-8 as the process code page for the preparing
        # program and the two recompilers it starts (clang and lld-link read wide command lines anyway)
        foreach(tool ps2prepare eerecomp vurecomp)
            if(TARGET ${tool})
                target_sources(${tool} PRIVATE host/ps2run.manifest)
            endif()
        endforeach()
    endif()
endif()

if(PS2_GENERATED OR PS2_GAME_DLL_HOST)
  if(PS2_GENERATED)
    file(GLOB PS2_UNITS CONFIGURE_DEPENDS "${PS2_GENERATED}/*.cpp")
    add_library(ps2game STATIC ${PS2_UNITS})
    target_include_directories(ps2game PRIVATE "${PS2_GENERATED}")
    target_link_libraries(ps2game PUBLIC ps2runtime)
    target_compile_options(ps2game PRIVATE -Wno-unused-label -Wno-unused-variable)
    set(PS2_GAME_FLAGS "" CACHE STRING "Extra compiler flags for the translated game code, e.g. -O1 for a faster build")
    separate_arguments(PS2_GAME_FLAGS_LIST NATIVE_COMMAND "${PS2_GAME_FLAGS}")
    target_compile_options(ps2game PRIVATE ${PS2_GAME_FLAGS_LIST})
  endif()

    if(EMSCRIPTEN)
        set(PS2_WEB_ELF "" CACHE FILEPATH "Game executable preloaded as /game/core.elf")
        set(PS2_WEB_BOOT_FILE "" CACHE FILEPATH "Text file holding the argv[0] the game sees, preloaded as /game/boot.txt")
        set(PS2_WEB_PATCHES "" CACHE FILEPATH "Patch list the runtime writes into memory, preloaded as /game/patches.txt")
        add_executable(ps2web host/web.cpp)
        if(PS2_WEB_BOOT_FILE)
            target_link_options(ps2web PRIVATE "SHELL:--preload-file \"${PS2_WEB_BOOT_FILE}@/game/boot.txt\"")
        endif()
        if(PS2_WEB_PATCHES)
            target_link_options(ps2web PRIVATE "SHELL:--preload-file \"${PS2_WEB_PATCHES}@/game/patches.txt\"")
        endif()
        target_link_libraries(ps2web PRIVATE ps2game ps2runtime)
        target_link_options(ps2web PRIVATE --profiling-funcs -sJSPI -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sPTHREAD_POOL_SIZE=2 -sALLOW_TABLE_GROWTH=1 -lidbfs.js -sSTACK_SIZE=16777216 -sENVIRONMENT=web
            -sEXPORTED_FUNCTIONS=_main,_ps2web_pad,_ps2web_pad_connected,_ps2web_resize,_ps2web_gpu_ms,_ps2web_frames,_ps2web_primitives,_ps2web_audio_ring,_ps2web_audio_queued_ms,_ps2web_idle_ms,_ps2web_vu_interpreted,_ps2web_quick_state,_ps2web_video_options,_ps2web_stream
            -sEXPORTED_RUNTIME_METHODS=callMain,addRunDependency,removeRunDependency,HEAPU8,ENV
            --shell-file ${CMAKE_SOURCE_DIR}/web/shell.html --preload-file ${PS2_WEB_ELF}@/game/core.elf)
        set_target_properties(ps2web PROPERTIES SUFFIX ".html" LINK_DEPENDS ${CMAKE_SOURCE_DIR}/web/shell.html)
        return()
    endif()

    add_executable(ps2run host/main.cpp)
    if(PS2_GAME_DLL_HOST)
        target_sources(ps2run PRIVATE host/game_dll.cpp)
        target_compile_definitions(ps2run PRIVATE PS2_GAME_DLL_HOST)
        target_link_libraries(ps2run PRIVATE ps2runtime)
        if(WIN32)
            # the interface the game library imports; the linker also writes ps2run.lib for it
            target_link_options(ps2run PRIVATE "LINKER:/DEF:${CMAKE_SOURCE_DIR}/gamedll/ps2host.def")
        else()
            # the interface the game library (game.so) uses: the linker script pulls these symbols
            # out of the runtime even where the program itself does not call them, and the
            # dynamic list exports them (the counterpart of ps2host.def)
            target_link_options(ps2run PRIVATE "LINKER:--dynamic-list=${CMAKE_SOURCE_DIR}/gamedll/ps2host.dynlist"
                                "${CMAKE_SOURCE_DIR}/gamedll/ps2host.ld" -static-libstdc++ -static-libgcc)
            target_link_libraries(ps2run PRIVATE dl)
        endif()
    else()
        target_link_libraries(ps2run PRIVATE ps2game ps2runtime)
    endif()
    if(PS2_DIAGNOSTICS)
        target_compile_definitions(ps2run PRIVATE PS2_DIAGNOSTICS)
        # the start script for a personal test run goes next to the program
        if(WIN32)
            configure_file(scripts/diagnostics/start-diagnostics.bat ${CMAKE_CURRENT_BINARY_DIR}/start-diagnostics.bat COPYONLY)
        else()
            file(COPY scripts/diagnostics/start-diagnostics.sh DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
                 FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        endif()
    endif()
    if(WIN32)
        # application manifest: UTF-8 as the process code page (file names from the command line,
        # the file dialog and drag and drop all arrive as UTF-8), long paths. CMake hands .manifest
        # sources to the linker, which merges them into the manifest it embeds.
        target_sources(ps2run PRIVATE host/ps2run.manifest)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        target_sources(ps2run PRIVATE host/profile.cpp)
        target_compile_definitions(ps2run PRIVATE PS2_PROFILE)
    endif()
    find_package(SDL2 QUIET)
    if(SDL2_FOUND AND NOT EMSCRIPTEN)
        target_sources(ps2run PRIVATE host/window.cpp host/input_map.cpp)
        target_compile_definitions(ps2run PRIVATE PS2_WINDOW)
        target_link_libraries(ps2run PRIVATE SDL2::SDL2)
        # optional native UI over the WebGPU picture (ui/); off by default, web and headless never use it
        option(PS2_UI "Build the optional native UI layer (Dear ImGui + recomp-ui over WebGPU) into ps2run" OFF)
        # development and test switches of the window host and the UI (PS2_PAUSE_TEST,
        # PS2_MENU_TEST, PS2_AUDIO_RECORD, PS2_UI_TRACE): on in development builds, off by default
        # in release builds, where they are not compiled in
        if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
            set(PS2_TEST_HOOKS_DEFAULT OFF)
        else()
            set(PS2_TEST_HOOKS_DEFAULT ON)
        endif()
        option(PS2_TEST_HOOKS "Development and test switches in the window host and UI" ${PS2_TEST_HOOKS_DEFAULT})
        if(PS2_TEST_HOOKS)
            target_compile_definitions(ps2run PRIVATE PS2_TEST_HOOKS)
        endif()
        if(PS2_UI AND EXISTS "${PS2_WGPU_LIB}")
            add_subdirectory(ui)
            target_link_libraries(ps2run PRIVATE ps2ui)
            target_compile_definitions(ps2run PRIVATE PS2_UI)
            # main menu, configuration and lifecycle (host/app), with nlohmann/json (MIT, submodule)
            if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third_party/json/single_include/nlohmann/json.hpp")
                message(FATAL_ERROR "PS2_UI needs nlohmann/json in third_party/json: git submodule update --init third_party/json")
            endif()
            target_sources(ps2run PRIVATE host/app/app.cpp host/app/config.cpp host/app/effects.cpp host/app/manifest.cpp host/app/mods.cpp host/app/paths.cpp host/app/relaunch.cpp host/app/run_log.cpp host/app/save_states.cpp)
            target_include_directories(ps2run PRIVATE "${CMAKE_SOURCE_DIR}/third_party/json/single_include" "${CMAKE_BINARY_DIR}/generated_include")
            if(WIN32)
                target_link_libraries(ps2run PRIVATE shell32 ole32)
            endif()
            # the build's manifest (scripts/manifest.py, written by port.py) is embedded
            set(PS2_MANIFEST "${PS2_GENERATED}/manifest.json" CACHE FILEPATH "Build manifest the main menu shows and checks disc images against")
            set(PS2_MANIFEST_INC "${CMAKE_BINARY_DIR}/generated_include/ps2_manifest.inc")
            if(EXISTS "${PS2_MANIFEST}")
                file(READ "${PS2_MANIFEST}" PS2_MANIFEST_TEXT)
                set(PS2_MANIFEST_LITERAL "R\"PS2MANIFEST(${PS2_MANIFEST_TEXT})PS2MANIFEST\"\n")
                message(STATUS "ps2run: embedding the build manifest ${PS2_MANIFEST}")
            else()
                set(PS2_MANIFEST_LITERAL "\"\"\n")
                message(STATUS "ps2run: no build manifest (${PS2_MANIFEST}); the main menu checks disc images by program name only")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PS2_MANIFEST}")
            file(WRITE "${PS2_MANIFEST_INC}.tmp" "${PS2_MANIFEST_LITERAL}")
            configure_file("${PS2_MANIFEST_INC}.tmp" "${PS2_MANIFEST_INC}" COPYONLY)
            find_package(Git QUIET)
            set(PS2_VERSION "unknown")
            if(GIT_FOUND)
                execute_process(COMMAND "${GIT_EXECUTABLE}" describe --always --dirty --abbrev=7 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                                OUTPUT_VARIABLE PS2_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
                if(NOT PS2_VERSION)
                    set(PS2_VERSION "unknown")
                endif()
            endif()
            target_compile_definitions(ps2run PRIVATE "PS2_VERSION=\"ps2-web-recomp ${PS2_VERSION}\"")
            if(PS2_BUILD_TESTS)
                add_executable(app_config_test tests/app_config_test.cpp host/app/config.cpp host/app/effects.cpp host/app/mods.cpp host/app/manifest.cpp host/app/paths.cpp ui/src/theme_file.cpp)
                target_include_directories(app_config_test PRIVATE "${CMAKE_SOURCE_DIR}/third_party/json/single_include" "${CMAKE_BINARY_DIR}/generated_include" host ui/src)
                target_link_libraries(app_config_test PRIVATE ps2runtime)
                if(WIN32)
                    target_link_libraries(app_config_test PRIVATE shell32 ole32)
                endif()
                add_test(NAME app_config COMMAND app_config_test)
            endif()
        elseif(PS2_UI)
            message(WARNING "PS2_UI needs wgpu-native (${PS2_WGPU_LIB}); building ps2run without the UI")
        endif()
        if(WIN32)
            add_custom_command(TARGET ps2run POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:ps2run> $<TARGET_FILE_DIR:ps2run>
                COMMAND_EXPAND_LISTS)
        endif()
    endif()
endif()
