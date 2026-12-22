# W98SB: a Sound Blaster 16 for DOS games in Windows 98

Your Windows 98 PC has a PCI sound card and no ISA slot, so DOS games in
a DOS box find no Sound Blaster and stay silent. The usual way out is a
Sound Blaster emulator for pure DOS, which means leaving Windows each
time you want to play. **W98SB puts a Sound Blaster 16 inside Windows 98
instead.** Start the game from the desktop, and its digital sound, OPL3
FM music and General MIDI come out of whatever sound card Windows has a
driver for.

Version 0.6.0. The [release notes](RELEASE-NOTES.md)
tell you what it brings and what it was tested on.

## At a glance

- **A Sound Blaster 16 in every DOS box.** DSP 4.05 with 8- and 16-bit,
  mono and stereo playback, single-cycle and auto-init DMA, the older
  Sound Blaster and Sound Blaster Pro commands, and the SB16 mixer.
- **OPL3 FM music** at 388h and at the card's own ports, played by
  Nuked OPL3.
- **General MIDI** through an MPU-401 in UART mode at 330h, sent to
  Windows' MIDI output.
- **Any sound card with a working Windows 98 driver.** W98SB plays
  through Windows like any other program. It does not use the card's own
  DOS support and leaves the card itself alone.
- **Real-mode and DOS/4GW games** both work.
- **Joysticks** on the PC's game port keep working. W98SB leaves the
  game port (201h) alone, so a DOS box reaches it through Windows' own
  joystick support and the game port's Windows driver.
- **Not emulated:** recording (programs that record get silence) and
  ADPCM.

**Tested with** Duke Nukem 3D, Comanche 3, Doom, Doom II (FastDoom),
Hexen, F-22 Lightning II, TFX and Wolfenstein 3D, on a real Windows 98
SE PC with a PCI sound card. All of them play their sound effects and
their music, FM and General MIDI, in a DOS box. The settings each game
needed are in [docs/compat.md](docs/compat.md). In a busy Duke Nukem 3D
scene W98SB costs about 1.2 % of the CPU on that PC.

**What you need:**

- Windows 98 SE. Windows 95 and Windows 98 first edition are untested.
- A sound card that plays sound in Windows 98.
- An IRQ for the emulated Sound Blaster, ideally 5 or 7 (2 and 10 also
  work). It may be the one your real sound card already uses. W98SB then
  shares the IRQ with it, if the card's driver allows that.

## Quick start

1. Unzip `w98sb-0.6.0.zip`, for example to `C:\`. You get one folder,
   `W98SBKIT`.
2. Right-click `W98SB.INF` in that folder and choose **Install**. It is
   done within a second and shows no dialog. It copies `W98SB.VXD` and
   `W98SBH.EXE` to `C:\W98SB`, makes Windows load them at every start
   and sets `BLASTER=A220 I5 D1 H5 P330 T6` in `C:\AUTOEXEC.BAT`.
3. **Restart Windows.** The installer does not ask for it, but the
   driver loads only when Windows starts.
4. Turn the volume down, then double-click `W98SBKIT\TEST\SBHTEST.BAT`.
   You hear a quiet beep six times, and each of the six result lines
   says PASS. If a line says FAIL, see "Troubleshooting".
5. In each game's setup program choose Sound Blaster 16 (or Sound
   Blaster / Pro) at port 220, IRQ 5, DMA 1, high DMA 5. For music
   choose Sound Blaster / AdLib (FM), or General MIDI at port 330.

That's it. Have fun!

`INSTALL.TXT` in the kit ([INSTALL.md](INSTALL.md)) goes through every
step in detail: what the installer changes, installing by hand without
the INF, updating, and the files of the kit. To remove W98SB again, use
Control Panel > Add/Remove Programs > W98SB and restart Windows.

## Mind your ears

**W98SB plays whatever a DOS program sends, raised by 12 dB** (the
helper's `/V`). A game that turns its mixer up, a program that sends
garbage or a fault in the emulation can produce loud noise, up to full
volume. So:

- Prefer speakers or an external amplifier with a volume knob you can
  reach at once, ideally one whose maximum is limited.
- Turn the volume down before the first test and whenever you try a new
  game, then raise it step by step.
- Put headphones on only after you have heard the sound play at a sane
  level through them from a distance.
- If games are generally too loud, lower the helper's gain, for example
  `/V 6` (see "Settings").

## Settings

### The emulated card

The driver reads the `[W98SB]` section of `C:\WINDOWS\SYSTEM.INI` when
Windows starts. A key you leave out takes its default. After a change,
restart Windows, and change `BLASTER` in `C:\AUTOEXEC.BAT` and the
game's setup to match.

| Key | In `BLASTER` | Default | Meaning |
| --- | --- | --- | --- |
| `Port` | `A` | 220 | base port (hex), as on an SB16: 220, 240, 260 or 280 (tested: 220 and 240) |
| `Irq` | `I` | 5 | the Sound Blaster's IRQ: 2, 5, 7 or 10 (tested: 5 and 7). It may be your sound card's if its driver shares it |
| `Dma` | `D` | 1 | the 8-bit DMA channel: 0, 1 or 3 |
| `HDma` | `H` | 5 | the 16-bit DMA channel: 5, 6 or 7 |
| `Mpu` | `P` | 330 | the MPU-401's port (hex) |
| `Verbose` | | 0 | log detail. 1: transfers and DMA programming. 2: every port access |
| `Prof` | | 0 | 1: the profiling counters also time the game's interrupt handler |

The IRQ can be free, or the one your sound card uses, if the card's
driver lets others share it. Drivers of PCI cards usually do (tested
with a PCI card on IRQ 5). If the driver doesn't share, W98SB can't use
that IRQ, and the log tells you so (see "Troubleshooting").

### BLASTER

The installer puts this line into `C:\AUTOEXEC.BAT`, so every DOS box
inherits it:

    SET BLASTER=A220 I5 D1 H5 P330 T6

`T6` tells games the card is a Sound Blaster 16. Many games read only
this variable to find the card (FastDoom does). If it is missing, they
play no sound effects.

### The helper

The helper starts with Windows from the registry
(`HKLM\Software\Microsoft\Windows\CurrentVersion\Run`, value `W98SBH`)
with `C:\W98SB\W98SBH.EXE /Q 60 /LOG C:\W98SB\W98SBH.LOG`. To change an
option, edit that value with regedit. The everyday options:

| Option | Effect |
| --- | --- |
| `/Q ms` | How much sound is kept queued for Windows (default 60). Less means less delay. A driver that plays in bursts needs more (`/Q 100`, `/Q 200`). |
| `/P ms` | How much digital sound the helper keeps in reserve (default 30, 5 to 300). Less means less delay, but on a busy PC you may hear a short gap now and then. |
| `/M ms` | MIDI bytes are sent this long after the game wrote them (default 40, at most 500). The music's rhythm then stays even when the helper is held up briefly. |
| `/V dB` | Make-up gain on digital sound and FM, -24 to 24 (default 12), with a soft limiter instead of clipping. MIDI is not affected. |
| `/IDLE ms` | Close the sound device when no DOS program has played anything for this long (default 3000). MIDI closes after ten times as long. `/IDLE 0` keeps both open all the time. |
| `/LOG file` | When the helper ends, save the driver's log and the statistics to this file. |
| `/SAVELOG` | Save the running helper's log now, to its `/LOG` file. The sound keeps playing. |
| `/STOP` | End the running helper. Only one runs at a time. |

And the ones for testing and measuring:

| Option | Effect |
| --- | --- |
| `/WAV file` | Record the mix to a WAV file. This disturbs the game's timing, so use it for tests only. |
| `/NODEV` | Open no sound device (with `/WAV`, for tests). |
| `/ZERO` | Start or reset the driver's profiling counters. They cost nothing until then. |
| `/DUMP file` | Write the profiling counters to a file: port accesses, the 1 ms time-out, the delay from an interrupt request to the game's handler, the CPU's clock. Typical use: `/ZERO`, play for 30 s, `/DUMP C:\W98SB\PROF.TXT`. |

To start the helper by hand: Start > Run > `C:\W98SB\W98SBH.EXE /Q 60
/LOG C:\W98SB\W98SBH.LOG`. Without the driver it ends at once with exit
code 3, and its log says `device no W98SB.VXD`.

### Device Manager

The installer adds W98SB to Device Manager, under "Sound, video and game
controllers" as "Sound Blaster 16 Emulation (W98SB)". It shows no
resources there, because the emulated card exists only inside DOS boxes
and uses no hardware of its own.

To switch W98SB off without uninstalling it, open its Properties and
tick "Disable in this hardware profile", or select it and click Remove.
Either takes effect when Windows restarts, as Windows offers. The driver
then stays off and the helper ends quietly. To switch it on again,
untick the box, or after a Remove install `W98SB.INF` again.
Add/Remove Programs is what removes W98SB for good.

### The log

`C:\W98SB\W98SBH.EXE /SAVELOG` writes `C:\W98SB\W98SBH.LOG` at once, and
the sound keeps playing. The file holds the helper's statistics and the
driver's log: the settings it read and whether it got every port. Until
you ask for it, all of this stays in memory, so W98SB doesn't keep writing
to your disk (an SSD or an SD card) while you play. The helper also writes
the log when you stop it (`/STOP`). Windows' shutdown ends the helper
without writing it, and so does a crash, so save the log first.

## Game tips

- **DOS/4GW games on PCs with a lot of RAM.** Duke Nukem 3D, Doom and
  other DOS/4GW games can stop with "DOS/16M error: [6] not enough
  memory to load program". Right-click the game's EXE (or its
  shortcut), choose Properties > Memory, and set MS-DOS protected-mode
  (DPMI) memory to 65535 instead of Auto. This is a setting of the DOS
  box, and it happens without W98SB too.
- **Games that only read `BLASTER`.** FastDoom has no sound setup of
  its own and takes everything from `BLASTER`. If such a game is silent
  while others play, check the line in `C:\AUTOEXEC.BAT`.
- **FastDoom 0.8 and FM music.** With Adlib or Sound Blaster music
  FastDoom crashes shortly after the start. Choose General MIDI or no
  music in `FDSETUP.EXE`. The sound effects work with Sound Blaster.
- **Volume.** Without help, DOS games come out much quieter than
  Windows' own sounds, which is why the helper adds 12 dB. If that is
  too much or too little for your games, change `/V` in the helper's Run
  entry (`/V 6`, `/V 18`, ...) or use the game's own volume settings.
- **General MIDI** plays on Windows' default MIDI output. You choose it
  in Control Panel > Multimedia > MIDI.
- **Wrong MIDI instruments in every game.** The MIDI synthesizer is in
  a bad state. Stop the helper (`C:\W98SB\W98SBH.EXE /STOP`), play any
  MIDI file in Media Player, which resets the synthesizer, and start the
  helper again.

## Troubleshooting

### The game finds no Sound Blaster, or a sound test fails

This is also the place to look when `SBHTEST.BAT` says FAIL. Check that
the IRQ, port and DMA channels agree in all three places: `Irq=` in
`[W98SB]`, `I` in `BLASTER`, and the game's setup.

If they agree, look at the helper's log (see "The log"). When it says
`IRQ 5 is taken by a driver that does not share it`, another driver,
usually your sound card's, keeps that IRQ to itself. Choose an IRQ that
no device uses, for example 7 or 10, and set it in the same three
places. `INSTALL.TXT` shows how under "Choosing the IRQ".

### "DOS/16M error: [6] not enough memory to load program"

A DOS/4GW game (Duke Nukem 3D, Doom, ...) or `SBTEST32` stops with this
message on PCs with a lot of RAM. Set the DOS box's DPMI memory to 65535
(see "Game tips").

### Silence, although the game finds the card

Check that the helper is running: Ctrl+Alt+Del lists it as `W98sbh`.
Without the helper, games run normally but silently. Its log shows
whether it found the driver.

### One game plays no sound effects, although others work

The game reads only `BLASTER` (FastDoom does). Check the line in
`C:\AUTOEXEC.BAT` and restart Windows.

### No FM music, or no MIDI

Another Windows driver may already use port 388h or 330h. The driver's
log names every port it could not get.

### Instruments sound wrong

If General MIDI instruments are wrong in every game, reset the MIDI
synthesizer (see "Game tips").

### Too quiet or too loud

Change the helper's gain in its Run entry (`/V 18`, `/V 6`, ...) or the
game's own volume settings.

### Choppy sound or bursts

Raise the helper's queue: `/Q 100` or `/Q 200`.

### The sound comes late

The helper adds about 0.1 s: 30 ms in reserve (`/P`) and 60 ms queued
for Windows (`/Q`). When the PC was too busy for a moment, the helper
catches up again by itself within a few seconds. The rest of the delay
comes from your sound card's driver and the game. If your card plays
without bursts with a smaller queue, try `/Q 40`. The helper's log shows
the delays it saw.

### White noise on some sounds, with an Audigy or SB Live on a PC with lots of RAM

This one isn't W98SB's doing, it happens in Windows games too. Creative's
Audigy and SB Live cards fetch their sound data from memory themselves,
and they can only reach the first 2 GB. When Windows places a sound
buffer above that, the card plays whatever it finds there: white noise,
often only on longer sounds and only in some games. Limit Windows to 2 GB
in `C:\WINDOWS\SYSTEM.INI` and restart:

    [386Enh]
    MaxPhysPage=80000

Windows 98 has no use for more memory anyway.

## Known limits

- There is one emulated card for all DOS boxes. It belongs to the DOS
  box that last used it. Port accesses of Windows programs go to the
  real hardware.
- No recording (silence), no ADPCM (timed silence), no ASP/CSP, no
  MPU-401 interrupts.
- The sound comes about 0.1 s after the picture (see "The sound comes
  late"). During long pauses (level loads) a little digital sound can
  drop.
- The IRQ has to be free, or shared by your sound card's driver (see
  "Settings").
- Without the helper, games run normally but silently.
- Installing over an earlier installation sets `[W98SB]` and the
  helper's options back to the defaults and adds another `BLASTER` line
  (the last one counts).
  Removal turns the `BLASTER` lines into `REM` lines.
- The installer does not ask for the restart it needs.

Things that are still unsolved are listed in
[docs/open-points.md](docs/open-points.md).

## How it works

W98SB is two programs. `W98SB.VXD` is a Windows 98 driver that pretends
to be the card. Inside every DOS box it answers the
Sound Blaster's ports the way an SB16 would, with the timing of the real
card, and it plays the DMA transfers and raises the interrupts games
expect. Your real sound card stays with its Windows driver the whole
time.

`W98SBH.EXE` is a small helper without a window that starts with
Windows. It takes what the game sent to the emulated card and plays it
through Windows' own sound output, like any Windows program: digital
sound, FM music (emulated with Nuked OPL3) and General MIDI (sent to
Windows' MIDI output). If you want to know more,
[docs/design.md](docs/design.md) explains all of it.

## Reporting a problem

Use the project's issue tracker. Reports from other sound cards and
games are welcome, good news included. It helps a lot if you send:

- the helper's log (run `C:\W98SB\W98SBH.EXE /SAVELOG` right after the
  problem, then take `C:\W98SB\W98SBH.LOG`),
- the first line of `VERSION.TXT`,
- your sound card and its driver,
- the game and its sound settings,
- what you heard.

## Licenses

W98SB's own code and documents are under the MIT license
([LICENSE](LICENSE), `LICENSE.TXT` in the kit), Copyright (c) 2026 W98SB
contributors.

- `W98SBH.EXE` contains **Nuked-OPL3-fast** by Tony Gies, a faster
  version of **Nuked OPL3** by Nuke.YKT, unmodified, under the GNU LGPL
  2.1 or later ([win98/helper/nuked/](win98/helper/nuked/),
  `NUKEDOPL.TXT` in the kit). Its complete source, and the helper's, is
  this repository, https://github.com/oblakhh/W98SB, and the source
  archive on each release's page,
  https://github.com/oblakhh/W98SB/releases.
- `W98SB.VXD` and the DOS test programs contain parts of the **Open
  Watcom** C run-time library, covered by the Sybase Open Watcom Public
  License 1.0. Its source is available under that license from
  https://github.com/open-watcom/open-watcom-v2. Each of these programs
  carries the same notice in the file itself.
- `TEST\DOS4GW.EXE` is the **DOS/4GW** 1.97 extender as distributed
  with Open Watcom, for the test program `SBTEST32.EXE`
  (`TEST\DOS4GW.TXT`).

<!-- kit-end: install/kit.sh leaves this line and everything below out of README.TXT -->

## For developers

### Building

You build on Linux with GNU make, gcc, python3, Open Watcom V2 (in
`/opt/watcom`, or `WATCOM=`) and MinGW-w64 (`i686-w64-mingw32-gcc`):

    make            # W98SB.VXD, W98SBH.EXE, the VM runner, the DOS test programs
    make test       # the SB core's host tests and the version check
    make kit        # the kit: build/kit/W98SBKIT/ and build/w98sb-0.6.0.zip
    make clean

If you would rather not install the toolchain, `tools/docker-build.sh`
does the same in a container with Docker or Podman: it runs
`tools/build_all.sh` (make, make test, make kit) in the image of
[docker/Dockerfile](docker/Dockerfile). The requirements, the flags, the
version and the release workflows are in [docs/build.md](docs/build.md).

### Testing

`make test` needs nothing but gcc and python3. The Windows 98 tests run
in a QEMU VM with **your own Windows 98 SE disk image**, which is not
part of the repository. `tools/qemu/vmtest.sh sbtest` runs the SBTEST
suite in a DOS box. `tools/qemu/insttest.sh` installs the kit's INF,
uses what it installed and removes it again.
[docs/testing.md](docs/testing.md) has the levels, what the image needs
and what each run shows when all is well.

### Contributing

Changes are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) tells you what
the code relies on, what to test before a change goes in, and how the
documents are written.

### Documentation

| Document | What you find there |
| --- | --- |
| [INSTALL.md](INSTALL.md) | installing, checking, updating and removing W98SB, step by step |
| [docs/design.md](docs/design.md) | how W98SB works inside: scope, architecture, the Windows 98 services it uses and their sources, the timing model, the interrupt, the helper protocol, the measurements, the decisions |
| [docs/open-points.md](docs/open-points.md) | what is still unsolved, and what would settle each point |
| [docs/build.md](docs/build.md) | requirements, targets, the build flags and why, the version, the container, CI and releases, the installer and the kit |
| [docs/testing.md](docs/testing.md) | the test VM and what it needs, every test run and what it shows |
| [docs/compat.md](docs/compat.md) | the games and test programs we tried, and the settings each needed |
| [CONTRIBUTING.md](CONTRIBUTING.md) | how to work on the code, the tests, the documents and the commits |

Every code folder has a `README.md` with its files and how to build,
use and test them.

### Repository layout

| Path | What |
| --- | --- |
| `win98/vxd/`, `win98/core/` | `W98SB.VXD`: the VMM, VPICD, VDMAD and VTD glue, and the portable SB16 core |
| `win98/helper/` | `W98SBH.EXE`, with Nuked OPL3 in `nuked/` |
| `win98/include/` | `w98sb.h` (what the VxD and the helper share), `version.h` (the version) |
| `win98/w98run/`, `win98/tests/` | the test VM's runner, the core's host test and `IRQHOG.VXD` |
| `install/` | the INF, the kit script, the test batch file |
| `tests/vm/` | batch files the test VM runs in a DOS box |
| `tools/` | DOS test programs (`dos/`), the test VMs (`qemu/`), build and release scripts |
| `docker/`, `.github/workflows/` | the build container, CI and releases |
| `docs/` | the documentation (the table above) |

## Acknowledgements

W98SB stands on the work of others:

- **Nuked OPL3** by Nuke.YKT, the OPL3 emulation in the helper
  ([github.com/nukeykt/Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3)),
  in the faster version **Nuked-OPL3-fast** by Tony Gies
  ([github.com/tgies/Nuked-OPL3-fast](https://github.com/tgies/Nuked-OPL3-fast)).
- **Open Watcom V2**, which builds the VxD and the DOS programs and ships
  DOS/4GW ([github.com/open-watcom/open-watcom-v2](https://github.com/open-watcom/open-watcom-v2)),
  and **MinGW-w64**, which builds the helper ([mingw-w64.org](https://www.mingw-w64.org/)).
- **QEMU**, the test VM and the DOS test machines
  ([qemu.org](https://www.qemu.org/)), with **FreeDOS** in the latter
  ([freedos.org](https://www.freedos.org/)).
- References for interface facts (no code taken): Ralf Brown's Interrupt
  List, the Windows 3.1 and Windows 95 DDK documentation in their public
  mirrors, the headers of JHRobotics'
  [vmdisp9x](https://github.com/JHRobotics/vmdisp9x), Jonathan Campbell's
  [doslib](https://github.com/joncampbell123/doslib) and Creative's Sound
  Blaster Series Hardware Programming Guide.
  [VSBHDA](https://github.com/Baron-von-Riedesel/VSBHDA) and
  [DOSBox](https://www.dosbox.com/) were read for behaviour only.
  [docs/design.md](docs/design.md) section 3 names the source of every
  service number.

## A note on AI

Most of the code and the documentation of W98SB was written by AI coding
agents, directed by one person. In today's words, it was largely "vibe
coded". That is not the whole story, though. Every finding about Windows
98's drivers was checked in a Windows 98 VM and written down with how it
was seen. The emulation's timing is checked on Linux with every build.
The installer is installed, used and removed again in the VM before a
release. The games named above were played with sound by a person on a
real PC. Bugs certainly remain. If you find one, please report it.
