#!/bin/sh
# Sublime7 PDF manual: docs/manual/manual.src.html -> docs/Sublime7-Manual.pdf (needs WeasyPrint)
# Copyright (C) 2026 chmaha, GPL-3.0-or-later

set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^project(SUBLIME7 VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
weasyprint=${WEASYPRINT:-weasyprint}
html="$root/docs/manual/manual.html"
marks=$(grep -o '<span class="mark" data-n="[0-9]*" style="[^"]*">[0-9]*</span>' "$root/docs/index.html" | sed 's/^/  /')
awk -v v="$version" -v m="$marks" '{ gsub(/@VERSION@/, v); if ($0 ~ /@MARKS@/) print m; else print }' "$root/docs/manual/manual.src.html" > "$html"
"$weasyprint" "$html" "$root/docs/Sublime7-Manual.pdf"
rm -f "$html"
echo "$root/docs/Sublime7-Manual.pdf"
