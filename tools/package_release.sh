#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# package_release.sh LABEL - the release's packages into dist/, after
# tools/build_all.sh (docs/build.md "Releases"):
#
#   dist/w98sb-LABEL.zip    the kit (make kit with W98SB_BUILD set the same way)
#
# LABEL is the version of win98/include/version.h plus $W98SB_BUILD (empty
# for a numbered release, "-dev.<UTC time>.g<commit>" for a development
# build). The source archive is tools/source_archive.sh's (it needs git).
set -eu
cd "$(dirname "$0")/.."
LABEL=${1:?usage: package_release.sh LABEL}
VER=$(sed -n 's/^#define W98SB_VERSION_STR *"\([^"]*\)".*/\1/p' win98/include/version.h)
[ "$LABEL" = "$VER${W98SB_BUILD:-}" ] || {
  echo "package_release.sh: label $LABEL is not version.h's $VER plus W98SB_BUILD (${W98SB_BUILD:-empty})" >&2; exit 1; }
KIT=build/w98sb-$LABEL.zip
[ -f "$KIT" ] || { echo "package_release.sh: no $KIT (tools/build_all.sh with the same W98SB_BUILD)" >&2; exit 1; }
mkdir -p dist
rm -f dist/w98sb-*.zip
cp "$KIT" dist/
ls -l dist
