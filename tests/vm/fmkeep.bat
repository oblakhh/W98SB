@ECHO OFF
REM SPDX-License-Identifier: MIT
REM Copyright (c) 2026 W98SB contributors
REM FM through a new helper: FMTEST writes two instruments and plays them,
REM the helper is started anew, and FMTEST /K strikes the two keys again
REM without writing the instruments. The second recording has both notes.
C:
CD \SB
SET BLASTER=A220 I5 D1 H5 P330 T6
FMTEST > C:\SB\RES\FM1.TXT
C:\WINDOWS\COMMAND\START.EXE C:\SB\W98SBH.EXE /NODEV /WAV C:\SB\RES\MIX2.WAV /LOG C:\SB\RES\H2.LOG /RESTART
C:\WINDOWS\COMMAND\CHOICE.COM /C:N /N /T:N,06 > NUL
FMTEST /K > C:\SB\RES\FM2.TXT
C:\WINDOWS\COMMAND\CHOICE.COM /C:N /N /T:N,02 > NUL
ECHO done > C:\SB\RES\DONE
