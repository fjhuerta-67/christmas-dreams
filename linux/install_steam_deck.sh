#!/usr/bin/env bash
# CDInteractive — Christmas Dreams: One-Command Steam Deck & Linux Installer
# Installs Desktop launcher + 512px icon + AppStream metadata + Steam Gaming Mode shortcut & Library Artwork!
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
INSTALL_DIR="${1:-$HOME/Games/ChristmasDreams}"

echo "=== Installing CDInteractive - Christmas Dreams into $INSTALL_DIR ==="
mkdir -p "$INSTALL_DIR/steam_art"
cp -f "$SRC_DIR/ChristmasDreams" "$INSTALL_DIR/ChristmasDreams"
chmod +x "$INSTALL_DIR/ChristmasDreams"
for f in README.md LICENSE NOTICE com.cdinteractive.ChristmasDreams.desktop com.cdinteractive.ChristmasDreams.metainfo.xml; do
    [ -f "$SRC_DIR/$f" ] && cp -f "$SRC_DIR/$f" "$INSTALL_DIR/$f"
done
if [ -d "$SRC_DIR/steam_art" ]; then
    cp -f "$SRC_DIR/steam_art/"*.png "$INSTALL_DIR/steam_art/" 2>/dev/null || true
fi

# 1. Install FreeDesktop Icon, Launcher (.desktop) & AppStream Metadata (.metainfo.xml)
mkdir -p "$HOME/.local/share/icons/hicolor/512x512/apps" \
         "$HOME/.local/share/applications" \
         "$HOME/.local/share/metainfo"
if [ -f "$INSTALL_DIR/steam_art/icon.png" ]; then
    cp -f "$INSTALL_DIR/steam_art/icon.png" "$HOME/.local/share/icons/hicolor/512x512/apps/com.cdinteractive.ChristmasDreams.png"
fi
if [ -f "$INSTALL_DIR/com.cdinteractive.ChristmasDreams.desktop" ]; then
    sed "s|^Exec=.*|Exec=\"$INSTALL_DIR/ChristmasDreams\"|" \
        "$INSTALL_DIR/com.cdinteractive.ChristmasDreams.desktop" \
        > "$HOME/.local/share/applications/com.cdinteractive.ChristmasDreams.desktop"
    chmod +x "$HOME/.local/share/applications/com.cdinteractive.ChristmasDreams.desktop"
fi
if [ -f "$INSTALL_DIR/com.cdinteractive.ChristmasDreams.metainfo.xml" ]; then
    cp -f "$INSTALL_DIR/com.cdinteractive.ChristmasDreams.metainfo.xml" \
          "$HOME/.local/share/metainfo/com.cdinteractive.ChristmasDreams.metainfo.xml"
fi

# 2. Register Non-Steam Game Shortcut + Full Steam Library Artwork (Cover, Hero, Logo, Header & Icon!)
python3 - "$INSTALL_DIR" << 'PYEOF'
import glob, os, shutil, struct, sys, zlib

install_dir = sys.argv[1]
exe_path = os.path.join(install_dir, "ChristmasDreams")
exe_quoted = f'"{exe_path}"'
app_name = "Christmas Dreams"
art_dir = os.path.join(install_dir, "steam_art")
icon_path = os.path.join(art_dir, "icon.png")

# Official Steam Non-Steam Shortcut AppID = (CRC32(exe + appname) | 0x80000000) as uint32
appid = (zlib.crc32((exe_quoted + app_name).encode("utf-8")) | 0x80000000) & 0xFFFFFFFF

steam_roots = [
    os.path.expanduser("~/.local/share/Steam"),
    os.path.expanduser("~/.steam/steam"),
    os.path.expanduser("~/.var/app/com.valvesoftware.Steam/.local/share/Steam"),
]
user_dirs = []
for root in steam_roots:
    if os.path.isdir(os.path.join(root, "userdata")):
        for ud in sorted(glob.glob(os.path.join(root, "userdata", "*"))):
            if os.path.basename(ud).isdigit() and ud not in user_dirs:
                user_dirs.append(ud)

if not user_dirs:
    print("Note: Steam userdata folder not found — Desktop launcher & icon installed cleanly.")
    sys.exit(0)

def encode_vdf_entry(idx, appid_u32):
    out = bytearray()
    out += b"\x00" + str(idx).encode("ascii") + b"\x00"
    def s_field(k, v):
        return b"\x01" + k.encode("ascii") + b"\x00" + v.encode("utf-8") + b"\x00"
    def i_field(k, v):
        return b"\x02" + k.encode("ascii") + b"\x00" + struct.pack("<I", v & 0xFFFFFFFF)
    out += i_field("appid", appid_u32)
    out += s_field("AppName", app_name)
    out += s_field("Exe", exe_quoted)
    out += s_field("StartDir", f'"{install_dir}"')
    out += s_field("icon", icon_path)
    out += s_field("ShortcutPath", "")
    out += s_field("LaunchOptions", "")
    out += i_field("IsHidden", 0)
    out += i_field("AllowDesktopConfig", 1)
    out += i_field("AllowOverlay", 1)
    out += i_field("OpenVR", 0)
    out += i_field("Devkit", 0)
    out += s_field("DevkitGameID", "")
    out += i_field("DevkitOverrideAppID", 0)
    out += i_field("LastPlayTime", 0)
    out += s_field("FlatpakAppID", "")
    # Tags sub-map
    out += b"\x00tags\x00"
    out += s_field("0", "CDInteractive")
    out += s_field("1", "Holiday")
    out += b"\x08"
    out += b"\x08"
    return bytes(out)

for ud in user_dirs:
    cfg_dir = os.path.join(ud, "config")
    grid_dir = os.path.join(cfg_dir, "grid")
    os.makedirs(grid_dir, exist_ok=True)
    vdf_path = os.path.join(cfg_dir, "shortcuts.vdf")

    # Safely add shortcut to shortcuts.vdf if Christmas Dreams is not already registered
    existing = b""
    if os.path.isfile(vdf_path):
        with open(vdf_path, "rb") as f:
            existing = f.read()
        shutil.copy2(vdf_path, vdf_path + ".bak")
    if b"ChristmasDreams" not in existing:
        if len(existing) >= 13 and existing.startswith(b"\x00shortcuts\x00") and existing.endswith(b"\x08\x08"):
            # Count existing top-level numeric entries conservatively
            next_idx = existing.count(b"\x01AppName\x00") + existing.count(b"\x01appname\x00")
            updated = existing[:-2] + encode_vdf_entry(next_idx, appid) + b"\x08\x08"
        else:
            updated = b"\x00shortcuts\x00" + encode_vdf_entry(0, appid) + b"\x08\x08"
        with open(vdf_path, "wb") as f:
            f.write(updated)
        print(f"Registered Steam shortcut (AppID={appid}) in {vdf_path}")
    else:
        print(f"Steam shortcut already present in {vdf_path} (refreshing artwork...)")

    # Copy all 5 Steam Library Artwork images into config/grid/
    art_map = {
        "capsule_vertical.png": f"{appid}p.png",
        "header.png":           f"{appid}.png",
        "hero.png":             f"{appid}_hero.png",
        "logo.png":             f"{appid}_logo.png",
        "icon.png":             f"{appid}_icon.png",
    }
    for src_name, dst_name in art_map.items():
        sp = os.path.join(art_dir, src_name)
        if os.path.isfile(sp):
            shutil.copy2(sp, os.path.join(grid_dir, dst_name))
    print(f"Installed Steam Library Cover, Hero, Logo, Header & Icon into {grid_dir}")
PYEOF

echo ""
echo "DONE! Return to Steam Deck Gaming Mode (or restart Steam) to play Christmas Dreams with full artwork & metadata!"
