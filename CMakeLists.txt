# Nabbit Streamtap: a VST3 plugin that lets Discord (Go Live) or OBS hear your DAW while it uses ASIO.
# Lives in the Nabbit repository and takes Nabbit's fonts and logo from ../src/assets.
cmake_minimum_required(VERSION 3.25)

project(NabbitStreamtap VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Nabbit's assets (fonts: SIL Open Font License; logo).
set(NABBIT_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/../src/assets" CACHE PATH "Nabbit's src/assets folder")
set(NABBIT_FONTS "${NABBIT_ASSETS}/fonts")
foreach(f icon.ico fonts/SpaceMono-Regular.ttf fonts/SpaceMono-Bold.ttf fonts/Michroma-Regular.ttf fonts/Silkscreen-Regular.ttf icon.png)
    if(NOT EXISTS "${NABBIT_ASSETS}/${f}")
        message(FATAL_ERROR "Missing ${NABBIT_ASSETS}/${f}. Build from inside the Nabbit repository, or set NABBIT_ASSETS.")
    endif()
endforeach()

# VST3 SDK settings: no GUI library (the window is drawn with GDI+), no examples, never copy into
# the system plugin folder.
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES ON CACHE BOOL "" FORCE) # builds the validator
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE) # users need no Visual C++ runtime
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The VST3 SDK (MIT licence) is downloaded unless VST3_SDK_ROOT points at a copy, for example the
# one vsthost uses: -DVST3_SDK_ROOT=../vsthost/vst3sdk
set(VST3_SDK_ROOT "" CACHE PATH "Existing VST3 SDK folder (empty = download)")
if(VST3_SDK_ROOT STREQUAL "")
    include(FetchContent)
    FetchContent_Declare(vst3sdk
        GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
        GIT_TAG v3.8.0_build_66
        GIT_SHALLOW ON
        GIT_SUBMODULES base cmake pluginterfaces public.sdk
        SOURCE_SUBDIR do-not-add
    )
    FetchContent_MakeAvailable(vst3sdk)
    set(VST3_SDK_ROOT "${vst3sdk_SOURCE_DIR}")
endif()

add_subdirectory("${VST3_SDK_ROOT}" vst3sdk)
smtg_enable_vst3_sdk()

set(sources
    source/plugin.cpp
    source/ring.h
    source/status.h
    source/output.h
    source/output_common.cpp
)
if(WIN32)
    set(STREAMTAP_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}")
    configure_file(resource/streamtap.rc.in "${CMAKE_CURRENT_BINARY_DIR}/streamtap.rc" @ONLY)
    list(APPEND sources
        source/output_wasapi.cpp
        source/paths.h
        source/editor.h
        source/editor_win.cpp
        source/editor_paint.h
        source/editor_paint.cpp
        source/resource_ids.h
        "${CMAKE_CURRENT_BINARY_DIR}/streamtap.rc"
    )
    set(platform_libs ole32 uuid gdiplus shlwapi shell32 user32 gdi32)
else()
    list(APPEND sources source/output_null.cpp)
    find_package(Threads REQUIRED)
    set(platform_libs Threads::Threads)
endif()

# The plugin folder shows Nabbit's icon in Explorer.
set(SMTG_PACKAGE_ICON_PATH "${NABBIT_ASSETS}/icon.ico")
smtg_add_vst3plugin(NabbitStreamtap PACKAGE_NAME "Nabbit Streamtap" SOURCES_LIST ${sources})
target_link_libraries(NabbitStreamtap PRIVATE sdk ${platform_libs})
target_compile_definitions(NabbitStreamtap PRIVATE STREAMTAP_VERSION="${PROJECT_VERSION}")
if(WIN32)
    target_compile_definitions(NabbitStreamtap PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Tests
add_executable(ring_test test/ring_test.cpp)
target_include_directories(ring_test PRIVATE source)

if(WIN32)
    # Renders the window in each state to PNGs: paint_test <fonts folder> <logo.png> <output folder> [scale]
    add_executable(paint_test test/paint_test.cpp source/editor_paint.cpp)
    target_include_directories(paint_test PRIVATE source)
    target_compile_definitions(paint_test PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(paint_test PRIVATE gdiplus shlwapi ole32)
    if(MINGW)
        target_link_options(paint_test PRIVATE -municode)
    endif()
endif()
