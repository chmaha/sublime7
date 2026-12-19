#!/bin/sh
# Sublime7 installer for one system, from a release build
# Copyright (C) 2026 chmaha, GPL-3.0-or-later
#
#   sh installer/package.sh linux|windows|macos <Release artefacts folder> <output folder>
#
# linux   -> Sublime7-<version>-linux-x86_64.tar.gz (folder with install.sh)
# windows -> Sublime7-<version>-windows-x64.exe (NSIS, needs makensis)
# macos   -> Sublime7-<version>-macos.pkg (on macOS: pkgbuild, productbuild, codesign; universal binaries expected)

set -eu

[ $# -eq 3 ] || { sed -n 4,9p "$0" >&2; exit 1; }
os=$1
rel=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
root=$(cd "$(dirname "$0")/.." && pwd)
version=${VERSION:-$(sed -n 's/^project(SUBLIME7 VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

common()
{
    cp "$root/LICENSE" "$1/LICENSE.txt"
    cp "$root/THIRD_PARTY_NOTICES.md" "$1/"
    cp "$root/docs/Sublime7-Manual.pdf" "$1/Sublime7 Manual.pdf"
    cp "$root/resources/vapor/Vapor7.irdata" "$1/"
    mkdir -p "$1/licenses/fonts" "$1/licenses/JUCE" "$1/licenses/clap-juce-extensions" "$1/licenses/clap"
    for f in doto fira leaguespartan; do cp "$root/resources/fonts/$f/OFL.txt" "$1/licenses/fonts/$f-OFL.txt"; done
    cp "$root/resources/fonts/liberation/LICENSE" "$1/licenses/fonts/liberation-LICENSE.txt"
    cp "$root/libs/JUCE/LICENSE.md" "$1/licenses/JUCE/"
    cp "$root/libs/clap-juce-extensions/LICENSE.md" "$1/licenses/clap-juce-extensions/"
    cp "$root/libs/clap-juce-extensions/clap-libs/clap/LICENSE" "$1/licenses/clap/LICENSE.txt"
}

case "$os" in
linux)
    name="Sublime7-$version-linux-x86_64"
    s="$work/$name"
    mkdir -p "$s"
    cp -R "$rel/VST3/Sublime7.vst3" "$s/"
    cp "$rel/CLAP/Sublime7.clap" "$s/"
    strip --strip-unneeded "$s/Sublime7.clap" "$s/Sublime7.vst3/Contents/x86_64-linux/Sublime7.so"
    common "$s"
    sed "s/@VERSION@/$version/" "$root/installer/linux/install.sh" > "$s/install.sh"
    chmod 755 "$s/install.sh"
    t="$out/$name.tar.gz"
    (cd "$work" && tar -c -f - --owner=0 --group=0 "$name" | gzip -9 > "$t")
    ;;
windows)
    s="$work/windows"
    mkdir -p "$s"
    cp -R "$rel/VST3/Sublime7.vst3" "$s/"
    cp "$rel/CLAP/Sublime7.clap" "$s/"
    common "$s"
    t="$out/Sublime7-$version-windows-x64.exe"
    nsi="$root/installer/windows/Sublime7.nsi"
    if command -v cygpath >/dev/null 2>&1; then
        s=$(cygpath -w "$s"); t=$(cygpath -w "$t"); nsi=$(cygpath -w "$nsi")
    fi
    MSYS_NO_PATHCONV=1 makensis -V2 -DVERSION="$version" -DSTAGE="$s" -DOUTFILE="$t" "$nsi"
    ;;
macos)
    s="$work/macos"
    mkdir -p "$s/vst3" "$s/clap" "$s/au" "$s/data" "$s/pkgs" "$s/res"
    cp -R "$rel/VST3/Sublime7.vst3" "$s/vst3/"
    cp -R "$rel/CLAP/Sublime7.clap" "$s/clap/"
    cp -R "$rel/AU/Sublime7.component" "$s/au/"
    for b in "$s/vst3/Sublime7.vst3" "$s/clap/Sublime7.clap" "$s/au/Sublime7.component"; do
        lipo -archs "$b/Contents/MacOS/Sublime7"
        codesign --force --sign - --timestamp=none "$b"
    done
    common "$s/data"
    for c in vst3:VST3 clap:CLAP au:Components; do
        dir=${c%%:*}
        plist="$s/$dir.plist"
        pkgbuild --analyze --root "$s/$dir" "$plist" >/dev/null
        n=0
        while /usr/libexec/PlistBuddy -c "Print :$n" "$plist" >/dev/null 2>&1; do
            /usr/libexec/PlistBuddy -c "Delete :$n:BundleIsRelocatable" "$plist" >/dev/null 2>&1 || true
            /usr/libexec/PlistBuddy -c "Add :$n:BundleIsRelocatable bool false" "$plist"
            n=$((n + 1))
        done
        pkgbuild --quiet --root "$s/$dir" --component-plist "$plist" --identifier "com.github.chmaha.sublime7.$dir" \
            --version "$version" --install-location "/Library/Audio/Plug-Ins/${c#*:}" "$s/pkgs/$dir.pkg"
    done
    pkgbuild --quiet --root "$s/data" --identifier com.github.chmaha.sublime7.data --version "$version" \
        --install-location "/Library/Application Support/Sublime7" "$s/pkgs/data.pkg"
    cp "$root/LICENSE" "$s/res/LICENSE.txt"
    cat > "$s/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Sublime7 $version</title>
    <license file="LICENSE.txt"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <os-version min="10.15"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="clap"/>
        <line choice="au"/>
        <line choice="data"/>
    </choices-outline>
    <choice id="vst3" title="VST3 plug-in"><pkg-ref id="com.github.chmaha.sublime7.vst3"/></choice>
    <choice id="clap" title="CLAP plug-in"><pkg-ref id="com.github.chmaha.sublime7.clap"/></choice>
    <choice id="au" title="Audio Unit plug-in"><pkg-ref id="com.github.chmaha.sublime7.au"/></choice>
    <choice id="data" title="Vapor7 programs, manual and licences" enabled="false"><pkg-ref id="com.github.chmaha.sublime7.data"/></choice>
    <pkg-ref id="com.github.chmaha.sublime7.vst3" version="$version">vst3.pkg</pkg-ref>
    <pkg-ref id="com.github.chmaha.sublime7.clap" version="$version">clap.pkg</pkg-ref>
    <pkg-ref id="com.github.chmaha.sublime7.au" version="$version">au.pkg</pkg-ref>
    <pkg-ref id="com.github.chmaha.sublime7.data" version="$version">data.pkg</pkg-ref>
</installer-gui-script>
EOF
    t="$out/Sublime7-$version-macos.pkg"
    productbuild --quiet --distribution "$s/distribution.xml" --package-path "$s/pkgs" --resources "$s/res" "$t"
    ;;
*)
    echo "unknown system: $os" >&2
    exit 1
    ;;
esac
echo "$t"
