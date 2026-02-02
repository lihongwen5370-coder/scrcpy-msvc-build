#!/bin/bash
set -ex
cd "$(dirname ${BASH_SOURCE[0]})"
. build_common
cd .. # root project dir

if [[ $# != 1 ]]
then
    echo "Syntax: $0 <arch>" >&2
    exit 1
fi

ARCH="$1"
MACOS_BUILD_DIR="$WORK_DIR/build-macos-$ARCH"

app/deps/adb_macos.sh
app/deps/sdl.sh macos native static
app/deps/dav1d.sh macos native static
app/deps/ffmpeg.sh macos native static
app/deps/libusb.sh macos native static

DEPS_INSTALL_DIR="$PWD/app/deps/work/install/macos-native-static"
ADB_INSTALL_DIR="$PWD/app/deps/work/install/adb-macos"
SERVER_BUILD_DIR="$WORK_DIR/build-server"

rm -rf "$MACOS_BUILD_DIR"
meson setup "$MACOS_BUILD_DIR" \
    --pkg-config-path="$DEPS_INSTALL_DIR/lib/pkgconfig" \
    -Dc_args="-I$DEPS_INSTALL_DIR/include" \
    -Dc_link_args="-L$DEPS_INSTALL_DIR/lib" \
    --buildtype=release \
    --strip \
    -Db_lto=true \
    -Dcompile_server=false \
    -Dportable=true \
    -Dstatic=true
ninja -C "$MACOS_BUILD_DIR"

# Group intermediate outputs into a 'dist' directory
mkdir -p "$MACOS_BUILD_DIR/dist"
cp "$MACOS_BUILD_DIR"/app/scrcpy "$MACOS_BUILD_DIR/dist/"
cp app/data/icon.png "$MACOS_BUILD_DIR/dist/"
cp app/scrcpy.1 "$MACOS_BUILD_DIR/dist/"
cp -r "$ADB_INSTALL_DIR"/. "$MACOS_BUILD_DIR/dist/"
if [ -f "$SERVER_BUILD_DIR/server/scrcpy-server" ]; then
    cp "$SERVER_BUILD_DIR/server/scrcpy-server" "$MACOS_BUILD_DIR/dist/"
else
    echo "WARN: scrcpy-server not found at $SERVER_BUILD_DIR/server/scrcpy-server" >&2
fi
cp tools/launcher/scrcpy-launcher.js "$MACOS_BUILD_DIR/dist/scrcpy-launcher"
cp -R tools/launcher/macos/Scrcpy.app "$MACOS_BUILD_DIR/dist/"
mkdir -p "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS"
cp "$MACOS_BUILD_DIR/dist/scrcpy" "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS/scrcpy"
if [ -f "$MACOS_BUILD_DIR/dist/scrcpy-server" ]; then
    cp "$MACOS_BUILD_DIR/dist/scrcpy-server" "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS/scrcpy-server"
fi
cp -R "$ADB_INSTALL_DIR"/. "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS/"
LAUNCHER_PATH="$MACOS_BUILD_DIR/dist/scrcpy-launcher"
if [ -f "$LAUNCHER_PATH" ]; then
    TMP_LAUNCHER="$MACOS_BUILD_DIR/dist/.scrcpy-launcher.tmp"
    # 保证 shebang 在首行并统一 LF（去掉任何前置注释/头部）
    awk 'BEGIN{seen=0} /^#!/ {seen=1} {if(seen) print $0}' "$LAUNCHER_PATH" > "$TMP_LAUNCHER"
    if [ -s "$TMP_LAUNCHER" ]; then
        mv "$TMP_LAUNCHER" "$LAUNCHER_PATH"
    else
        rm -f "$TMP_LAUNCHER"
    fi
fi
chmod +x "$MACOS_BUILD_DIR/dist/scrcpy-launcher"
if [ -f "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS/scrcpy-server" ]; then
    chmod +x "$MACOS_BUILD_DIR/dist/Scrcpy.app/Contents/MacOS/scrcpy-server"
fi
