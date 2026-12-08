# W98SB release notes

W98SB gives MS-DOS programs in Windows 98 DOS boxes a Sound Blaster 16.
It is a static VxD (`W98SB.VXD`) and a Win32 helper (`W98SBH.EXE`) that
plays the sound through Windows' own sound output. Below you find what
each release brings, newest first. In the kit this file is
`RELNOTES.TXT`. To install, follow `INSTALL.TXT` (`INSTALL.md`). The
settings and troubleshooting are in `README.TXT` (`README.md`).

## W98SB 0.5.0 (2026-12-08)

The first public release.

### What it does

- **Sound Blaster 16** in every DOS box of Windows 98: DSP 4.05 with 8-
  and 16-bit, mono and stereo playback, single-cycle and auto-init DMA,
  the SB and SB Pro commands, the SB16 mixer. The timing is that of the
  real card, taken from the PC's timer, so games see a card that behaves
  like one.
- **OPL3 FM** at 388h and at the card's own ports, played by Nuked OPL3
  in the helper.
- **MPU-401** in UART mode at 330h: General MIDI to Windows' MIDI output.
- Real-mode games and DOS/4GW games alike. The emulated IRQ is shared
  through VPICD and needs no free hardware IRQ.
- **An installer**: right-click `W98SB.INF` > Install, removal through
  Add/Remove Programs.
- **The helper's options**: the queue (`/Q`, default 60 ms), the MIDI
  delay (`/M`, 40 ms), a make-up gain with a soft limiter (`/V`, 12 dB),
  the log (`/LOG`), profiling counters (`/ZERO`, `/DUMP`). The helper
  opens the sound card only while a DOS program plays and closes it after
  3 s of silence (`/IDLE`), so a hung Windows can't leave the card
  looping its last buffer.
- A check in the kit: `TEST\SBHTEST.BAT` plays SBTEST's tone in six modes.

### What you need

Windows 98 SE, a sound card with a Windows 98 driver, and a Sound Blaster
IRQ (5 or 7, also 2 or 10) the real card does not use. Windows 95 and
Windows 98 first edition are untested.

### Tested on

- A real Windows 98 SE PC with a PCI sound card: the SBTEST suite
  passes. Duke Nukem 3D, Comanche 3, Doom, Doom II (FastDoom 0.8), Hexen,
  F-22 Lightning II, TFX and Wolfenstein 3D play effects and music in DOS
  boxes. W98SB costs about 1.2 % of the CPU in a busy Duke Nukem 3D
  scene.
- A test VM (Windows 98 SE in QEMU): the SBTEST suite in both interrupt
  modes, FMTEST, Duke Nukem 3D's demo loop with effects and FM music, and
  the installer (install, use, removal).

### Known limits and issues

- DOS/4GW games on PCs with a lot of RAM stop with "DOS/16M error: [6]"
  until you set the DOS box's DPMI memory to 65535 (`README.TXT`,
  "Game tips").
- No recording, ADPCM, ASP/CSP or MPU-401 interrupts. (Joysticks on the
  game port work through Windows' own joystick support.)
- One emulated card for all DOS boxes.
- The sound lags the game by about 60 ms (FM 20 ms, MIDI 40 ms more).
  The interrupt reaches the game's handler about one block period late,
  about 12 ms in Duke Nukem 3D set to 22 kHz. No game we tried minds.
- Installing over an earlier installation sets `[W98SB]` back to the
  defaults and adds another `SET BLASTER` line. The installer does not
  ask for the restart it needs, so restart Windows yourself.
