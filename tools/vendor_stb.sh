#!/bin/sh
# Vendors stb_image_write.h into third_party/stb (spec 068 research R2).
#
#   tools/vendor_stb.sh COMMIT    fetch stb_image_write.h at COMMIT of github.com/nothings/stb, write VENDOR.md
#   tools/vendor_stb.sh --verify  check the kept file against VENDOR.md
#
# The file is kept unmodified; configuration is the macros in src/image_stbw.c.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=$ROOT/third_party/stb
F=stb_image_write.h

if [ "${1:-}" = --verify ]; then
    want=$(sed -n "s/^- \`$F\` sha256 \([0-9a-f]*\)$/\1/p" "$DEST/VENDOR.md")
    got=$(sha256sum "$DEST/$F" | cut -d' ' -f1)
    [ "$want" = "$got" ] || { echo "vendor_stb: $F differs from VENDOR.md" >&2; exit 1; }
    echo "vendor_stb: file matches VENDOR.md"
    exit 0
fi

COMMIT=$1
mkdir -p "$DEST"
curl -fsSL -o "$DEST/$F" "https://raw.githubusercontent.com/nothings/stb/$COMMIT/$F"
VERSION=$(sed -n '1s/^.*stb_image_write - \(v[0-9.]*\) .*$/\1/p' "$DEST/$F")

{
    echo "# stb_image_write $VERSION (vendored)"
    echo
    echo "Pinned by \`tools/vendor_stb.sh $COMMIT\` (spec 068 research R2)."
    echo
    echo "- Source: <https://github.com/nothings/stb>, \`$F\`, commit \`$COMMIT\` (the project publishes no"
    echo "  releases, so the pin is a commit: constitution, Implementation Constraints)."
    echo "- License: public domain (or MIT, at the user's choice). From the end of the file:"
    echo
    L=$(grep -n 'ALTERNATIVE B - Public Domain' "$DEST/$F" | head -1 | cut -d: -f1)
    sed -n "${L},$((L + 9))p" "$DEST/$F" | sed 's/^/  > /'
    echo
    echo "- Security: the encoder only ever sees pixel buffers vo made; fixes are followed in the"
    echo "  repository's commit log."
    echo
    echo "## Kept files (unmodified)"
    echo
    echo "- \`$F\` sha256 $(sha256sum "$DEST/$F" | cut -d' ' -f1)"
    echo
    echo "## Compile options"
    echo
    echo "The macros at the top of \`src/image_stbw.c\`: static, no stdio, no assert, allocation from the"
    echo "image work area. Built with \`IMG_FLAGS\` in the Makefile."
} > "$DEST/VENDOR.md"
echo "vendor_stb: stb_image_write $VERSION in $DEST"
