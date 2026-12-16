cmake_minimum_required(VERSION 3.20)
project(ChristmasDreams LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Portable 90% Core (zero OS or GPU dependencies — compiles identically on Windows, Linux, Android, Xbox, macOS!)
add_library(cd_core STATIC
    src/core/config.cpp
    src/sim/collision.cpp
    src/sim/level_gen.cpp
    src/sim/fps_controller.cpp
    src/sim/dof6_controller.cpp
    src/game/world.cpp
)
target_include_directories(cd_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(MSVC)
    target_compile_definitions(cd_core PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(cd_core PUBLIC
        /W4 /GR- /EHs-c-
        $<$<CONFIG:Release>:/O1 /Os /GL /Gw /Gy>
    )
else()
    target_compile_options(cd_core PUBLIC
        -Wall -Wextra -fno-exceptions -fno-rtti
        $<$<CONFIG:Release>:-Os -ffunction-sections -fdata-sections>
    )
endif()

# Headless deterministic core unit tests (runs on both Linux and Windows CI)
add_executable(test_m0_core tests/test_m0_core.cpp)
target_link_libraries(test_m0_core PRIVATE cd_core)
if(NOT MSVC)
    target_link_options(test_m0_core PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections -s>)
endif()

# Windows M0 Executable (Thin Win32 + Dynamic Vulkan 1.2 Shell — 0 linked Vulkan libs!)
if(WIN32)
    set(VULKAN_HEADERS_DIR "" CACHE PATH "Path to Khronos Vulkan-Headers include directory")
    if(NOT VULKAN_HEADERS_DIR AND DEFINED ENV{VULKAN_SDK})
        set(VULKAN_HEADERS_DIR "$ENV{VULKAN_SDK}/Include")
    endif()

    add_executable(ChristmasDreams
        src/main_win32.cpp
        src/platform/platform_win32.cpp
        src/gfx/vk_loader.cpp
        src/gfx/renderer_vk.cpp
    )
    target_link_libraries(ChristmasDreams PRIVATE cd_core user32 kernel32)
    if(VULKAN_HEADERS_DIR)
        target_include_directories(ChristmasDreams PRIVATE "${VULKAN_HEADERS_DIR}")
    endif()

    if(MSVC)
        target_link_options(ChristmasDreams PRIVATE
            /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup
            $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO>
        )
    endif()
endif()
