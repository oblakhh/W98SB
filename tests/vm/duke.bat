@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM Duke Nukem 3D itself (files from --stage): the Apogee Sound System's start-up on the
REM emulated SB16 (DUKE3D.CFG: FX and music Sound Blaster, 220/5/1/5, 16-bit stereo), then
REM the title sequence and the demo loop until the runner's time-out ends the DOS box.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
DUKE3D.EXE > C:\SB\RES\DUKE.TXT
ECHO done > C:\SB\RES\DONE
