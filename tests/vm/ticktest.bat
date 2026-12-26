@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM The clock test: TICKTEST in a window, then in VGA mode 13h (full screen).
C:
CD \SB
TICKTEST > C:\SB\RES\TT.TXT
TICKTEST /G > C:\SB\RES\TTG.TXT
ECHO PASS > C:\SB\RES\DONE.TXT
