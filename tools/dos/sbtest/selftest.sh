#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# selftest.sh - SBTEST and SBTEST32 under FreeDOS in a throwaway QEMU with
# QEMU's ISA sb16 (220/5/1) on i440FX: both pass in all three modes (/S8,
# /A8, /A16).
# FreeDOS 1.3's kernel and FreeCOM come from ibiblio once and are kept in
# build/dos/freedos/. Needs qemu-system-i386, grub-mkrescue, xorriso, sfdisk,
# mkfs.fat, mtools, curl, unzip. Output: build/dos/sbtest/selftest/.
set -eu
cd "$(dirname "$0")"
REPO=$(cd ../../.. && pwd)
FD=$REPO/build/dos/freedos
OUT=$REPO/build/dos/sbtest/selftest
./build.sh >/dev/null
URL=https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base
mkdir -p "$FD"
for p in kernel freecom; do
  [ -f "$FD/$p.zip" ] || curl -sSfL -o "$FD/$p.zip" "$URL/$p.zip"
done
if [ ! -f "$FD/x/BIN/KERNL386.SYS" ] || [ ! -f "$FD/x/BIN/COMMAND.COM" ]; then
  rm -rf "$FD/x" && mkdir -p "$FD/x"
  unzip -q -o "$FD/kernel.zip" BIN/KERNL386.SYS -d "$FD/x"
  unzip -q -o "$FD/freecom.zip" BIN/COMMAND.COM -d "$FD/x"
fi
rm -rf "$OUT" && mkdir -p "$OUT/iso/boot/grub" "$OUT/files"
cat > "$OUT/iso/boot/grub/grub.cfg" <<'G'
set timeout=0
insmod part_msdos
insmod fat
insmod freedos
set root=(hd0,msdos1)
freedos /KERNEL.SYS
boot
G
grub-mkrescue -d /usr/lib/grub/i386-pc -o "$OUT/grub.iso" "$OUT/iso" > "$OUT/grub.log" 2>&1
cp "$FD/x/BIN/KERNL386.SYS" "$OUT/files/KERNEL.SYS"
cp "$FD/x/BIN/COMMAND.COM" "$OUT/files/COMMAND.COM"
printf 'SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P=C:\\AUTOEXEC.BAT\r\n' > "$OUT/files/FDCONFIG.SYS"
printf '@ECHO OFF\r\nC:\r\nCD \\\r\nSET BLASTER=A220 I5 D1 H5 T6\r\nSBTEST > C:\\SB.TXT\r\nSBTEST /A8 >> C:\\SB.TXT\r\nSBTEST /A16 >> C:\\SB.TXT\r\nSBTEST32 > C:\\SB32.TXT\r\nSBTEST32 /A8 >> C:\\SB32.TXT\r\nSBTEST32 /A16 >> C:\\SB32.TXT\r\n' > "$OUT/files/AUTOEXEC.BAT"
truncate -s 64M "$OUT/disk.img"
echo 'start=2048, type=6, bootable' | sfdisk -q "$OUT/disk.img"
mkfs.fat -F 16 --offset 2048 -h 2048 -g 16/63 -n SBTEST "$OUT/disk.img" $((64 * 1024 - 1024)) >/dev/null
mcopy -i "$OUT/disk.img@@1M" "$OUT"/files/* "$REPO"/build/dos/sbtest/*.EXE ::
ACCEL=tcg; [ -w /dev/kvm ] && ACCEL=kvm
nice -n 19 timeout 45 qemu-system-i386 -machine pc,accel=$ACCEL -smp 1 -m 32 -nodefaults -vga std -display none \
  -audiodev none,id=snd -device sb16,audiodev=snd \
  -drive file="$OUT/disk.img",format=raw,if=ide,index=0 -drive file="$OUT/grub.iso",format=raw,if=ide,index=2,media=cdrom \
  -boot d > "$OUT/qemu.log" 2>&1 || true
for f in SB SB32; do mcopy -o -i "$OUT/disk.img@@1M" ::$f.TXT "$OUT/$f.TXT"; done
for f in SB SB32; do echo "== $f"; cat "$OUT/$f.TXT"; done
[ "$(grep -c "sbtest: PASS" "$OUT/SB.TXT")" = 3 ] && [ "$(grep -c "sbtest: PASS" "$OUT/SB32.TXT")" = 3 ]
