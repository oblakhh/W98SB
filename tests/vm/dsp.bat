@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM The DSP answers (reset, version). The single-cycle test follows.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
SBTEST /S8 > C:\SB\RES\S8.TXT
ECHO done > C:\SB\RES\DONE
