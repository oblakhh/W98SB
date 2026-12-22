@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM The OPL detection as Adlib Tracker II does it (FMTEST /R: a wait for the VGA retrace
REM instead of a clock), at 388h and at the Sound Blaster's 220h, next to the classic one.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
FMTEST /A388 /N /R > C:\SB\RES\AT2388.TXT
FMTEST /A220 /N /R > C:\SB\RES\AT2220.TXT
FMTEST /A388 /N > C:\SB\RES\FM388.TXT
ECHO done > C:\SB\RES\DONE
