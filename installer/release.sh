#!/bin/sh
# Sublime7 installers built locally on Linux. Releases come from .github/workflows/release.yml;
# this is the offline fallback (macOS as a zip with an install script, since pkgbuild needs a Mac)
# Copyright (C) 2026 chmaha, GPL-3.0-or-later
#
# Expects these build folders (see NOTES.md, Installers):
#   build/linux       native release build
#   build/win64       clang-cl + xwin cross build
#   build/mac-arm64   osxcross arm64 build
#   build/mac-x86_64  osxcross x86_64 build
# Writes build/installer/Sublime7-<version>-{linux-x86_64.tar.gz,windows-x64.exe,macos.zip}

set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
version=${VERSION:-$(sed -n 's/^project(SUBLIME7 VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")}
out="$root/build/installer"
rel=Sublime7_artefacts/Release
manual="$root/docs/Sublime7-Manual.pdf"
lipo=${LIPO:-$HOME/osxcross/target/bin/aarch64-apple-darwin23.5-lipo}
rcodesign=${RCODESIGN:-$HOME/.local/bin/rcodesign}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for b in build/linux build/win64 build/mac-arm64 build/mac-x86_64; do
    if [ -f "$root/$b/CMakeCache.txt" ] && grep -q "^SUBLIME7_PRIVATE_SKIN:BOOL=ON" "$root/$b/CMakeCache.txt"; then
        echo "refusing to package: $b is a private build" >&2
        exit 1
    fi
done
mkdir -p "$out"

common()
{
    cp "$root/LICENSE" "$1/LICENSE.txt"
    cp "$root/THIRD_PARTY_NOTICES.md" "$1/"
    if [ -f "$manual" ]; then cp "$manual" "$1/Sublime7 Manual.pdf"; fi
    cp "$root/resources/vapor/Vapor7.irdata" "$1/"
    mkdir -p "$1/licenses/fonts" "$1/licenses/JUCE" "$1/licenses/clap-juce-extensions" "$1/licenses/clap"
    for f in doto fira leaguespartan; do cp "$root/resources/fonts/$f/OFL.txt" "$1/licenses/fonts/$f-OFL.txt"; done
    cp "$root/resources/fonts/liberation/LICENSE" "$1/licenses/fonts/liberation-LICENSE.txt"
    cp "$root/libs/JUCE/LICENSE.md" "$1/licenses/JUCE/"
    cp "$root/libs/clap-juce-extensions/LICENSE.md" "$1/licenses/clap-juce-extensions/"
    cp "$root/libs/clap-juce-extensions/clap-libs/clap/LICENSE" "$1/licenses/clap/LICENSE.txt"
}

# Linux
if [ -d "$root/build/linux/$rel" ]; then
    rm -f "$out/Sublime7-$version-linux-x86_64.sh"
    sh "$root/installer/package.sh" linux "$root/build/linux/$rel" "$out"
fi

# Windows
if [ -d "$root/build/win64/$rel" ]; then
    sh "$root/installer/package.sh" windows "$root/build/win64/$rel" "$out"
fi

# macOS
if [ -d "$root/build/mac-arm64/$rel" ] && [ -d "$root/build/mac-x86_64/$rel" ]; then
    s="$work/macos/Sublime7-$version"
    mkdir -p "$s"
    for b in "VST3/Sublime7.vst3" "AU/Sublime7.component" "CLAP/Sublime7.clap"; do
        name=$(basename "$b")
        cp -R "$root/build/mac-arm64/$rel/$b" "$s/$name"
        rm -rf "$s/$name/Contents/_CodeSignature"
        "$lipo" -create "$root/build/mac-arm64/$rel/$b/Contents/MacOS/Sublime7" "$root/build/mac-x86_64/$rel/$b/Contents/MacOS/Sublime7" \
            -output "$s/$name/Contents/MacOS/Sublime7"
        "$rcodesign" sign "$s/$name" >/dev/null
    done
    common "$s"
    sed "s/@VERSION@/$version/" "$root/installer/macos/Install Sublime7.command" > "$s/Install Sublime7.command"
    chmod +x "$s/Install Sublime7.command"
    t="$out/Sublime7-$version-macos.zip"
    rm -f "$t"
    (cd "$work/macos" && zip -q -r -y "$t" "Sublime7-$version")
    echo "$t"
fi
