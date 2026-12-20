#!/usr/bin/env bash
set -euo pipefail

echo "=== CDInteractive - Christmas Dreams (Native Apple Silicon Metal Build) ==="
mkdir -p build deps/slang

if [ ! -x "deps/slang/bin/slangc" ]; then
    echo "[1/5] Downloading Shader Slang v2026.24.1 (macos-aarch64)..."
    curl -sSfL "https://github.com/shader-slang/slang/releases/download/v2026.24.1/slang-2026.24.1-macos-aarch64.zip" -o deps/slang.zip
    unzip -qo deps/slang.zip -d deps/slang
    rm -f deps/slang.zip
fi

echo "[2/5] Compiling shaders/m1_christmas.slang (-O3) -> Metal Shading Language..."
./deps/slang/bin/slangc shaders/m1_christmas.slang -O3 -target metal -matrix-layout-column-major \
    -entry sky_vs -entry sky_fs -entry pbr_vs -entry pbr_fs -entry post_vs -entry post_fs -entry ui_vs -entry ui_fs \
    -o build/m1_christmas.metal
xcrun -sdk macosx metal -c build/m1_christmas.metal -o build/m1_christmas.air
python3 tools/embed_metal.py build/m1_christmas.metal src/gfx/m1_shaders_metal.h

echo "[3/5] Configuring & building ChristmasDreams + core tests via CMake..."
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
strip -x build/ChristmasDreams

echo "[4/5] Running Core Tests & Enforcing <= 1 MB Byte Budget..."
./build/test_m0_core
python3 tools/check_size.py build/ChristmasDreams 1048576

echo "[5/5] Packaging ChristmasDreams.app with festive Gingerbread icon..."
mkdir -p ChristmasDreams.app/Contents/MacOS ChristmasDreams.app/Contents/Resources
cp build/ChristmasDreams ChristmasDreams.app/Contents/MacOS/ChristmasDreams
cp LICENSE NOTICE ChristmasDreams.app/Contents/Resources/

python3 tools/gen_store_art.py build/art
mkdir -p build/ChristmasDreams.iconset
sips -z 16 16   build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_16x16.png >/dev/null
sips -z 32 32   build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_16x16@2x.png >/dev/null
sips -z 32 32   build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_32x32.png >/dev/null
sips -z 64 64   build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_32x32@2x.png >/dev/null
sips -z 128 128 build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_128x128.png >/dev/null
sips -z 256 256 build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_128x128@2x.png >/dev/null
sips -z 256 256 build/art/steam_art/icon.png --out build/ChristmasDreams.iconset/icon_256x256.png >/dev/null
cp build/art/steam_art/icon.png build/ChristmasDreams.iconset/icon_256x256@2x.png
cp build/art/steam_art/icon.png build/ChristmasDreams.iconset/icon_512x512.png
iconutil -c icns build/ChristmasDreams.iconset -o ChristmasDreams.app/Contents/Resources/ChristmasDreams.icns

cat > ChristmasDreams.app/Contents/Info.plist << 'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Christmas Dreams</string>
  <key>CFBundleDisplayName</key><string>Christmas Dreams</string>
  <key>CFBundleIdentifier</key><string>com.cdinteractive.christmasdreams</string>
  <key>CFBundleVersion</key><string>1.0.11</string>
  <key>CFBundleShortVersionString</key><string>1.0.11</string>
  <key>CFBundleExecutable</key><string>ChristmasDreams</string>
  <key>CFBundleIconFile</key><string>ChristmasDreams</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHumanReadableCopyright</key><string>Copyright (C) 2026 CDInteractive (Javier Huerta)</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
</dict>
</plist>
EOF
codesign --force --deep --sign - ChristmasDreams.app
echo "SUCCESS! Run: open ChristmasDreams.app"
