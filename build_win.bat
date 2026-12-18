@echo off
setlocal enabledelayedexpansion
echo === CDInteractive - Christmas Dreams (Windows x64 Release Build) ===

if not exist build mkdir build

where slangc >nul 2>&1
if errorlevel 1 (
    echo ERROR: slangc not found on PATH. Install Shader Slang v2026.24.1 or use GitHub Actions CI!
    exit /b 1
)

echo [1/4] Compiling shaders/m1_christmas.slang (-O3, 8 entry points) -> SPIR-V...
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry sky_vs  -stage vertex   -o build/m1_sky_vs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry sky_fs  -stage fragment -o build/m1_sky_fs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry pbr_vs  -stage vertex   -o build/m1_pbr_vs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry pbr_fs  -stage fragment -o build/m1_pbr_fs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry post_vs -stage vertex   -o build/m1_post_vs.spv || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry post_fs -stage fragment -o build/m1_post_fs.spv || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry ui_vs   -stage vertex   -o build/m1_ui_vs.spv   || exit /b 1
slangc shaders/m1_christmas.slang -O3 -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry ui_fs   -stage fragment -o build/m1_ui_fs.spv   || exit /b 1

echo [2/4] LZ4-HC packing & embedding SPIR-V shaders...
python tools/embed_spv.py src/gfx/m1_shaders_spv.h ^
  kM1SkyVsSpv build/m1_sky_vs.spv kM1SkyFsSpv build/m1_sky_fs.spv ^
  kM1PbrVsSpv build/m1_pbr_vs.spv kM1PbrFsSpv build/m1_pbr_fs.spv ^
  kM1PostVsSpv build/m1_post_vs.spv kM1PostFsSpv build/m1_post_fs.spv ^
  kM1UiVsSpv build/m1_ui_vs.spv kM1UiFsSpv build/m1_ui_fs.spv || exit /b 1

echo [3/4] Configuring & Building Release ChristmasDreams.exe (hardened Win32 PE)...
cmake -B build -A x64 || exit /b 1
cmake --build build --config Release || exit /b 1

echo [4/4] Running Core Tests & Enforcing <= 720 KB Byte Budget...
build\Release\test_m0_core.exe || exit /b 1
python tools/check_size.py build\Release\ChristmasDreams.exe 737280 || exit /b 1

echo SUCCESS! Run build\Release\ChristmasDreams.exe to play!
