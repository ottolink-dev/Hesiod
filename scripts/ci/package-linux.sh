#!/usr/bin/env bash
set -euo pipefail
source_dir=$(realpath "$1")
mkdir -p "$2"
out_dir=$(realpath "$2")
tools_dir=$(mktemp -d)
trap 'rm -rf "$tools_dir"' EXIT
cd "$tools_dir"
# Immutable release asset IDs with checksums; fail closed if upstream removes them.
gh api repos/linuxdeploy/linuxdeploy/releases/assets/313839329 -H 'Accept: application/octet-stream' > linuxdeploy-x86_64.AppImage
gh api repos/linuxdeploy/linuxdeploy-plugin-qt/releases/assets/228957072 -H 'Accept: application/octet-stream' > linuxdeploy-plugin-qt-x86_64.AppImage
sha256sum --check <<'CHECKSUMS'
c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d  linuxdeploy-x86_64.AppImage
15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724  linuxdeploy-plugin-qt-x86_64.AppImage
CHECKSUMS
chmod +x ./*.AppImage
export APPIMAGE_EXTRACT_AND_RUN=1
export QMAKE="${QT_ROOT_DIR:?Qt installation missing}/bin/qmake"
export PATH="$tools_dir:$PATH"
./linuxdeploy-x86_64.AppImage --appdir AppDir \
  --executable "$source_dir/build/bin/hesiod" --plugin qt --output appimage \
  --desktop-file "$source_dir/scripts/generate_appimage/hesiod.desktop" \
  --icon-file "$source_dir/scripts/generate_appimage/icon_hesiod.png"
mkdir package
cp hesiod-x86_64.AppImage package/hesiod.AppImage
cp "$source_dir/LICENSE" package/LICENSE
cp -a "$source_dir/build/bin/data" package/data
printf '%s\n' "${SOURCE_SHA:?Source revision missing}" > package/SOURCE.txt
# Test that the packaged executable and its libraries can be loaded.
(cd package && QT_QPA_PLATFORM=offscreen ./hesiod.AppImage --help)
(cd package && zip -qr "$out_dir/hesiod-linux-x86_64.zip" .)
