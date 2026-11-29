@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM SBHTEST.BAT - checks W98SB in this DOS box: SBTEST plays a quiet tone
REM six times on the emulated Sound Blaster 16, in real mode and under
REM DOS/4GW (SBTEST32), single-cycle, 8-bit and 16-bit auto-init DMA.
REM Run it from the folder it is in (double-click it). W98SBH.EXE must run
REM for the tone to be heard; the test passes without it. The results go to
REM SBHTEST.TXT in the same folder. SBHTEST /NOPAUSE does not wait for a key.
REM (BLASTER holds spaces, which IF cannot compare: FIND looks for its I.)
ECHO.%BLASTER%| FIND /I "I" > NUL
IF ERRORLEVEL 1 GOTO NOBLASTER
ECHO BLASTER from the environment: %BLASTER%
ECHO BLASTER from the environment: %BLASTER% > SBHTEST.TXT
GOTO RUN
:NOBLASTER
ECHO BLASTER is not set: using A220 I5 D1 H5 P330 T6, the installer's defaults.
ECHO Set BLASTER in C:\AUTOEXEC.BAT to match [W98SB] in SYSTEM.INI.
ECHO BLASTER not set, the installer's defaults used > SBHTEST.TXT
SET BLASTER=A220 I5 D1 H5 P330 T6
:RUN
ECHO 1/6 real mode, 8-bit single-cycle
SBTEST /S8 >> SBHTEST.TXT
ECHO 2/6 real mode, 8-bit auto-init
SBTEST /A8 >> SBHTEST.TXT
ECHO 3/6 real mode, 16-bit auto-init
SBTEST /A16 >> SBHTEST.TXT
ECHO 4/6 DOS/4GW, 8-bit single-cycle
SBTEST32 /S8 >> SBHTEST.TXT
ECHO 5/6 DOS/4GW, 8-bit auto-init
SBTEST32 /A8 >> SBHTEST.TXT
ECHO 6/6 DOS/4GW, 16-bit auto-init
SBTEST32 /A16 >> SBHTEST.TXT
ECHO.
ECHO Results (six lines, each should say PASS; the details are in SBHTEST.TXT):
FIND "IRQ(s) on IRQ" SBHTEST.TXT
ECHO.
IF NOT "%1"=="/NOPAUSE" PAUSE
