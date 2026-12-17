#!/usr/bin/env bash
set -euo pipefail

echo "=== Christmas Dreams - M1 Native Apple Silicon (Metal + EDR/HDR + Procedural PBR & RT) ==="
mkdir -p build deps/slang

if [ ! -x "deps/slang/bin/slangc" ]; then
    echo "[1/5] Downloading Shader Slang v2026.24.1 (macos-aarch64)..."
    curl -sSfL "https://github.com/shader-slang/slang/releases/download/v2026.24.1/slang-2026.24.1-macos-aarch64.zip" -o deps/slang.zip
    unzip -qo deps/slang.zip -d deps/slang
    rm -f deps/slang.zip
fi

echo "[2/5] Compiling shaders/m1_christmas.slang -> Metal Shading Language..."
./deps/slang/bin/slangc shaders/m1_christmas.slang -target metal -matrix-layout-column-major \
    -entry sky_vs -entry sky_fs -entry pbr_vs -entry pbr_fs -entry post_vs -entry post_fs -entry ui_vs -entry ui_fs \
    -o build/m1_christmas.metal
python3 tools/embed_metal.py build/m1_christmas.metal src/gfx/m1_shaders_metal.h

echo "[3/5] Compiling ChristmasDreams (Apple Silicon arm64, size-optimized)..."
clang++ -std=c++20 -Os -fno-exceptions -fno-rtti -Wall -Wextra -Isrc \
    -fobjc-arc -Wl,-dead_strip \
    src/core/config.cpp src/gfx/proc_tex.cpp src/sim/collision.cpp src/sim/proc_mesh.cpp src/sim/level_gen.cpp \
    src/sim/fps_controller.cpp src/sim/dof6_controller.cpp src/game/world.cpp src/ui/hud_menu.cpp \
    src/main_macos.mm src/platform/platform_macos.mm src/gfx/renderer_metal.mm \
    -framework Cocoa -framework Metal -framework QuartzCore \
    -o build/ChristmasDreams
strip -x build/ChristmasDreams

echo "[4/5] Enforcing M1 450 KB Byte Budget..."
python3 tools/check_size.py build/ChristmasDreams 460800

echo "[5/5] Packaging ChristmasDreams.app..."
mkdir -p ChristmasDreams.app/Contents/MacOS
cp build/ChristmasDreams ChristmasDreams.app/Contents/MacOS/ChristmasDreams
cat > ChristmasDreams.app/Contents/Info.plist << 'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Christmas Dreams</string>
  <key>CFBundleDisplayName</key><string>Christmas Dreams</string>
  <key>CFBundleIdentifier</key><string>com.christmasdreams.m1</string>
  <key>CFBundleVersion</key><string>0.2.0</string>
  <key>CFBundleShortVersionString</key><string>0.2.0</string>
  <key>CFBundleExecutable</key><string>ChristmasDreams</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
</dict>
</plist>
EOF
codesign --force --deep --sign - ChristmasDreams.app
echo "SUCCESS! Run: open ChristmasDreams.app"
