#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# build.sh - SBTEST.EXE (16-bit DOS) and SBTEST32.EXE (32-bit, DOS/4GW, with
# Open Watcom's DOS4GW.EXE copied next to it) into build/dos/sbtest/. $ADPCM is
# the ADPCM decoder's file as in the Makefile, relative to the repository.
# DOS/4GW 1.97 from Open Watcom may be shipped with programs built by Open
# Watcom ($WATCOM/binw/dos4gw.doc). Its banner stays.
set -eu
cd "$(dirname "$0")"
REPO=$(cd ../../.. && pwd)
WATCOM=${WATCOM:-/opt/watcom}
OUT=$REPO/build/dos/sbtest
mkdir -p "$OUT"
# the ADPCM blocks of the /P modes, encoded on this host against the decoder
# the build links (adpcmgen.c). The DOS programs get them as data.
ADPCM=${ADPCM:-win98/core/sox/adpcm_sox.c}
case $ADPCM in /*) ;; *) ADPCM=$REPO/$ADPCM ;; esac
${CC:-gcc} -O1 -Wall -Wextra -I"$REPO/win98/include" -I"$REPO/win98/core" -I"$REPO/win98/tests" \
  adpcmgen.c "$ADPCM" -o "$OUT/adpcmgen"
"$OUT/adpcmgen" > "$OUT/adpcmtab.h"
WATCOM=$WATCOM PATH=$WATCOM/binl64:$PATH INCLUDE=$WATCOM/h \
  wcl -q -bt=dos -ml -3 -ox -wx -i="$OUT" -fo="$OUT/" -fe="$OUT/SBTEST.EXE" sbtest.c
WATCOM=$WATCOM PATH=$WATCOM/binl64:$WATCOM/binw:$PATH INCLUDE=$WATCOM/h \
  wcl386 -q -bt=dos -l=dos4g -3r -ox -wx -i="$OUT" -fo="$OUT/" -fe="$OUT/SBTEST32.EXE" sbtest.c
cp "$WATCOM/binw/dos4gw.exe" "$OUT/DOS4GW.EXE"
ls -l "$OUT"/*.EXE
