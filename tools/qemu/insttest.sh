#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# insttest.sh - installs the kit's W98SB.INF in the Windows 98 test VM, uses
# what it installed, removes it again and checks every step
# (docs/testing.md "The installer in the test VM"). Seven boots of one disk:
#
#   1  W98SB 0.5.0's INF (from git, it writes a device= line), 0.6.0's (it
#      writes /Q 60 into the helper's Run value), then this INF
#      twice without the restart prompt (DefaultInstall, 128): an update
#      removes the old device= line, an installation over an earlier one must
#      not double a SYSTEM.INI line; then right-click > Install's own command
#      line (132; the runner ends it after 30 s)
#   2  without vmtest's device= line: the VxD from the registry's StaticVxD
#      and the helper from the Run key load; the kit's TEST\SBHTEST.BAT passes
#      with BLASTER from AUTOEXEC.BAT; the helper plays with the installer's
#      delay preset and without a volume boost; with another preset and a
#      boost in the registry and /RESTART, as Device Manager's page does it,
#      a new helper takes them; /EXPORT
#      writes the status and the log to the desktop; the Device
#      Manager entry runs (Config Manager: started, no problem); then the
#      entry is disabled
#   3  disabled: W98SB.VXD stays off, the helper ends quietly and says why
#      in the status for the page; then enabled again and the entry deleted,
#      as Device Manager's Remove does
#   4  removed: W98SB.VXD stays off; then the INF installed again
#   5  the reinstalled W98SB loads again, the chosen preset is still there
#   6  removal with Add/Remove Programs' UninstallString, the helper running
#   7  everything is gone and Windows starts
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
REGVXD='HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VxD\W98SB'
REGENUM='HKEY_LOCAL_MACHINE\Enum\Root\W98SB'
REGCLASS='HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\MEDIA\W98SB'
REGSET='HKEY_LOCAL_MACHINE\Software\W98SB'
setexport() { printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\SET.REG %s\r\n' "$REGSET"; }
regexport() {   # RUN.TXT lines: the keys into C:\SB\RES
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\RUN.REG %s\r\n' "$REGRUN"
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\UNINST.REG %s\r\n' "$REGUNI"
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\VXD.REG %s\r\n' "$REGVXD"
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\ENUM.REG %s\r\n' "$REGENUM"
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\CLASS.REG %s\r\n' "$REGCLASS"
  setexport
}
regfile() {     # NAME, then the .reg body on stdin: staged as C:\SB\NAME
  { printf 'REGEDIT4\n\n'; cat; } | sed 's/$/\r/' > "$ST/$1"
}
CSKEY='HKEY_LOCAL_MACHINE\Config\0001\Enum\ROOT\W98SB\0000'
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
cp "$KIT/W98SB.VXD" "$KIT/W98SBH.EXE" "$KIT/W98SBUI.DLL" "$KIT/W98SB.INF" "$ST/"
git show v0.5.0:install/W98SB.INF > "$ST/W98SB050.INF"
git show v0.6.0:install/W98SB.INF > "$ST/W98SB060.INF"
# what an older helper may have left for the Settings page: this INF and the new helper must clear it
printf '%s\n"Timer"="On after a restart of Windows"\n"Old"="stale"\n' "[$REGSET\\Status]" | regfile STALE.REG
{ printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB050.INF\r\n'
  printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB060.INF\r\n'
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /S C:\\SB\\STALE.REG\r\n'
  printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n'
  printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n'
  printf '30 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 132 C:\\SB\\W98SB.INF\r\n'
  regexport; } > "$ST/RUN.TXT"
boot 1 --shot-every 4 --seconds 260
check "1: C:\\W98SB\\W98SB.VXD, W98SBH.EXE and W98SBUI.DLL copied" exists /W98SB/W98SB.VXD
for f in W98SB.VXD W98SBH.EXE W98SBUI.DLL; do
  mcopy -o -i "$IMG@@1M" "::/W98SB/$f" "$OUT/$f.installed" 2>/dev/null || true
  check "1: C:\\W98SB\\$f equals the kit's" cmp "$KIT/$f" "$OUT/$f.installed"
done
check "1: the INF copied to C:\\WINDOWS\\INF" exists /WINDOWS/INF/W98SB.INF
mt /WINDOWS/SYSTEM.INI > "$OUT/res1/SYSTEM.INI.txt"
mt /AUTOEXEC.BAT > "$OUT/res1/AUTOEXEC.BAT.txt"
dev=$(grep -c -i '^device=.*w98sb' "$OUT/res1/SYSTEM.INI.txt" || true)
check "1: SYSTEM.INI has no W98SB device line, 0.5.0's is gone (found $dev)" test "$dev" = 0
check "1: the registry loads the VxD (StaticVxD)" regval 1 VXD.REG '"StaticVxD"="C:\\W98SB\\W98SB.VXD"'
regval 1 VXD.REG '"' | sed 's/^/        /' || true
for kv in Port=220 Irq=5 Dma=1 HDma=5 Mpu=330; do
  c=$(section W98SB | grep -c -i -x -F "$kv" || true)
  check "1: SYSTEM.INI [W98SB] $kv once (found $c)" test "$c" = 1
done
c=$(section W98SB | grep -c -i '^IrqMode=' || true)
check "1: SYSTEM.INI [W98SB] has no IrqMode (0.5.0's IrqMode=0 removed, found $c)" test "$c" = 0
c=$(grep -c -i -x -F 'SET BLASTER=A220 I5 D1 H5 P330 T6' "$OUT/res1/AUTOEXEC.BAT.txt" || true)
last=$(grep -i '^ *set blaster=' "$OUT/res1/AUTOEXEC.BAT.txt" | tail -1)
check "1: AUTOEXEC.BAT's last BLASTER line is the INF's ($c such lines after four installs)" \
  test "$last" = 'SET BLASTER=A220 I5 D1 H5 P330 T6'
grep -i 'blaster' "$OUT/res1/AUTOEXEC.BAT.txt" | sed 's/^/        /' || true
check "1: the Run key starts the helper" regval 1 RUN.REG '"W98SBH"='
regval 1 RUN.REG W98SBH | sed 's/^/        /' || true
check "1: the Run key sets no delay (the preset does)" sh -c "! tr -d '\\000' < '$OUT/res1/RUN.REG' | grep -i W98SBH | grep -q -i '/Q '"
check "1: the delay preset is Balanced" regval 1 SET.REG '"Preset"="2"'
check "1: the compatible path is not forced" regval 1 SET.REG '"Compatible"="0"'
check "1: the timer fix is on" regval 1 SET.REG '"TimerFix"="1"'
check "1: Emulate OPL3 chip for Windows games is off" regval 1 SET.REG '"WinFM"="0"'
check "1: the INF cleared an older version's status texts" sh -c "! tr -d '\\000' < '$OUT/res1/SET.REG' | grep -q -e '\"Old\"' -e 'On after a restart'"
check "1: the volume boost is off" regval 1 SET.REG '"VolumeBoost"="0"'
check "1: the entry's driver key names the page (EnumPropPages)" \
  regval 1 CLASS.REG '"EnumPropPages"="C:\\W98SB\\W98SBUI.DLL,EnumPropPages"'
check "1: Add/Remove Programs has the UninstallString" regval 1 UNINST.REG '"UninstallString"='
regval 1 UNINST.REG '"' | sed 's/^/        /' || true
check "1: Device Manager's entry (Enum, Root, W98SB, class MEDIA)" regval 1 ENUM.REG '"Class"="MEDIA"'
check "1: the VxD's key names the entry" regval 1 VXD.REG '"Enum"="Root\\W98SB\\0000"'
check "1: the entry's driver key loads nothing (DevLoader *CONFIGMG)" regval 1 CLASS.REG '"DevLoader"="*CONFIGMG"'

# ---- boot 2: the installed driver and helper, the kit's test with AUTOEXEC.BAT's BLASTER
rm -f "$ST"/*
cp "$KIT/TEST/"* "$ST/"
{ printf '@ECHO OFF\r\nC:\r\nCD \\SB\r\nCALL SBHTEST.BAT /NOPAUSE\r\nCOPY SBHTEST.TXT C:\\SB\\RES\r\n'
  printf 'ECHO done > C:\\SB\\RES\\DONE\r\n'; } > "$ST/T.BAT"
printf '%s\n"CSConfigFlags"=hex:01,00,00,00\n' "[$CSKEY]" | regfile DISABLE.REG
printf '%s\n"Preset"="3"\n"Compatible"="1"\n"TimerFix"="0"\n"WinFM"="1"\n"VolumeBoost"="12"\n' "[$REGSET]" | regfile PRESET3.REG
{ printf '120 C:\\COMMAND.COM /C C:\\SB\\T.BAT\r\n'
  printf '10 C:\\W98SB\\W98SBH.EXE /SAVELOG\r\n'
  printf '10 C:\\COMMAND.COM /C COPY C:\\W98SB\\W98SBH.LOG C:\\SB\\RES\\HLOG1.TXT\r\n'
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /S C:\\SB\\PRESET3.REG\r\n'
  printf '& C:\\W98SB\\W98SBH.EXE /LOG C:\\W98SB\\W98SBH.LOG /RESTART\r\n'
  printf '10 C:\\COMMAND.COM /C CHOICE /C:YN /T:N,4\r\n'
  printf '10 C:\\W98SB\\W98SBH.EXE /EXPORT\r\n'
  setexport
  printf '10 C:\\W98SB\\W98SBH.EXE /STOP\r\n'
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /E C:\\SB\\RES\\HKDD.REG "HKEY_DYN_DATA\\Config Manager\\Enum"\r\n'
  printf '20 C:\\WINDOWS\\REGEDIT.EXE /S C:\\SB\\DISABLE.REG\r\n'; } > "$ST/RUN.TXT"
boot 2 --keep
tr -d '\r' < "$OUT/res2/debugcon.log" | grep -m1 'W98SB.VXD' | sed 's/^/        /' || true
check "2: W98SB.VXD loaded from the registry" grep -q 'W98SB.VXD [0-9]' "$OUT/res2/debugcon.log"
check "2: W98SB.VXD loaded once" sh -c "! grep -q 'another W98SB.VXD' '$OUT/res2/debugcon.log'"
tr -d '\r' < "$OUT/res2/SBHTEST.TXT" 2>/dev/null | grep -E 'BLASTER|IRQ\(s\)' | sed 's/^/        /' || true
p=$(tr -d '\r' < "$OUT/res2/SBHTEST.TXT" 2>/dev/null | grep -c 'sbtest.*: PASS' || true)
check "2: SBHTEST.BAT: six PASS (found $p)" test "$p" = 6
check "2: SBHTEST.BAT took BLASTER from the environment" grep -q 'BLASTER from the environment' "$OUT/res2/SBHTEST.TXT"
mt /W98SB/W98SBH.LOG > "$OUT/res2/W98SBH.LOG.txt"
head -1 "$OUT/res2/W98SBH.LOG.txt" | sed 's/^/        /'
check "2: the helper started from the Run key (its /LOG written at /SAVELOG)" grep -q '^W98SBH [0-9]' "$OUT/res2/HLOG1.TXT"
grep -a 'helper: delays' "$OUT/res2/HLOG1.TXT" | tr -d '\r' | sed 's/^/        /' || true
check "2: it plays with the preset Balanced" \
  grep -a -q 'delays: preset Balanced; waveOut: /Q 60 ms, /P 30 ms; DirectSound: /DL 5 ms, /FL 20 ms' "$OUT/res2/HLOG1.TXT"
check "2: it plays without a volume boost" grep -a -q 'helper: volume boost 0 dB,' "$OUT/res2/HLOG1.TXT"
grep 'helper: delays' "$OUT/res2/W98SBH.LOG.txt" | sed 's/^/        /' || true
check "2: VolumeBoost 12 and /RESTART: a new helper plays 12 dB louder" \
  grep -q 'helper: volume boost 12 dB,' "$OUT/res2/W98SBH.LOG.txt"
check "2: preset 3 and /RESTART: a new helper plays with Relaxed" \
  grep -q 'delays: preset Relaxed; waveOut: /Q 100 ms, /P 50 ms; DirectSound: /DL 10 ms, /FL 40 ms' "$OUT/res2/W98SBH.LOG.txt"
regval 2 SET.REG '"' | sed 's/^/        /' || true
grep 'digital sound goes' "$OUT/res2/W98SBH.LOG.txt" | sed 's/^/        /' || true
check "2: Compatible 1: the new helper keeps digital sound on waveOut and says why" \
  grep -q 'digital sound goes through waveOut: your choice on the Settings page' "$OUT/res2/W98SBH.LOG.txt"
check "2: the status for the page names the choice" regval 2 SET.REG '"Digital"="Compatible path (forced by setting)"'
mtype -i "$IMG@@1M" '::/WINDOWS/Desktop/W98SB-log.txt' 2>/dev/null | tr -d '\r' > "$OUT/res2/W98SB-log.txt" || true
head -8 "$OUT/res2/W98SB-log.txt" | sed 's/^/        /'
check "2: /EXPORT wrote the status to the desktop" grep -q '^Settings: Preset=3 Compatible=1' "$OUT/res2/W98SB-log.txt"
check "2: /EXPORT names the switch for Windows games" grep -q '^Settings: .* WinFM=1' "$OUT/res2/W98SB-log.txt"
check "2: /EXPORT names the volume boost" grep -q '^Settings: .* VolumeBoost=12' "$OUT/res2/W98SB-log.txt"
check "2: the status for the page: nothing beside the volume boost's list" regval 2 SET.REG '"Boost"=""'
check "2: WinFM 1 and /RESTART: the VxD gives Windows programs the FM chip" \
  grep -q "winfm: ports 388-38B of the System VM are the emulated FM chip's" "$OUT/res2/debugcon.log"
check "2: /EXPORT: with the running helper's log, written just now" \
  sh -c "grep -q 'W98SBH.LOG, written just now' '$OUT/res2/W98SB-log.txt' && grep -q 'helper: delays: preset Relaxed' '$OUT/res2/W98SB-log.txt'"
check "2: /EXPORT left its answer for the page" regval 2 SET.REG '"Export"="The log is saved as C:\\WINDOWS\\Desktop\\W98SB-log.txt."'
check "2: the status for the page: the driver runs" regval 2 SET.REG '"Driver"="Running"'
check "2: the status for the page: nothing at the timer fix's check box" regval 2 SET.REG '"Timer"=""'
check "2: the status for the page: what Relaxed buffers on the compatible path" \
  regval 2 SET.REG '"Buffers"="Digital sound: 150 ms, FM: 120 ms"'
dn=$(tr -d '\r\000' < "$OUT/res2/HKDD.REG" 2>/dev/null | grep -i -A2 '"HardWareKey"="ROOT\\\\W98SB\\\\0000"' || true)
echo "$dn" | sed 's/^/        /'
check "2: Config Manager runs the entry with no problem" sh -c "echo '$dn' | grep -q '\"Problem\"=hex:00,00,00,00'"

# ---- boot 3: disabled in Device Manager (CSConfigFlags 1, as its check box writes it)
rm -f "$ST"/*
printf '%s\n"CSConfigFlags"=hex:00,00,00,00\n\n[-%s]\n' "[$CSKEY]" "$REGENUM" | regfile REMOVE.REG
# the helper writes its status when the Run key starts it: give it five seconds before the export
{ printf '20 C:\\COMMAND.COM /C C:\\WINDOWS\\COMMAND\\CHOICE.COM /C:N /N /T:N,05\r\n'
  setexport; printf '20 C:\\WINDOWS\\REGEDIT.EXE /S C:\\SB\\REMOVE.REG\r\n'; } > "$ST/RUN.TXT"
boot 3 --keep
tr -d '\r' < "$OUT/res3/debugcon.log" | grep 'init:' | sed 's/^/        /' || true
check "3: disabled: W98SB.VXD stays off" grep -q 'disabled in Device Manager' "$OUT/res3/debugcon.log"
check "3: disabled: no port trapped" sh -c "! grep -q 'ports trapped' '$OUT/res3/debugcon.log'"
mt /W98SB/W98SBH.LOG > "$OUT/res3/W98SBH.LOG.txt"
check "3: the helper ends quietly (its log: no W98SB.VXD)" grep -q 'no W98SB.VXD' "$OUT/res3/W98SBH.LOG.txt"
check "3: the status for the page says the driver is not loaded" regval 3 SET.REG '"Driver"="Not loaded'

# ---- boot 4: removed in Device Manager (the entry deleted); then the INF again
rm -f "$ST"/*
cp "$KIT/W98SB.VXD" "$KIT/W98SBH.EXE" "$KIT/W98SBUI.DLL" "$KIT/W98SB.INF" "$ST/"
printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n' > "$ST/RUN.TXT"
boot 4 --keep
tr -d '\r' < "$OUT/res4/debugcon.log" | grep 'init:' | sed 's/^/        /' || true
check "4: removed: W98SB.VXD stays off" grep -q 'removed in Device Manager' "$OUT/res4/debugcon.log"
check "4: removed: no port trapped" sh -c "! grep -q 'ports trapped' '$OUT/res4/debugcon.log'"

# ---- boot 5: installed again, W98SB is back
rm -f "$ST"/*
setexport > "$ST/RUN.TXT"
boot 5 --keep --ini W98SB:Clock=1
c=$(section W98SB | grep -c -i '^Clock=' || true)
check "5: SYSTEM.INI [W98SB] has a Clock line for the removal to find (found $c)" test "$c" = 1
check "5: the INF kept the chosen preset (3)" regval 5 SET.REG '"Preset"="3"'
check "5: the INF kept the choice of the compatible path" regval 5 SET.REG '"Compatible"="1"'
check "5: the INF kept the timer fix switched off" regval 5 SET.REG '"TimerFix"="0"'
check "5: the INF kept Emulate OPL3 chip for Windows games switched on" regval 5 SET.REG '"WinFM"="1"'
check "5: the INF kept the volume boost of 12 dB" regval 5 SET.REG '"VolumeBoost"="12"'
check "5: switched on, the VxD reads it when Windows starts" \
  grep -q "winfm: ports 388-38B of the System VM are the emulated FM chip's" "$OUT/res5/debugcon.log"
check "5: switched off, the VxD hooks nothing" grep -q 'timer: the timer fix is switched off' "$OUT/res5/debugcon.log"
check "5: reinstalled: W98SB.VXD loads and traps its ports" grep -q 'init: 22 of 22 ports trapped' "$OUT/res5/debugcon.log"

# ---- boot 6: remove, with the helper running
rm -f "$ST"/*
UNSTR=$(regval 1 UNINST.REG '"UninstallString"=' | sed 's/^"UninstallString"="//; s/"$//; s/\\\\/\\/g')
[ -n "$UNSTR" ] || UNSTR='RunDll setupx.dll,InstallHinfSection W98SB.Remove 4 W98SB.INF'
{ printf '30 %s\r\n' "$UNSTR"; regexport; } > "$ST/RUN.TXT"
boot 6 --keep --shot-every 4
mt /WINDOWS/WININIT.INI > "$OUT/res6/WININIT.INI.txt" || true
[ -s "$OUT/res6/WININIT.INI.txt" ] && sed 's/^/        WININIT.INI: /' "$OUT/res6/WININIT.INI.txt"

# ---- boot 7: everything gone, Windows starts
regexport > "$ST/RUN.TXT"
boot 7 --keep
check "7: Windows started (the runner ran)" grep -q 'shutting Windows down' "$OUT/res7/RUN.LOG"
check "7: W98SB.VXD not loaded" sh -c "! grep -q 'W98SB.VXD [0-9]' '$OUT/res7/debugcon.log'"
for f in /W98SB/W98SB.VXD /W98SB/W98SBH.EXE /W98SB/W98SBUI.DLL /W98SB/W98SBH.LOG /WINDOWS/INF/W98SB.INF; do
  check "7: $f deleted" sh -c "! mdir -b -i '$IMG@@1M' '::$f' >/dev/null 2>&1"
done
mt /WINDOWS/SYSTEM.INI > "$OUT/res7/SYSTEM.INI.txt"
mt /AUTOEXEC.BAT > "$OUT/res7/AUTOEXEC.BAT.txt"
check "7: SYSTEM.INI has no W98SB device line" sh -c "! grep -q -i '^device=.*w98sb' '$OUT/res7/SYSTEM.INI.txt'"
w=$(section W98SB | grep -c '=' || true)
check "7: SYSTEM.INI [W98SB] has no keys left (found $w)" test "$w" = 0
c=$(section W98SB | grep -c -i '^Clock=' || true)
check "7: SYSTEM.INI [W98SB] has no Clock line (found $c)" test "$c" = 0
check "7: AUTOEXEC.BAT sets no BLASTER (removal turns the lines into REM lines)" \
  sh -c "! grep -q -i '^ *set blaster' '$OUT/res7/AUTOEXEC.BAT.txt'"
grep -i 'blaster' "$OUT/res7/AUTOEXEC.BAT.txt" | sed 's/^/        /' || true
check "7: the Run key has no helper" sh -c "! tr -d '\\000' < '$OUT/res7/RUN.REG' | grep -q -i W98SBH"
check "7: Device Manager's entry is gone" sh -c "! tr -d '\\000' < '$OUT/res7/ENUM.REG' 2>/dev/null | grep -q -i MEDIA"
check "7: the entry's driver key is gone" sh -c "! tr -d '\\000' < '$OUT/res7/CLASS.REG' 2>/dev/null | grep -q -i DevLoader"
check "7: the registry no longer loads the VxD" sh -c "! tr -d '\\000' < '$OUT/res7/VXD.REG' 2>/dev/null | grep -q -i StaticVxD"
check "7: the preset and the status are gone" sh -c "! tr -d '\\000' < '$OUT/res7/SET.REG' 2>/dev/null | grep -q -i -e Preset -e Driver"
check "7: the Add/Remove Programs entry is gone" sh -c "! tr -d '\\000' < '$OUT/res7/UNINST.REG' 2>/dev/null | grep -q -i Uninstall"

rm -f "$IMG"
echo "insttest: $fails check(s) failed"
[ "$fails" = 0 ]
