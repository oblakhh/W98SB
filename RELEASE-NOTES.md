# W98SB release notes

W98SB gives MS-DOS programs in Windows 98 DOS boxes a Sound Blaster 16.
It is a Windows driver (`W98SB.VXD`) and a small helper program
(`W98SBH.EXE`) that plays the sound through Windows' own sound output.
Below you find what each release brings, newest first. In the kit this
file is `RELNOTES.TXT`. To install, follow `INSTALL.TXT` (`INSTALL.md`).
The settings and troubleshooting are in `README.TXT` (`README.md`).

## W98SB 0.6.0 (2026-12-22)

### What's new

- **W98SB can share its IRQ with your sound card.** You no longer have
  to find an IRQ that your sound card doesn't use. W98SB now takes its
  IRQ only when a DOS game first uses the Sound Blaster, so your sound
  card always gets its own first and keeps playing. If the card's driver
  lets others share the IRQ, both work side by side. Drivers of PCI
  cards usually do (tested with a PCI sound card on IRQ 5 with Duke
  Nukem 3D, Doom and Comanche 3). If the driver doesn't share, games get
  no Sound Blaster interrupt, the helper's log says that the IRQ is
  taken, and you choose another one. In that case 0.5.0 quietly raised
  the interrupt in a second way that some games didn't get along with
  (no sound effects, crackling). W98SB no longer does that, so what
  plays, plays properly.
- **The sound no longer falls behind.** When the PC was too busy for the
  helper for a moment, the sound could stay up to half a second behind
  the picture for the rest of the game. The helper now catches up by
  itself within a few seconds. The new option `/P` sets how much digital
  sound it keeps in reserve (default 30 ms).
- **Device Manager.** W98SB shows up under "Sound, video and game
  controllers". Disabling or removing it there switches W98SB off at the
  next start of Windows.
- **No more `device=` line in `SYSTEM.INI`.** The installer now makes
  Windows load the driver through the registry, and removes the line of
  0.5.0 when you install over it. If a `device=` line is left from an
  installation by hand, W98SB still loads only once.
- **Music programs find the FM chip on fast PCs and in virtual
  machines.** Some programs check the FM chip's timers by waiting for
  the screen's refresh, which is over at once in a DOS window. The
  timers now also run out while a program keeps asking for them. This
  was reported for Adlib Tracker II.
- **FM music needs less computing power.** The FM chip is now emulated by
  Nuked-OPL3-fast, a faster version of the same emulation. In our test it
  took less than half the time, which leaves slower PCs more room for the
  game.
- **Save the log while you play.** `C:\W98SB\W98SBH.EXE /SAVELOG` writes
  the helper's log at once, and the sound keeps playing. Before, you had
  to stop the helper. The log stays in memory until you ask for it, so
  W98SB doesn't wear out an SSD or SD card.

### Updating from 0.5.0

Unzip the new kit and install its `W98SB.INF` over the old installation,
then restart Windows. The installer sets the `[W98SB]` settings back to
their defaults and adds a new `SET BLASTER` line with IRQ 5 to
`C:\AUTOEXEC.BAT`. So if you had chosen another IRQ, port or DMA
channel, set it again in both places before you restart (`INSTALL.TXT`,
"Choosing the IRQ" and "Updating"). Options you had changed in the
helper's start entry, such as `/V`, go back to the installer's as well.

### Tested on

- A real Windows 98 SE PC with a Sound Blaster Audigy 2 ZS, whose driver
  shares its IRQ: Duke Nukem 3D, Doom and Comanche 3 on the card's IRQ 5
  and on a free IRQ 7, the sound delay measured with the helper's log,
  and the installer installed over a hand-made setup. The new FM
  emulation with Doom, Hexen, Duke Nukem 3D, Comanche 3 and Adlib
  Tracker II.
- A test VM (Windows 98 SE in QEMU): the SBTEST suite, an IRQ held by
  another driver, the installer (installing over 0.5.0, Device Manager's
  Disable and Remove, removal), and Duke Nukem 3D's and Doom's demos.

### Known limits

- Your sound card's driver has to share the IRQ, or the IRQ has to be
  one that no device uses. The helper's log tells you when neither is
  the case (`README.TXT`, "Troubleshooting").
- The helper adds about 0.1 s between the game and your speakers
  (`README.TXT`, "The sound comes late").
- Installing over an earlier installation still sets `[W98SB]` back to
  the defaults and adds another `SET BLASTER` line. The installer still
  does not ask for the restart it needs.
- Doom II with FastDoom 0.8 crashes with Adlib or Sound Blaster music.
  Choose General MIDI or no music in its setup (`FDSETUP.EXE`). With
  0.5.0 it didn't find the FM chip and played no FM music at all.
- The other limits of 0.5.0 below still apply, except what it says about
  the IRQ and the sound delay.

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
