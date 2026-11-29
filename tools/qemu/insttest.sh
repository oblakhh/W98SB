#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# insttest.sh - installs the kit's W98SB.INF in the Windows 98 test VM, uses
# what it installed, removes it again and checks every step
# (docs/testing.md "The installer in the test VM"). Four boots of one disk:
#
#   1  install twice without the restart prompt (DefaultInstall, 128): an
#      installation over an earlier one must not double a SYSTEM.INI line;
#      then right-click > Install's own command line (132), which asks for
#      the restart (the screenshots; the runner ends it after 30 s)
#   2  without vmtest's device= line: the installed VxD and the helper from
#      the Run key load; the kit's TEST\SBHTEST.BAT passes with BLASTER from
#      AUTOEXEC.BAT
#   3  removal with Add/Remove Programs' UninstallString, the helper running
#   4  everything is gone and Windows starts
#
#   make kit && tools/qemu/insttest.sh         # results in tmp/vm/inst/
#
# KIT (default build/kit/W98SBKIT) is the kit folder; images in $SBVM_DIR as for
# vmtest.sh (golden.img). Output: $VMTEST_OUT/inst (default tmp/vm/inst), one
# resN/ per boot (C:\SB\RES, the registry exports, screenshots). The checks are
# made on the VM's disk with mtools between the boots. Exit 0 when all pass.
set -eu
cd "$(dirname "$0")/../.."
KIT=${KIT:-build/kit/W98SBKIT}
OUT=${VMTEST_OUT:-tmp/vm}/inst
ST=$OUT-stage
IMG=$OUT/c.img
export MTOOLS_SKIP_CHECK=1
[ -f "$KIT/W98SB.INF" ] || { echo "insttest: no $KIT/W98SB.INF (make kit)"; exit 2; }
rm -rf "$OUT" "$ST"; mkdir -p "$OUT" "$ST"
fails=0
ok()  { echo "PASS  $*"; }
bad() { echo "FAIL  $*"; fails=$((fails + 1)); }
# check DESCRIPTION COMMAND...: PASS when the command succeeds
check() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
mt()    { mtype -i "$IMG@@1M" "::$1" 2>/dev/null | tr -d '\r'; }
exists(){ mdir -b -i "$IMG@@1M" "::$1" >/dev/null 2>&1; }
section() { mt /WINDOWS/SYSTEM.INI | awk -v s="[$1]" 'tolower($0)==tolower(s){f=1;next} /^\[/{f=0} f'; }
REGRUN='HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run'
REGUNI='HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Uninstall\W98SB'
regexport() {   # RUN.TXT lines: the two keys into C:\SB\RES
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\RUN.REG %s\r\n' "$REGRUN"
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\UNINST.REG %s\r\n' "$REGUNI"
}
boot() {        # N [w98vm options]: one boot with $ST staged; C:\SB\RES etc. into resN/
  n=$1; shift
  python3 tools/qemu/w98vm.py run "$OUT" --stage "$ST" --keep-disk --sound none --seconds 400 "$@" \
    || echo "insttest: boot $n timed out"
  rm -rf "$OUT/res$n"; mv "$OUT/res" "$OUT/res$n"
  for f in "$OUT"/shot*.png "$OUT/debugcon.log"; do [ -f "$f" ] && mv "$f" "$OUT/res$n/"; done
  tr -d '\r' < "$OUT/res$n/RUN.LOG" 2>/dev/null | sed "s/^/  boot $n: /" || true
}
regval() { tr -d '\r\000' < "$OUT/res$1/$2" 2>/dev/null | grep -i -F "$3"; }

# ---- boot 1: install twice
cp "$KIT/W98SB.VXD" "$KIT/W98SBH.EXE" "$KIT/W98SB.INF" "$ST/"
{ printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n'
  printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n'
  printf '30 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 132 C:\\SB\\W98SB.INF\r\n'
  regexport; } > "$ST/RUN.TXT"
boot 1 --shot-every 4 --seconds 200
check "1: C:\\W98SB\\W98SB.VXD and W98SBH.EXE copied" exists /W98SB/W98SB.VXD
for f in W98SB.VXD W98SBH.EXE; do
  mcopy -o -i "$IMG@@1M" "::/W98SB/$f" "$OUT/$f.installed" 2>/dev/null || true
  check "1: C:\\W98SB\\$f equals the kit's" cmp "$KIT/$f" "$OUT/$f.installed"
done
check "1: the INF copied to C:\\WINDOWS\\INF" exists /WINDOWS/INF/W98SB.INF
mt /WINDOWS/SYSTEM.INI > "$OUT/res1/SYSTEM.INI.txt"
mt /AUTOEXEC.BAT > "$OUT/res1/AUTOEXEC.BAT.txt"
dev=$(grep -c -i -x 'device=c:\\\?\\w98sb\\w98sb\.vxd' "$OUT/res1/SYSTEM.INI.txt" || true)
check "1: SYSTEM.INI [386Enh] has the device line once (found $dev)" test "$dev" = 1
grep -i '^device=.*w98sb' "$OUT/res1/SYSTEM.INI.txt" | sed 's/^/        /'
for kv in Port=220 Irq=5 Dma=1 HDma=5 Mpu=330 IrqMode=0; do
  c=$(section W98SB | grep -c -i -x -F "$kv" || true)
  check "1: SYSTEM.INI [W98SB] $kv once (found $c)" test "$c" = 1
done
c=$(grep -c -i -x -F 'SET BLASTER=A220 I5 D1 H5 P330 T6' "$OUT/res1/AUTOEXEC.BAT.txt" || true)
last=$(grep -i '^ *set blaster=' "$OUT/res1/AUTOEXEC.BAT.txt" | tail -1)
check "1: AUTOEXEC.BAT's last BLASTER line is the INF's ($c such lines after three installs)" \
  test "$last" = 'SET BLASTER=A220 I5 D1 H5 P330 T6'
grep -i 'blaster' "$OUT/res1/AUTOEXEC.BAT.txt" | sed 's/^/        /' || true
check "1: the Run key starts the helper" regval 1 RUN.REG '"W98SBH"='
regval 1 RUN.REG W98SBH | sed 's/^/        /' || true
check "1: Add/Remove Programs has the UninstallString" regval 1 UNINST.REG '"UninstallString"='
regval 1 UNINST.REG '"' | sed 's/^/        /' || true

# ---- boot 2: the installed driver and helper, the kit's test with AUTOEXEC.BAT's BLASTER
rm -f "$ST"/*
cp "$KIT/TEST/"* "$ST/"
{ printf '@ECHO OFF\r\nC:\r\nCD \\SB\r\nCALL SBHTEST.BAT /NOPAUSE\r\nCOPY SBHTEST.TXT C:\\SB\\RES\r\n'
  printf 'ECHO done > C:\\SB\\RES\\DONE\r\n'; } > "$ST/T.BAT"
{ printf '120 C:\\COMMAND.COM /C C:\\SB\\T.BAT\r\n'
  printf '10 C:\\W98SB\\W98SBH.EXE /STOP\r\n'; } > "$ST/RUN.TXT"
boot 2 --keep
tr -d '\r' < "$OUT/res2/debugcon.log" | grep -m1 'W98SB.VXD' | sed 's/^/        /' || true
check "2: W98SB.VXD loaded from SYSTEM.INI's installed line" grep -q 'W98SB.VXD [0-9]' "$OUT/res2/debugcon.log"
tr -d '\r' < "$OUT/res2/SBHTEST.TXT" 2>/dev/null | grep -E 'BLASTER|IRQ\(s\)' | sed 's/^/        /' || true
p=$(tr -d '\r' < "$OUT/res2/SBHTEST.TXT" 2>/dev/null | grep -c 'sbtest.*: PASS' || true)
check "2: SBHTEST.BAT: six PASS (found $p)" test "$p" = 6
check "2: SBHTEST.BAT took BLASTER from the environment" grep -q 'BLASTER from the environment' "$OUT/res2/SBHTEST.TXT"
mt /W98SB/W98SBH.LOG > "$OUT/res2/W98SBH.LOG.txt"
head -1 "$OUT/res2/W98SBH.LOG.txt" | sed 's/^/        /'
check "2: the helper started from the Run key (its /LOG written at /STOP)" grep -q '^W98SBH [0-9]' "$OUT/res2/W98SBH.LOG.txt"

# ---- boot 3: remove, with the helper running
rm -f "$ST"/*
UNSTR=$(regval 1 UNINST.REG '"UninstallString"=' | sed 's/^"UninstallString"="//; s/"$//; s/\\\\/\\/g')
[ -n "$UNSTR" ] || UNSTR='RunDll setupx.dll,InstallHinfSection W98SB.Remove 4 W98SB.INF'
{ printf '30 %s\r\n' "$UNSTR"; regexport; } > "$ST/RUN.TXT"
boot 3 --keep --shot-every 4
mt /WINDOWS/WININIT.INI > "$OUT/res3/WININIT.INI.txt" || true
[ -s "$OUT/res3/WININIT.INI.txt" ] && sed 's/^/        WININIT.INI: /' "$OUT/res3/WININIT.INI.txt"

# ---- boot 4: everything gone, Windows starts
regexport > "$ST/RUN.TXT"
boot 4 --keep
check "4: Windows started (the runner ran)" grep -q 'shutting Windows down' "$OUT/res4/RUN.LOG"
check "4: W98SB.VXD not loaded" sh -c "! grep -q 'W98SB.VXD [0-9]' '$OUT/res4/debugcon.log'"
for f in /W98SB/W98SB.VXD /W98SB/W98SBH.EXE /W98SB/W98SBH.LOG /WINDOWS/INF/W98SB.INF; do
  check "4: $f deleted" sh -c "! mdir -b -i '$IMG@@1M' '::$f' >/dev/null 2>&1"
done
mt /WINDOWS/SYSTEM.INI > "$OUT/res4/SYSTEM.INI.txt"
mt /AUTOEXEC.BAT > "$OUT/res4/AUTOEXEC.BAT.txt"
check "4: SYSTEM.INI has no W98SB device line" sh -c "! grep -q -i '^device=.*w98sb' '$OUT/res4/SYSTEM.INI.txt'"
w=$(section W98SB | grep -c '=' || true)
check "4: SYSTEM.INI [W98SB] has no keys left (found $w)" test "$w" = 0
check "4: AUTOEXEC.BAT sets no BLASTER (removal turns the lines into REM lines)" \
  sh -c "! grep -q -i '^ *set blaster' '$OUT/res4/AUTOEXEC.BAT.txt'"
grep -i 'blaster' "$OUT/res4/AUTOEXEC.BAT.txt" | sed 's/^/        /' || true
check "4: the Run key has no helper" sh -c "! tr -d '\\000' < '$OUT/res4/RUN.REG' | grep -q -i W98SBH"
check "4: the Add/Remove Programs entry is gone" sh -c "! tr -d '\\000' < '$OUT/res4/UNINST.REG' 2>/dev/null | grep -q -i Uninstall"

rm -f "$IMG"
echo "insttest: $fails check(s) failed"
[ "$fails" = 0 ]
