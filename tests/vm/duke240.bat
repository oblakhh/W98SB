@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM Duke Nukem 3D itself (files from --stage): the Apogee Sound System's start-up on the
REM emulated SB16 (DUKE3D.CFG: FX and music Sound Blaster, the VxD at 240/7/3/7, 16-bit stereo), then
REM the title sequence and the demo loop until the runner's time-out ends the DOS box.
C:
CD \SB
SET BLASTER=A240 I7 D3 H7 P330 T6
DUKE3D.EXE > C:\SB\RES\DUKE.TXT
ECHO done > C:\SB\RES\DONE
