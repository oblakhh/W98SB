@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM ADPCM playback: a tone in each of the three kinds, real mode and DOS/4GW.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
SBTEST /P4 > C:\SB\RES\P4.TXT
SBTEST /P26 > C:\SB\RES\P26.TXT
SBTEST /P2 > C:\SB\RES\P2.TXT
SBTEST32 /P4 > C:\SB\RES\P_P4.TXT
ECHO done > C:\SB\RES\DONE
