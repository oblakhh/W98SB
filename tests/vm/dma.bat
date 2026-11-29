@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM What a program reads from the DMA controller during a transfer (count, address, page).
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
SBTEST /A8 > C:\SB\RES\A8.TXT
SBTEST /A16 > C:\SB\RES\A16.TXT
ECHO done > C:\SB\RES\DONE
