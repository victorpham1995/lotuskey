cmake_minimum_required(VERSION 3.20)

# Read canonical version from packaging/VERSION if present
set(LOTUSKEY_VERSION_STR "2.5.1")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/VERSION")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/VERSION" _lk_ver_raw)
    string(STRIP "${_lk_ver_raw}" _lk_ver_clean)
    if(_lk_ver_clean MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+")
        set(LOTUSKEY_VERSION_STR "${_lk_ver_clean}")
    endif()
endif()

project(LotusKeyWindows VERSION ${LOTUSKEY_VERSION_STR} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(LOTUSKEY_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

option(LOTUSKEY_BUILD_TSF "Build TSF COM Bridge DLL" ON)
option(LOTUSKEY_TSF_ONLY "Build only TSF COM DLL (e.g. Win32 cross-build in CI)" OFF)

# ---------------------------------------------------------------------------
# Compiler configuration (MinGW-w64 GCC / Clang / MSVC)
# ---------------------------------------------------------------------------
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_options(
        /GS
        /sdl
        /guard:cf
        "$<$<COMPILE_LANGUAGE:C>:/utf-8;/W3>"
        "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/EHsc>"
    )
    add_link_options(
        /DYNAMICBASE
        /NXCOMPAT
        /guard:cf
        /DEPENDENTLOADFLAG:0x800
        "$<$<EQUAL:${CMAKE_SIZEOF_VOID_P},4>:/SAFESEH>"
        "$<$<EQUAL:${CMAKE_SIZEOF_VOID_P},8>:/HIGHENTROPYVA>"
        "$<$<AND:$<EQUAL:${CMAKE_SIZEOF_VOID_P},8>,$<NOT:$<STREQUAL:${CMAKE_GENERATOR_PLATFORM},ARM64>>,$<NOT:$<STREQUAL:${CMAKE_SYSTEM_PROCESSOR},ARM64>>,$<NOT:$<STREQUAL:${CMAKE_SYSTEM_PROCESSOR},aarch64>>>:/CETCOMPAT>"
    )
else()
    add_compile_options(
        -finput-charset=UTF-8
        "$<$<NOT:$<C_COMPILER_ID:Clang>>:$<$<COMPILE_LANGUAGE:C>:-fexec-charset=UTF-8>>"
        "$<$<NOT:$<CXX_COMPILER_ID:Clang>>:$<$<COMPILE_LANGUAGE:CXX>:-fexec-charset=UTF-8>>"
        -fstack-protector-strong
        "$<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=2>"
        "$<$<CONFIG:Release>:-ffunction-sections>"
        "$<$<CONFIG:Release>:-fdata-sections>"
        "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra>"
        "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>"
    )
    add_link_options(
        -Wl,--dynamicbase
        -Wl,--nxcompat
        -Wl,--tsaware
        "$<$<EQUAL:${CMAKE_SIZEOF_VOID_P},8>:-Wl,--high-entropy-va>"
    )
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/lotuskey.manifest.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/lotuskey.manifest"
    @ONLY
)

# Suppress benign warnings from the decompiled C99 core file while keeping strict checks on our code
if(MSVC)
    set_source_files_properties(
        "${LOTUSKEY_REPO_ROOT}/src/capi/lotuskey_capi.c"
        PROPERTIES COMPILE_OPTIONS "/W0"
    )
else()
    set_source_files_properties(
        "${LOTUSKEY_REPO_ROOT}/src/capi/lotuskey_capi.c"
        PROPERTIES COMPILE_OPTIONS "-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-unused-label;-Wno-unused-parameter;-Wno-sign-compare;-Wno-unused-function"
    )
endif()

# ---------------------------------------------------------------------------
# TSF COM Bridge DLL (lotuskey_tsf64.dll / lotuskey_tsf32.dll)
# ---------------------------------------------------------------------------
if(LOTUSKEY_BUILD_TSF)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(LOTUSKEY_TSF_TARGET "lotuskey_tsf64")
    else()
        set(LOTUSKEY_TSF_TARGET "lotuskey_tsf32")
    endif()

    add_library(${LOTUSKEY_TSF_TARGET} SHARED
        src/tsf_ipc.cpp
        tsf/dll_main.cpp
        tsf/tsf_tip.cpp
        tsf/tsf_register.cpp
        tsf/lotuskey_tsf.def
        resources/lotuskey_tsf.rc
    )

    set_target_properties(${LOTUSKEY_TSF_TARGET} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${LOTUSKEY_TSF_TARGET}"
    )

    target_include_directories(${LOTUSKEY_TSF_TARGET}
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/tsf"
    )

    target_compile_definitions(${LOTUSKEY_TSF_TARGET}
        PRIVATE
            UNICODE
            _UNICODE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
            LOTUSKEY_VER_MAJOR=${PROJECT_VERSION_MAJOR}
            LOTUSKEY_VER_MINOR=${PROJECT_VERSION_MINOR}
            LOTUSKEY_VER_PATCH=${PROJECT_VERSION_PATCH}
            LOTUSKEY_VER_BUILD=0
    )

    target_link_libraries(${LOTUSKEY_TSF_TARGET}
        PRIVATE
            ole32
            oleaut32
            uuid
            advapi32
            user32
    )

    if(MINGW)
        target_link_options(${LOTUSKEY_TSF_TARGET} PRIVATE
            -static -static-libgcc -static-libstdc++
            "$<$<CONFIG:Release>:-s>"
            "$<$<CONFIG:Release>:-Wl,--gc-sections>"
        )
        if(CMAKE_SIZEOF_VOID_P EQUAL 4)
            target_link_options(${LOTUSKEY_TSF_TARGET} PRIVATE -Wl,--kill-at)
        endif()
    endif()

    install(TARGETS ${LOTUSKEY_TSF_TARGET}
        RUNTIME DESTINATION .
    )
endif()

if(NOT LOTUSKEY_TSF_ONLY)

# ---------------------------------------------------------------------------
# Static Core Engine (C-ABI + Shared Typing Rules + Adaptive Theme Engine)
# ---------------------------------------------------------------------------
add_library(lotuskey_core STATIC
    "${LOTUSKEY_REPO_ROOT}/src/capi/lotuskey_capi.c"
    "${LOTUSKEY_REPO_ROOT}/core/lotus_engine_rules.c"
    "${LOTUSKEY_REPO_ROOT}/core/lotus_theme.c"
)

target_include_directories(lotuskey_core
    PUBLIC
        "${LOTUSKEY_REPO_ROOT}/include"
        "${LOTUSKEY_REPO_ROOT}/core"
)

target_compile_definitions(lotuskey_core
    PUBLIC
        LOTUSKEY_STATIC
        LOTUSKEY_APP_VERSION="${LOTUSKEY_VERSION_STR}"
)

if(WIN32)
    target_compile_definitions(lotuskey_core
        PUBLIC
            UNICODE
            _UNICODE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(lotuskey_core PUBLIC advapi32)
endif()

# ---------------------------------------------------------------------------
# Windows Engine Library (Config + SendInput + WH_KEYBOARD_LL Controller)
# ---------------------------------------------------------------------------
add_library(lotuskey_win_engine STATIC
    src/win_config.cpp
    src/input_sender.cpp
    src/hook_engine.cpp
    src/tsf_ipc.cpp
    src/tsf_manager.cpp
)

target_include_directories(lotuskey_win_engine
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(lotuskey_win_engine
    PUBLIC
        lotuskey_core
)

if(WIN32)
    target_link_libraries(lotuskey_win_engine
        PUBLIC
            user32
            shell32
            advapi32
    )
endif()

# ---------------------------------------------------------------------------
# Windows System Integration Library (LOT-7: AppTracker, Autostart, Sound)
# ---------------------------------------------------------------------------
add_library(lotuskey_win_system STATIC
    src/app_tracker.cpp
    src/autostart_win.cpp
    src/ime_conflict_win.cpp
    src/win_sound.cpp
)

target_include_directories(lotuskey_win_system
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(lotuskey_win_system
    PUBLIC
        lotuskey_win_engine
)

if(WIN32)
    target_link_libraries(lotuskey_win_system
        PUBLIC
            ole32
            oleaut32
            winmm
    )
endif()

# ---------------------------------------------------------------------------
# Extension Hook for Future Windows Tasks (LOT-8 UI / LOT-9 Tray)
# Add UI `.cpp`, `.h`, and `.rc` files here without duplicating core wiring.
# ---------------------------------------------------------------------------
set(LOTUSKEY_WIN_UI_SOURCES
    src/tray_icons.cpp
    src/tray_flyout.cpp
    src/ui_theme_win.cpp
    src/settings_window.cpp
    src/quick_menu.cpp
    src/converter_dialog.cpp
    src/ui_a11y_win.cpp
    resources/lotuskey.rc
)

set(LOTUSKEY_WIN_UI_LIBS
    gdiplus
    dwmapi
    gdi32
    comctl32
    uxtheme
    comdlg32
    ole32
    oleacc
    oleaut32
)

# ---------------------------------------------------------------------------
# LotusKey.exe (Win32 Subsystem Executable)
# ---------------------------------------------------------------------------
add_executable(LotusKey WIN32
    src/main.cpp
    ${LOTUSKEY_WIN_UI_SOURCES}
)

set_target_properties(LotusKey PROPERTIES
    OUTPUT_NAME "LotusKey"
)

target_compile_definitions(LotusKey PRIVATE
    LOTUSKEY_VER_MAJOR=${PROJECT_VERSION_MAJOR}
    LOTUSKEY_VER_MINOR=${PROJECT_VERSION_MINOR}
    LOTUSKEY_VER_PATCH=${PROJECT_VERSION_PATCH}
    LOTUSKEY_VER_BUILD=0
)

target_link_libraries(LotusKey
    PRIVATE
        lotuskey_win_system
        ${LOTUSKEY_WIN_UI_LIBS}
)

if(MSVC)
    target_link_options(LotusKey PRIVATE /MANIFEST:NO)
elseif(MINGW)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/no_manifest")
    set(LOTUSKEY_EMPTY_MANIFEST_SRC "${CMAKE_CURRENT_BINARY_DIR}/no_manifest/empty_manifest.c")
    set(LOTUSKEY_EMPTY_MANIFEST_OBJ "${CMAKE_CURRENT_BINARY_DIR}/no_manifest/default-manifest.o")
    if(NOT EXISTS "${LOTUSKEY_EMPTY_MANIFEST_SRC}")
        file(WRITE "${LOTUSKEY_EMPTY_MANIFEST_SRC}" "/* Suppress toolchain default-manifest.o */\n")
    endif()
    add_custom_command(
        OUTPUT "${LOTUSKEY_EMPTY_MANIFEST_OBJ}"
        COMMAND "${CMAKE_C_COMPILER}" -c "${LOTUSKEY_EMPTY_MANIFEST_SRC}" -o "${LOTUSKEY_EMPTY_MANIFEST_OBJ}"
        DEPENDS "${LOTUSKEY_EMPTY_MANIFEST_SRC}"
        COMMENT "Generating empty MinGW default-manifest.o to avoid duplicate RT_MANIFEST ID 1"
    )
    add_custom_target(LotusKeyNoDefaultManifest DEPENDS "${LOTUSKEY_EMPTY_MANIFEST_OBJ}")
    add_dependencies(LotusKey LotusKeyNoDefaultManifest)
    target_link_options(LotusKey PRIVATE
        "-B${CMAKE_CURRENT_BINARY_DIR}/no_manifest/"
        -static -static-libgcc -static-libstdc++
        "$<$<CONFIG:Release>:-s>"
        "$<$<CONFIG:Release>:-Wl,--gc-sections>"
    )
endif()

install(TARGETS LotusKey
    RUNTIME DESTINATION .
)

# ---------------------------------------------------------------------------
# Headless Unit Test Binaries (test_win_engine, test_win_system)
# ---------------------------------------------------------------------------
option(LOTUSKEY_BUILD_TESTS "Build Windows core engine unit tests" ON)

if(LOTUSKEY_BUILD_TESTS)
    enable_testing()

    add_executable(test_win_engine
        tests/test_win_engine.cpp
    )

    target_link_libraries(test_win_engine
        PRIVATE
            lotuskey_win_engine
    )

    if(MINGW)
        target_link_options(test_win_engine PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME test_win_engine COMMAND test_win_engine)

    add_executable(test_win_system
        tests/test_win_system.cpp
    )

    target_link_libraries(test_win_system
        PRIVATE
            lotuskey_win_system
    )

    if(MINGW)
        target_link_options(test_win_system PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME test_win_system COMMAND test_win_system)

    add_executable(test_win_tray
        tests/test_win_tray.cpp
        src/tray_icons.cpp
        src/tray_flyout.cpp
        src/ui_theme_win.cpp
        src/ui_a11y_win.cpp
    )

    target_link_libraries(test_win_tray
        PRIVATE
            lotuskey_core
            lotuskey_win_engine
            gdiplus
            dwmapi
            gdi32
            uxtheme
            user32
            shell32
            advapi32
            ole32
            oleacc
            oleaut32
    )

    if(MINGW)
        target_link_options(test_win_tray PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME test_win_tray COMMAND test_win_tray)

    add_executable(test_win_ui
        tests/test_win_ui.cpp
        src/tray_icons.cpp
        src/ui_theme_win.cpp
        src/ui_a11y_win.cpp
        src/settings_window.cpp
        src/quick_menu.cpp
        src/converter_dialog.cpp
    )

    target_link_libraries(test_win_ui
        PRIVATE
            lotuskey_win_system
            gdiplus
            dwmapi
            gdi32
            comctl32
            uxtheme
            comdlg32
            user32
            shell32
            advapi32
            ole32
            oleacc
            oleaut32
    )

    if(MINGW)
        target_link_options(test_win_ui PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME test_win_ui COMMAND test_win_ui)

    if(LOTUSKEY_BUILD_TSF)
        add_executable(test_win_tsf
            tests/test_win_tsf.cpp
        )

        target_include_directories(test_win_tsf
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/tsf"
        )

        target_link_libraries(test_win_tsf
            PRIVATE
                lotuskey_win_engine
                ole32
                uuid
        )

        add_dependencies(test_win_tsf ${LOTUSKEY_TSF_TARGET})

        if(MINGW)
            target_link_options(test_win_tsf PRIVATE -static -static-libgcc -static-libstdc++)
        endif()

        add_test(NAME test_win_tsf COMMAND test_win_tsf)
    endif()
endif()

endif() # NOT LOTUSKEY_TSF_ONLY
