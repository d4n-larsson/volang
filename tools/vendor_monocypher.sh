#!/bin/sh
# Vendors Monocypher's Ed25519 into third_party/monocypher (spec 126).
#
#   tools/vendor_monocypher.sh VERSION SHA512   fetch monocypher-VERSION.tar.gz from monocypher.org, check
#                                               its published SHA-512, keep the core and the optional
#                                               Ed25519 files, write VENDOR.md
#   tools/vendor_monocypher.sh --verify         check the kept files against VENDOR.md
#
# SHA512 is the line at monocypher.org/download/monocypher-VERSION.tar.gz.sha512. The files are kept
# unmodified; vo calls them from src/crypto.c.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=$ROOT/third_party/monocypher
FILES="monocypher.c monocypher.h monocypher-ed25519.c monocypher-ed25519.h LICENCE.md"

if [ "${1:-}" = --verify ]; then
    for f in $FILES; do
        want=$(sed -n "s/^- \`$f\` sha256 \([0-9a-f]*\)$/\1/p" "$DEST/VENDOR.md")
        got=$(sha256sum "$DEST/$f" | cut -d' ' -f1)
        [ "$want" = "$got" ] || { echo "vendor_monocypher: $f differs from VENDOR.md" >&2; exit 1; }
    done
    echo "vendor_monocypher: files match VENDOR.md"
    exit 0
fi

VERSION=$1
SHA512=$2
URL=https://monocypher.org/download/monocypher-$VERSION.tar.gz
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
curl -fsSL -o "$TMP/a.tar.gz" "$URL"
GOT=$(sha512sum "$TMP/a.tar.gz" | cut -d' ' -f1)
[ "$GOT" = "$SHA512" ] || { echo "SHA-512 mismatch for $URL: $GOT" >&2; exit 1; }
tar -xzf "$TMP/a.tar.gz" -C "$TMP"
SRC=$TMP/monocypher-$VERSION
mkdir -p "$DEST"
cp "$SRC/src/monocypher.c" "$SRC/src/monocypher.h" "$SRC/src/optional/monocypher-ed25519.c" \
    "$SRC/src/optional/monocypher-ed25519.h" "$SRC/LICENCE.md" "$DEST/"

{
    echo "# Monocypher $VERSION (vendored)"
    echo
    echo "Pinned by \`tools/vendor_monocypher.sh $VERSION $SHA512\` (spec 126)."
    echo
    echo "- Source: <$URL> (the same archive as the GitHub release LoupVaillant/Monocypher $VERSION)"
    echo "- Archive SHA-512 (as published next to it on monocypher.org): \`$SHA512\`"
    echo "- License: CC0-1.0 (public domain dedication), or BSD-2-Clause at the user's choice; vo uses CC0."
    echo "  See \`LICENCE.md\`."
    echo "- Used for: Ed25519 (RFC 8032) signing in std.crypto, through \`crypto_ed25519_key_pair\`,"
    echo "  \`crypto_ed25519_sign\` and \`crypto_ed25519_check\`; and XChaCha20-Poly1305 for \`seal\` and \`unseal\`"
    echo "  (spec 150), through \`crypto_aead_lock\` and \`crypto_aead_unlock\` (src/crypto.c). The rest of the"
    echo "  library is compiled but not called."
    echo "- Security: <https://monocypher.org/> and the GitHub releases; a release that fixes a vulnerability"
    echo "  is applied in the spec cycle in which it appears (constitution, Implementation Constraints)."
    echo
    echo "## Kept files (unmodified)"
    echo
    echo "\`monocypher-ed25519.c\` and \`.h\` come from \`src/optional/\`; the others from \`src/\` and the top."
    echo
    for f in $FILES; do echo "- \`$f\` sha256 $(sha256sum "$DEST/$f" | cut -d' ' -f1)"; done
} > "$DEST/VENDOR.md"
echo "vendor_monocypher: Monocypher $VERSION in $DEST"
