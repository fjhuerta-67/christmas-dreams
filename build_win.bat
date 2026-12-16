@echo off
setlocal enabledelayedexpansion
echo === Christmas Dreams - M0 Windows Build (RTX 4070 / Dynamic Vulkan) ===

if not exist build mkdir build

where slangc >nul 2>&1
if errorlevel 1 (
    echo ERROR: slangc not found on PATH. Install Shader Slang or use GitHub Actions CI!
    exit /b 1
)

echo [1/4] Compiling shaders/m0_greybox.slang -> SPIR-V...
slangc shaders/m0_greybox.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry vs_main -stage vertex -o build/m0_vs.spv || exit /b 1
slangc shaders/m0_greybox.slang -target spirv -profile spirv_1_3 -matrix-layout-column-major -entry fs_main -stage fragment -o build/m0_fs.spv || exit /b 1

echo [2/4] Embedding SPIR-V bytecode...
python tools/embed_spv.py build/m0_vs.spv build/m0_fs.spv src/gfx/m0_shaders_spv.h || exit /b 1

echo [3/4] Configuring & Building Release ChristmasDreams.exe...
cmake -B build -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build --config Release || exit /b 1

echo [4/4] Running Core Tests & Enforcing M0 150 KB Byte Budget...
build\Release\test_m0_core.exe || exit /b 1
python tools/check_size.py build\Release\ChristmasDreams.exe 153600 || exit /b 1

echo SUCCESS! Run build\Release\ChristmasDreams.exe to play M0!
