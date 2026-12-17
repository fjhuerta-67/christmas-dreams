@echo off
setlocal enabledelayedexpansion
echo === Christmas Dreams - M1 Windows Build (RTX 4070 / Vulkan HDR10 + Procedural PBR & RT) ===

if not exist build mkdir build

where slangc >nul 2>&1
if errorlevel 1 (
    echo ERROR: slangc not found on PATH. Install Shader Slang or use GitHub Actions CI!
    exit /b 1
)

echo [1/4] Compiling shaders/m1_christmas.slang (6 entry points) -> SPIR-V...
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry sky_vs  -stage vertex   -o build/m1_sky_vs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry sky_fs  -stage fragment -o build/m1_sky_fs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry pbr_vs  -stage vertex   -o build/m1_pbr_vs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry pbr_fs  -stage fragment -o build/m1_pbr_fs.spv  || exit /b 1
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry post_vs -stage vertex   -o build/m1_post_vs.spv || exit /b 1
slangc shaders/m1_christmas.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry post_fs -stage fragment -o build/m1_post_fs.spv || exit /b 1

echo [2/4] Embedding SPIR-V shaders...
python tools/embed_spv.py src/gfx/m1_shaders_spv.h ^
  kM1SkyVsSpv build/m1_sky_vs.spv kM1SkyFsSpv build/m1_sky_fs.spv ^
  kM1PbrVsSpv build/m1_pbr_vs.spv kM1PbrFsSpv build/m1_pbr_fs.spv ^
  kM1PostVsSpv build/m1_post_vs.spv kM1PostFsSpv build/m1_post_fs.spv || exit /b 1

echo [3/4] Configuring & Building Release ChristmasDreams.exe...
cmake -B build -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build --config Release || exit /b 1

echo [4/4] Running Core Tests & Enforcing M1 450 KB Byte Budget...
build\Release\test_m0_core.exe || exit /b 1
python tools/check_size.py build\Release\ChristmasDreams.exe 460800 || exit /b 1

echo SUCCESS! Run build\Release\ChristmasDreams.exe to play M1!
