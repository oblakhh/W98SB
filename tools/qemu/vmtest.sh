#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# vmtest.sh [NAME] [w98vm.py options...] - one run of the SBTEST suite in a
# DOS prompt of the Windows 98 test VM with W98SB.VXD loaded.
#
#   tools/qemu/vmtest.sh sbtest                 # -> tmp/vm/sbtest/
#   tools/qemu/vmtest.sh sim --ini W98SB:IrqMode=2
#   BAT=tests/vm/dsp.bat tools/qemu/vmtest.sh dsp
#   EXTRA=build/win98/IRQHOG.VXD tools/qemu/vmtest.sh hog --vxd IRQHOG.VXD   # more files into C:\SB
#
# Stages build/win98/W98SB.VXD, the DOS test programs and the batch file
# (default tests/vm/sbtest.bat, run as C:\SB\T.BAT), prints the result files
# and the VxD's log (QEMU debug console). Exit 0 when every SBTEST line of
# the result says PASS and none FAIL.
#
# Needs `make` (build/win98, build/dos) and golden.img (tools/qemu/w98vm.py
# golden; images in $SBVM_DIR, default build/vm). Results go to
# $VMTEST_OUT/NAME (default tmp/vm/NAME). Other variables: BAT (the batch
# file), TMO (its time-out in s, default 120), HELPER (start W98SBH.EXE with
# these options, e.g. "/NODEV /WAV C:\SB\RES\MIX.WAV"), EXTRA (more files
# for C:\SB), LOGLINES (VxD log lines printed, default 40), REG (a .reg file
# REGEDIT /S imports first; it takes effect at the next boot of the same disk,
# --keep-disk now and --keep then).
set -eu
cd "$(dirname "$0")/../.."
NAME=${1:-sbtest}; [ $# -gt 0 ] && shift
BAT=${BAT:-tests/vm/sbtest.bat}
TMO=${TMO:-120}
OUT=${VMTEST_OUT:-tmp/vm}/$NAME
ST=${VMTEST_OUT:-tmp/vm}/$NAME-stage
rm -rf "$ST"; mkdir -p "$ST" "$OUT"
cp build/win98/W98SB.VXD "$ST/"
cp build/dos/sbtest/SBTEST.EXE build/dos/sbtest/SBTEST32.EXE build/dos/sbtest/DOS4GW.EXE "$ST/"
for f in ${EXTRA:-}; do cp "$f" "$ST/"; done
[ -f build/win98/W98SBH.EXE ] && cp build/win98/W98SBH.EXE "$ST/"
sed 's/\r$//; s/$/\r/' "$BAT" > "$ST/T.BAT"
[ -n "${REG:-}" ] && sed 's/\r$//; s/$/\r/' "$REG" > "$ST/PRE.REG"
{ [ -n "${REG:-}" ] && printf '20 C:\\WINDOWS\\REGEDIT.EXE /S C:\\SB\\PRE.REG\r\n'
  [ -n "${HELPER:-}" ] && printf '& C:\\SB\\W98SBH.EXE %s\r\n' "$HELPER"
  printf '%s C:\\COMMAND.COM /C C:\\SB\\T.BAT\r\n' "$TMO"
  [ -n "${HELPER:-}" ] && printf '5 C:\\SB\\W98SBH.EXE /STOP\r\n'
  true; } > "$ST/RUN.TXT"
rc=0
python3 tools/qemu/w98vm.py run "$OUT" --stage "$ST" --vxd W98SB.VXD --seconds $((TMO + 90)) "$@" || rc=1
echo "---- VxD log"; tr -d '\r' < "$OUT/debugcon.log" | tail -${LOGLINES:-40}
for f in "$OUT"/res/*.TXT "$OUT"/res/RUN.LOG; do [ -f "$f" ] && { echo "---- $f"; tr -d '\r' < "$f"; }; done
if grep -q 'sbtest.*FAIL' "$OUT"/res/*.TXT 2>/dev/null || ! grep -q 'PASS' "$OUT"/res/*.TXT 2>/dev/null; then rc=1; fi
echo "vmtest $NAME: rc=$rc"
exit $rc
