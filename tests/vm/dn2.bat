@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM Duke Nukem II (files from EXTRA= or --stage): its intro plays ADPCM effects, then
REM the title and the demo until the runner's time-out ends the DOS box.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
NUKEM2.EXE
ECHO done > C:\SB\RES\DONE
