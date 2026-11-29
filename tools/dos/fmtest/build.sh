#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# build.sh - FMTEST.EXE (16-bit DOS, Open Watcom) into build/dos/fmtest/.
set -eu
cd "$(dirname "$0")"
REPO=$(cd ../../.. && pwd)
WATCOM=${WATCOM:-/opt/watcom}
OUT=$REPO/build/dos/fmtest
mkdir -p "$OUT"
WATCOM=$WATCOM PATH=$WATCOM/binl64:$PATH INCLUDE=$WATCOM/h \
  wcl -q -bt=dos -ms -3 -ox -wx -fo="$OUT/" -fe="$OUT/FMTEST.EXE" fmtest.c
ls -l "$OUT"/FMTEST.EXE
