cmake_minimum_required(VERSION 3.20)
project(ChristmasDreams LANGUAGES CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# Portable 90% Core (zero OS or GPU dependencies — compiles identically on Windows, macOS, Linux, Android, Xbox!)
add_library(cd_core STATIC
    src/core/config.cpp
    src/audio/sound_engine.cpp
    src/gfx/proc_tex.cpp
    src/sim/collision.cpp
    src/sim/proc_mesh.cpp
    src/sim/level_gen.cpp
    src/sim/fps_controller.cpp
    src/sim/dof6_controller.cpp
    src/net/net_socket.cpp
    src/net/partymatch.cpp
    src/game/world.cpp
    src/game/benchmark.cpp
    src/ui/hud_menu.cpp
)
target_include_directories(cd_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(cd_core PUBLIC Threads::Threads)
if(APPLE)
    target_link_libraries(cd_core PUBLIC "-framework AudioToolbox")
elseif(WIN32)
    target_link_libraries(cd_core PUBLIC ole32 winmm ws2_32)
elseif(ANDROID)
    target_link_libraries(cd_core PUBLIC dl)
elseif(UNIX)
    target_link_libraries(cd_core PUBLIC ${CMAKE_DL_LIBS})
endif()

if(MSVC)
    target_compile_definitions(cd_core PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(cd_core PUBLIC
        /W4 /GR- /EHs-c- /GS
        $<$<CONFIG:Release>:/O1 /Os /Ob1 /GF /GL /Gw /Gy /Zc:inline /guard:cf>
    )
elseif(APPLE)
    target_compile_options(cd_core PUBLIC
        -Wall -Wextra -fno-exceptions -fno-rtti
        $<$<CONFIG:Release>:-Oz>
    )
else()
    target_compile_options(cd_core PUBLIC
        -Wall -Wextra -fno-exceptions -fno-rtti
        $<$<CONFIG:Release>:-Os -ffunction-sections -fdata-sections>
    )
endif()

# Headless deterministic core unit tests (runs on Linux, Windows, and macOS CI)
if(NOT ANDROID)
    add_executable(test_m0_core tests/test_m0_core.cpp)
    target_link_libraries(test_m0_core PRIVATE cd_core)
    if(APPLE)
        target_link_options(test_m0_core PRIVATE $<$<CONFIG:Release>:-Wl,-dead_strip>)
    elseif(MSVC)
        target_link_options(test_m0_core PRIVATE /STACK:8388608 /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA $<$<CONFIG:Release>:/LTCG /GUARD:CF>)
    else()
        target_link_options(test_m0_core PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections -s>)
    endif()
endif()

# Native Linux / Steam Deck Executable (Thin Xlib + Dynamic Vulkan 1.2 + ALSA + /dev/input/js0 — 0 SDL2 bloat!)
option(BUILD_LINUX_GAME "Build native Linux / Steam Deck Vulkan executable" OFF)
if(UNIX AND NOT APPLE AND NOT ANDROID AND BUILD_LINUX_GAME)
    set(VULKAN_HEADERS_DIR "" CACHE PATH "Path to Khronos Vulkan-Headers include directory")
    add_executable(ChristmasDreams
        src/main_linux.cpp
        src/platform/platform_linux.cpp
        src/gfx/vk_loader.cpp
        src/gfx/renderer_vk.cpp
    )
    target_link_libraries(ChristmasDreams PRIVATE cd_core X11 ${CMAKE_DL_LIBS})
    if(VULKAN_HEADERS_DIR)
        target_include_directories(ChristmasDreams PRIVATE "${VULKAN_HEADERS_DIR}")
    endif()
    target_link_options(ChristmasDreams PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections -s>)
endif()

# Native Android arm64-v8a Shared Library (Pure C++20 NativeActivity + Dynamic Vulkan 1.2 + AAudio!)
if(ANDROID)
    set(VULKAN_HEADERS_DIR "" CACHE PATH "Path to Khronos Vulkan-Headers include directory")
    add_library(christmasdreams SHARED
        src/main_android.cpp
        src/platform/platform_android.cpp
        src/gfx/vk_loader.cpp
        src/gfx/renderer_vk.cpp
    )
    target_link_libraries(christmasdreams PRIVATE cd_core android log dl)
    if(VULKAN_HEADERS_DIR)
        target_include_directories(christmasdreams PRIVATE "${VULKAN_HEADERS_DIR}")
    endif()
    target_link_options(christmasdreams PRIVATE
        -Wl,-z,max-page-size=16384
        $<$<CONFIG:Release>:-Wl,--gc-sections -Wl,--exclude-libs,ALL -s>
    )
endif()

# Windows M0 Executable (Thin Win32 + Dynamic Vulkan 1.2 Shell — 0 linked Vulkan libs!)
if(WIN32)
    set(VULKAN_HEADERS_DIR "" CACHE PATH "Path to Khronos Vulkan-Headers include directory")
    if(NOT VULKAN_HEADERS_DIR AND DEFINED ENV{VULKAN_SDK})
        set(VULKAN_HEADERS_DIR "$ENV{VULKAN_SDK}/Include")
    endif()

    add_executable(ChristmasDreams WIN32
        src/main_win32.cpp
        src/platform/platform_win32.cpp
        src/gfx/vk_loader.cpp
        src/gfx/renderer_vk.cpp
        win32/christmas_dreams.manifest
        win32/christmas_dreams.rc
    )
    target_link_libraries(ChristmasDreams PRIVATE cd_core user32 kernel32)
    if(VULKAN_HEADERS_DIR)
        target_include_directories(ChristmasDreams PRIVATE "${VULKAN_HEADERS_DIR}")
    endif()

    if(MSVC)
        target_link_options(ChristmasDreams PRIVATE
            /SUBSYSTEM:WINDOWS /STACK:8388608
            /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /CETCOMPAT
            $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /GUARD:CF /INCREMENTAL:NO>
        )
    endif()
endif()

# macOS Apple Silicon M0 Executable (Thin Cocoa + Native Metal + EDR/HDR Shell — 0 third-party libs!)
if(APPLE)
    add_executable(ChristmasDreams
        src/main_macos.mm
        src/platform/platform_macos.mm
        src/gfx/renderer_metal.mm
    )
    set_source_files_properties(
        src/main_macos.mm
        src/platform/platform_macos.mm
        src/gfx/renderer_metal.mm
        PROPERTIES COMPILE_FLAGS "-fobjc-arc -std=c++20 -fno-exceptions -fno-rtti -Oz"
    )
    target_link_libraries(ChristmasDreams PRIVATE
        cd_core
        "-framework Cocoa"
        "-framework Metal"
        "-framework QuartzCore"
        "-framework GameController"
    )
    target_link_options(ChristmasDreams PRIVATE $<$<CONFIG:Release>:-Wl,-dead_strip -Wl,-x>)
endif()
