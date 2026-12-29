#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# kit.sh - the W98SB kit for end users (docs/build.md "The installer and the kit"), from
# what `make` built: `make kit`.
#
#   build/kit/W98SBKIT/       the folder to copy to a Windows 98 PC (8.3 names;
#                             not W98SB: unzipped to C:\ it would be the INF's target)
#   build/w98sb-<label>.zip   the same folder as one file
#
# <label> is the version of win98/include/version.h, followed by $W98SB_BUILD
# when that is set (a development build: "-dev.<UTC time>.g<commit>", set by
# the release workflow). The label shows in README.TXT's version line and in
# VERSION.TXT; the binaries keep the numeric version. Text files get CR LF
# line ends (Notepad, the DOS prompt).
set -eu
cd "$(dirname "$0")/.."
VER=$(sed -n 's/^#define W98SB_VERSION_STR *"\([^"]*\)".*/\1/p' win98/include/version.h)
[ -n "$VER" ] || { echo "kit.sh: no W98SB_VERSION_STR in win98/include/version.h" >&2; exit 1; }
LABEL=$VER${W98SB_BUILD:-}
OUT=build/kit
K=$OUT/W98SBKIT
ZIP=build/w98sb-$LABEL.zip
rm -rf "$OUT" build/w98sb-*.zip
mkdir -p "$K/TEST"

bin() {     # source, name in the kit
  [ -f "$1" ] || { echo "kit.sh: missing $1 (run make)" >&2; exit 1; }
  cp "$1" "$K/$2"
}
txt() {     # source (- for stdin), name in the kit: CR LF line ends
  if [ "$1" = - ]; then sed 's/\r*$/\r/' > "$K/$2"; else sed 's/\r*$/\r/' "$1" > "$K/$2"; fi
}

bin build/win98/W98SB.VXD             W98SB.VXD
bin build/win98/W98SBH.EXE            W98SBH.EXE
bin build/win98/W98SBUI.DLL           W98SBUI.DLL
txt install/W98SB.INF                 W98SB.INF
# README.TXT: README.md down to its kit-end marker (the rest is for developers),
# the development label in its version line
# the picture's line and the empty line after it are not for a text file
sed '/^<!-- kit-end/,$d' README.md | sed '/^!\[/,+1d' \
  | sed "1,12s/Version $VER\([^-0-9]\)/Version $LABEL\1/" | txt - README.TXT
txt INSTALL.md                        INSTALL.TXT
txt RELEASE-NOTES.md                  RELNOTES.TXT
txt docs/settings.md                  SETTINGS.TXT
txt LICENSE                           LICENSE.TXT
# the copyright notices exactly as in Nuked OPL3's own files, never typed by hand
NUKED_COPYRIGHT=$(grep -h '^ \* Copyright (C)' win98/helper/nuked/*.[ch] | sed 's/^ \* //' | sort -u)
[ -n "$NUKED_COPYRIGHT" ] || { echo "kit.sh: no copyright notice found in win98/helper/nuked" >&2; exit 1; }
{ cat <<EOF
Nuked OPL3, the OPL3 emulation inside W98SBH.EXE
================================================

W98SBH.EXE contains Nuked-OPL3-fast by Tony Gies, a faster version of
Nuked OPL3 by Nuke.YKT (opl3.c, opl3.h and wf_rom.h), unmodified,
under the GNU Lesser General Public License 2.1 or later. Its text
follows.

Copyright notices of Nuked OPL3, as in its source files:
$NUKED_COPYRIGHT

Version and origin: $(sed -n '1,4p' win98/helper/nuked/README.md | tr '\n' ' ' | sed 's/`//g; s/ *$//')

The complete source of W98SBH.EXE, Nuked OPL3 included, is W98SB's source
archive w98sb-$LABEL-source.tar.gz, published next to this kit on the
project's release page, https://github.com/oblakhh/W98SB/releases, and
its public repository, https://github.com/oblakhh/W98SB. W98SB's own part
is under the MIT license (LICENSE.TXT).
You may change Nuked OPL3 and build W98SBH.EXE again from that source
(docs/build.md in it).

EOF
  cat win98/helper/nuked/LICENSE; } | txt - NUKEDOPL.TXT
{ printf 'W98SB %s\n' "$LABEL"
  printf 'commit %s%s\n' "$(git -c safe.directory='*' rev-parse --short HEAD 2>/dev/null || echo unknown)" \
    "$(git -c safe.directory='*' diff --quiet HEAD -- 2>/dev/null || echo ' (with uncommitted changes)')"
  for f in W98SB.VXD W98SBH.EXE W98SBUI.DLL; do
    printf '%s %s\n' "$f" "$(sha256sum "build/win98/$f" | cut -d' ' -f1)"
  done; } | txt - VERSION.TXT

bin build/dos/sbtest/SBTEST.EXE     TEST/SBTEST.EXE
bin build/dos/sbtest/SBTEST32.EXE   TEST/SBTEST32.EXE
bin build/dos/sbtest/DOS4GW.EXE     TEST/DOS4GW.EXE
bin build/dos/fmtest/FMTEST.EXE       TEST/FMTEST.EXE
txt install/SBHTEST.BAT               TEST/SBHTEST.BAT
txt install/DOS4GW.TXT                TEST/DOS4GW.TXT

# a stable zip: sorted names, fixed times (the commit's), no extra attributes
export TZ=UTC
T=$(git -c safe.directory='*' log -1 --format=%cd --date=format-local:%Y%m%d%H%M.%S 2>/dev/null || date +%Y%m%d%H%M.%S)
find "$K" -exec touch -t "$T" {} +
if command -v zip >/dev/null 2>&1; then
  (cd "$OUT" && find W98SBKIT | LC_ALL=C sort | zip -q -X -D "../$(basename "$ZIP")" -@)
else
  python3 -I -m zipfile -c "$ZIP" "$K"
fi
echo "kit: $K"
(cd "$K" && find . -type f | LC_ALL=C sort | sed 's|^\./|  |')
echo "kit: $ZIP"
