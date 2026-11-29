#!/bin/sh
# Vendors Wuffs's single-file C release into third_party/wuffs (spec 068 research R1).
#
#   tools/vendor_wuffs.sh TAG COMMIT   fetch release/c/wuffs-v0.4.c and the licenses at COMMIT of
#                                      github.com/google/wuffs (TAG names it), write VENDOR.md
#   tools/vendor_wuffs.sh --verify     check the kept files against VENDOR.md
#
# The file is kept unmodified; configuration is the macros in src/image_wuffs.c.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=$ROOT/third_party/wuffs
FILES="wuffs-v0.4.c LICENSE LICENSE-APACHE LICENSE-MIT"

if [ "${1:-}" = --verify ]; then
    for f in $FILES; do
        want=$(sed -n "s/^- \`$f\` sha256 \([0-9a-f]*\)$/\1/p" "$DEST/VENDOR.md")
        got=$(sha256sum "$DEST/$f" | cut -d' ' -f1)
        [ "$want" = "$got" ] || { echo "vendor_wuffs: $f differs from VENDOR.md" >&2; exit 1; }
    done
    echo "vendor_wuffs: files match VENDOR.md"
    exit 0
fi

TAG=$1
COMMIT=$2
BASE=https://raw.githubusercontent.com/google/wuffs/$COMMIT
mkdir -p "$DEST"
curl -fsSL -o "$DEST/wuffs-v0.4.c" "$BASE/release/c/wuffs-v0.4.c"
for f in LICENSE LICENSE-APACHE LICENSE-MIT; do curl -fsSL -o "$DEST/$f" "$BASE/$f"; done
VERSION=$(sed -n 's/^#define WUFFS_VERSION_STRING "\(.*\)"$/\1/p' "$DEST/wuffs-v0.4.c")

{
    echo "# Wuffs $TAG (vendored)"
    echo
    echo "Pinned by \`tools/vendor_wuffs.sh $TAG $COMMIT\` (spec 068 research R1)."
    echo
    echo "- Source: <https://github.com/google/wuffs>, \`release/c/wuffs-v0.4.c\`"
    echo "- Tag \`$TAG\`, commit \`$COMMIT\`; the file's own version string is \`$VERSION\`."
    echo "  The 0.4 line has no stable release yet (0.3, the stable line, has no JPEG decoder), so the pin"
    echo "  is a tag and its commit (constitution, Implementation Constraints)."
    echo "- License: Apache-2.0 or MIT, at the user's choice (\`LICENSE\`, \`LICENSE-APACHE\`, \`LICENSE-MIT\`)."
    echo "- Security fixes: <https://github.com/google/wuffs/releases> and the repository's commit log; a"
    echo "  release that fixes a vulnerability in the JPEG, PNG, zlib or deflate decoders is applied in the"
    echo "  spec cycle in which it appears."
    echo
    echo "## Kept files (unmodified)"
    echo
    for f in $FILES; do echo "- \`$f\` sha256 $(sha256sum "$DEST/$f" | cut -d' ' -f1)"; done
    echo
    echo "## Compile options"
    echo
    echo "The macros at the top of \`src/image_wuffs.c\`: static functions, no CPU-specific code, the"
    echo "modules ADLER32, BASE, CRC32, DEFLATE, JPEG, PNG and ZLIB, and the destination pixel formats RGB"
    echo "and RGBA (not premultiplied) only. Built with \`IMG_FLAGS\` in the Makefile."
} > "$DEST/VENDOR.md"
echo "vendor_wuffs: Wuffs $VERSION in $DEST"
