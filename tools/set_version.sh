#!/bin/sh
# tools/set_version.sh X.Y.Z[-dev]: writes the version everywhere it stands (spec 170, D7). Before a release X.Y.Z, and right
# after it with the next minor version and -dev. README.md, docs/stability.md and the top of site/docs/start/install.md
# name the last release, so they change only for a release.
set -e
cd "$(dirname "$0")/.."
new=$1
echo "$new" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+(-dev)?$' || { echo "usage: tools/set_version.sh X.Y.Z[-dev]" >&2; exit 64; }
old=$(sed -n 's/^#define VO_VERSION "\([^"]*\)".*/\1/p' src/vo.h)
[ -n "$old" ] || { echo "no VO_VERSION in src/vo.h" >&2; exit 1; }
any='[0-9][0-9.]*[0-9]\(-dev\)\{0,1\}'
sed -i "s/^#define VO_VERSION \"[^\"]*\"/#define VO_VERSION \"$new\"/" src/vo.h
sed -i "s/^vo $any schema/vo $new schema/; s/\"version\":\"$any\"/\"version\":\"$new\"/; s/semantic version (\`$any\`)/semantic version (\`$new\`)/" \
    site/docs/tools/version.md site/docs/start/install.md tests/cases/cli/version.out tests/cases/cli/version_json.out tests/cases/build/options/expected/out
case $new in
*-dev) ;;
*)
    sed -i "s/^vo $any, output schema/vo $new, output schema/" README.md
    sed -i "s/^vo is at version $any with/vo is at version $new with/" docs/stability.md
    sed -i "s/^installed vo $any schema/installed vo $new schema/" site/docs/start/install.md
    ;;
esac
echo "$old -> $new"
git grep -n "$(echo "$old" | sed 's/\./\\./g')" -- . ':!CHANGELOG.md' ':!specs' ':!docs/roadmap.md' ':!third_party' || true
