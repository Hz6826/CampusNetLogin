#!/bin/bash
set -euo pipefail

format=dmg
if [[ "${1:-}" == --zip ]]; then
    format=zip
    shift
fi
if [[ $# -gt 1 || "${1:-}" == -* ]]; then
    echo "用法：$0 [--zip] [版本号]" >&2
    exit 1
fi

if [[ "$(uname -s)-$(uname -m)" != Darwin-arm64 ]]; then
    echo "请在 Apple Silicon Mac 上运行打包脚本。" >&2
    exit 1
fi

root=$(cd "$(dirname "$0")/../.." && pwd)
output="$root/build/macos-package"
qt_base=$(brew --prefix qtbase)
qt_svg=$(brew --prefix qtsvg)
qt_version=$("$qt_base/bin/qmake" -query QT_VERSION)
minimum_macos=26.0

mkdir -p "$output"
stage=$(mktemp -d "$output/staging.XXXXXX")
trap 'rm -rf "$stage"' EXIT

cmake -S "$root" -B "$output/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$minimum_macos" \
    -DCMAKE_PREFIX_PATH="$(brew --prefix)" \
    -DQt6_DIR="$qt_base/lib/cmake/Qt6" \
    -DQt6Svg_DIR="$qt_svg/lib/cmake/Qt6Svg" \
    -DAPP_VERSION="${1:-2.0.0}"
cmake --build "$output/build" --parallel

payload="$stage/payload"
mkdir "$payload"
app="$payload/CampusNetLogin.app"
ditto "$output/build/bin/CampusNetLogin.app" "$app"
"$qt_base/bin/macdeployqt" "$app" -no-codesign -verbose=1

resources="$app/Contents/Resources"
licenses="$resources/LICENSES"
mkdir -p "$licenses/Qt"
cp "$root/packaging/LICENSES/MIT.txt" "$licenses/MIT.txt"
for name in LGPL-3.0-only GPL-3.0-only; do
    curl --fail --silent --show-error --location --retry 2 \
        "https://raw.githubusercontent.com/qt/qtbase/v$qt_version/LICENSES/$name.txt" \
        -o "$licenses/Qt/$name.txt"
done
cp "$qt_base/.brew/qtbase.rb" "$licenses/Qt/Homebrew-qtbase.rb"
cp "$qt_svg/.brew/qtsvg.rb" "$licenses/Qt/Homebrew-qtsvg.rb"
cat > "$licenses/NOTICE.txt" <<NOTICE
校园网络助手使用 MIT 许可，见 MIT.txt。
本应用动态链接 Qt ${qt_version}，按 GNU LGPL v3 分发，许可文本见 Qt/。
Qt 源代码：https://download.qt.io/official_releases/qt/${qt_version%.*}/$qt_version/submodules/
Qt 目录中也附有 Homebrew 构建配方。
NOTICE
printf '[Paths]\nPlugins = PlugIns\n' > "$resources/qt.conf"

test "$(plutil -extract LSMinimumSystemVersion raw "$app/Contents/Info.plist")" = "$minimum_macos"
test -f "$resources/AppIcon.icns"
test -f "$app/Contents/PlugIns/platforms/libqcocoa.dylib"

# macdeployqt 可能保留间接依赖 QtDBus 自身的 Homebrew 安装名。
qt_dbus="$app/Contents/Frameworks/QtDBus.framework/Versions/A/QtDBus"
if [[ -f "$qt_dbus" ]] && otool -D "$qt_dbus" | grep -q '^/'; then
    install_name_tool -id '@rpath/QtDBus.framework/Versions/A/QtDBus' "$qt_dbus"
fi

find "$app/Contents" -type f -print0 | while IFS= read -r -d '' binary; do
    if [[ "$(file -b "$binary")" != *Mach-O* ]]; then continue; fi
    if [[ "$(lipo -archs "$binary")" != arm64 ]]; then
        echo "包内文件不是 arm64：$binary" >&2
        exit 1
    fi
    if ! otool -L "$binary" | awk 'NR > 1 && $1 ~ /^\// && $1 !~ /^\/(usr\/lib|System\/Library)\// { print; failed=1 } END { exit failed }'; then
        echo "包内文件引用了外部动态库：$binary" >&2
        exit 1
    fi
    required=$(vtool -show-build "$binary" | awk '$1 == "minos" {print $2}')
    if [[ "$(printf '%s\n' "$minimum_macos" "$required" | sort -V | tail -1)" != "$minimum_macos" ]]; then
        echo "包内文件需要更高的 macOS 版本：$binary（$required）" >&2
        exit 1
    fi
done

codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

archive="CampusNetLogin-macOS-arm64.$format"
if [[ "$format" == zip ]]; then
    ditto -c -k --keepParent "$app" "$stage/$archive"
else
    ln -s /Applications "$payload/Applications"
    hdiutil create -srcfolder "$payload" -volname "校园网络助手" -format UDZO "$stage/$archive"
fi
mv -f "$stage/$archive" "$output/$archive"
echo "$output/${archive}（macOS $minimum_macos 或更新版本）"
