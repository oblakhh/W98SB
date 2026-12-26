#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# build.sh - TICKTEST.EXE (16-bit DOS, Open Watcom) into build/dos/ticktest/.
set -eu
cd "$(dirname "$0")"
REPO=$(cd ../../.. && pwd)
WATCOM=${WATCOM:-/opt/watcom}
OUT=$REPO/build/dos/ticktest
mkdir -p "$OUT"
WATCOM=$WATCOM PATH=$WATCOM/binl64:$PATH INCLUDE=$WATCOM/h \
  wcl -q -bt=dos -ms -3 -s -ox -wx -fo="$OUT/" -fe="$OUT/TICKTEST.EXE" ticktest.c
ls -l "$OUT"/TICKTEST.EXE
