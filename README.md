# W98SB: a Sound Blaster 16 for DOS games in Windows 98

Your Windows 98 PC has a PCI sound card and no ISA slot, so DOS games in
a DOS box find no Sound Blaster and stay silent. The usual way out is a
Sound Blaster emulator for pure DOS, which means leaving Windows each
time you want to play. **W98SB puts a Sound Blaster 16 inside Windows 98
instead.** Start the game from the desktop, and its digital sound, OPL3
FM music and General MIDI come out of whatever sound card Windows has a
driver for.

Version 0.9.0. The [release notes](RELEASE-NOTES.md)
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
- **Sound in step with the picture.** On sound cards whose driver has
  DirectSound hardware buffers (the SB Live and Audigy with Creative's
  drivers do), effects and FM music play without a delay you would
  notice. On every other card they come about a tenth of a second
  after the picture. W98SB picks the way by itself.
- **A Settings page in Device Manager.** It shows whether everything
  runs, and three choices trade a shorter delay against more safety
  from gaps.
- **A timer fix for DOS games.** Games that reset the PC's timer many
  times a second stutter in any Windows 98 DOS box. With W98SB they
  play smoothly. On by default.
- **Real-mode and DOS/4GW games** both work.
- **Joysticks** on the PC's game port keep working. W98SB leaves the
  game port (201h) alone, so a DOS box reaches it through Windows' own
  joystick support and the game port's Windows driver.
- **ADPCM sound**, the compressed effects of some early Sound Blaster
  games, plays too.
- **FM sound for Windows games** that write to the sound card's FM chip
  themselves, on PCs without such a chip. Off by default.
- **Not emulated:** recording (programs that record get silence).

**Tested with** Duke Nukem 3D, Blood, Comanche 3, Doom, Doom II
(FastDoom), Hexen, F-22 Lightning II, Wolfenstein 3D, Terminal Velocity, Commander
Keen 4, Warcraft II (demo), Epic Pinball, One Must Fall 2097, Jazz
Jackrabbit, Tyrian, Duke Nukem II, Adlib Tracker II, the demos of Sam &
Max Hit the Road, King's Quest VI and Day of the Tentacle, and the
Windows game Warpath, on a real Windows 98 SE PC with a PCI sound card.
A few of them need a setting or a patch first: the project's
`docs/compat.md` has a line for each game.

**What you need:**

- Windows 98 SE. Windows 95 and Windows 98 first edition are untested.
- A sound card that plays sound in Windows 98. If its driver also has
  DirectSound hardware buffers (and DirectX is installed), the sound
  plays in step with the picture.
- An IRQ for the emulated Sound Blaster, ideally 5 or 7 (2 and 10 also
  work). It may be the one your real sound card already uses. W98SB then
  shares the IRQ with it, if the card's driver allows that.

## Quick start

1. Unzip `w98sb-0.9.0.zip`, for example to `C:\`. You get one folder,
   `W98SBKIT`.
2. Right-click `W98SB.INF` in that folder and choose **Install**. It is
   done within a second and shows no dialog. It copies W98SB's
   files to `C:\W98SB`, makes Windows load them at every start
   and sets `BLASTER=A220 I5 D1 H5 P330 T6` through a line in
   `C:\AUTOEXEC.BAT`.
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

**W98SB plays whatever a DOS program sends**. A game
that turns its mixer up, a program that sends garbage or a fault in the
emulation can produce loud noise, up to full volume. So:

- Prefer speakers or an external amplifier with a volume knob you can
  reach at once, ideally one whose maximum is limited.
- Turn the volume down before the first test and whenever you try a new
  game, then raise it step by step.
- Put headphones on only after you have heard the sound play at a sane
  level through them from a distance.
- Leave "Volume boost" on the Settings page off until you know how
  loud a game is (see "Too quiet or too loud").

## Settings

### The emulated card

The driver reads the `[W98SB]` section of `C:\WINDOWS\SYSTEM.INI` when
Windows starts. A key you leave out takes its default. After a change,
restart Windows twice: at the first start the card takes the new
settings and W98SB writes `BLASTER` to match, and from the second start
on DOS programs get it (see "BLASTER" below). Then change each game's
setup to match.

| Key | In `BLASTER` | Default | Meaning |
| --- | --- | --- | --- |
| `Port` | `A` | 220 | base port (hex), as on an SB16: 220, 240, 260 or 280 (tested: 220 and 240) |
| `Irq` | `I` | 5 | the Sound Blaster's IRQ: 2, 5, 7 or 10 (tested: 5 and 7). It may be your sound card's if its driver shares it |
| `Dma` | `D` | 1 | the 8-bit DMA channel: 0, 1 or 3 |
| `HDma` | `H` | 5 | the 16-bit DMA channel: 5, 6 or 7 |
| `Mpu` | `P` | 330 | the MPU-401's port (hex) |

The IRQ can be free, or the one your sound card uses, if the card's
driver lets others share it. Drivers of PCI cards usually do (tested
with a PCI card on IRQ 5). If the driver doesn't share, W98SB can't use
that IRQ, and the log tells you so (see "Troubleshooting").

The driver's keys for diagnosis are in `SETTINGS.TXT` (the project's
`docs/settings.md`).

### BLASTER

Every DOS box gets this variable:

    BLASTER=A220 I5 D1 H5 P330 T6

`T6` tells games the card is a Sound Blaster 16. Many games read only
this variable to find the card (FastDoom does). If it is missing, they
play no sound effects. To see it, type `SET` in a DOS box.

It comes from the line `SET BLASTER=A220 I5 D1 H5 P330 T6` in
`C:\AUTOEXEC.BAT`, as with a real card in the old days. You don't need
to edit it: whenever Windows starts, the helper compares the line with
the card's settings in `[W98SB]` and writes it anew if they differ.
`AUTOEXEC.BAT` has run by then, so the new `BLASTER` counts from the
next start on. Until then the Settings page says so in its Driver line,
for example "Running, but BLASTER is not A220 I7 D1 H5 P330: restart
Windows". If you are in a hurry, change the line yourself together with
`[W98SB]`, and one restart does it.

The helper touches only lines of exactly that form. A `SET BLASTER`
line that looks different, as a real sound card's installer writes it,
stays, and W98SB's line goes after it, because DOS keeps the last one.
Before its first change the helper saves your `AUTOEXEC.BAT` as
`C:\W98SB\AUTOEXEC.OLD`.

If the message stays after a restart, something else sets `BLASTER`
later, for example a batch file you start games with.

### The helper

`W98SBH.EXE` starts with Windows and has no window. Ctrl+Alt+Del lists
it as `W98sbh`. What you would want to change about it is on the
Settings page (see "Device Manager" below). It also has options for its
start line, for example for a delay between the page's three choices.
They are in `SETTINGS.TXT`.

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

#### The Settings page

The entry's Properties have a page called **Settings** (Control Panel >
System > Device Manager > Sound, video and game controllers > Sound
Blaster 16 Emulation (W98SB) > Properties > Settings).

![The Settings page of W98SB in Device Manager](docs/img/settings.png)

The upper half is the status. It tells you whether the driver and the
helper run and which way digital sound and FM music go, each in a
line:

- "DirectSound (hardware buffers)": the sound goes straight to your
  sound card, without a delay you would notice. W98SB takes this way by
  itself when DirectX is installed and your sound card's driver offers
  DirectSound hardware buffers. Sound cards with hardware mixing do,
  for example the SB Live and Audigy with Creative's own drivers.
  Onboard sound and plain ISA cards usually don't.
- "Compatible path": the way that works with every sound card. It
  keeps a reserve so that the sound has no gaps when Windows keeps
  W98SB waiting, and so the sound comes about a tenth of a second after
  the picture. The reason is in brackets: "forced by setting" (the
  check box below), "hardware buffers not available" (your sound card's
  driver has none), "sound arrived too late" (see below) or
  "DirectSound not available" (anything else, the log has the exact
  reason).
- "Idle" means nothing has played since the helper started.

General MIDI goes to Windows' MIDI output either way.

"Buffers" shows how far ahead sound is buffered on the way it takes,
for example "Digital sound: 90 ms, FM: 80 ms". That is nearly all of
the delay W98SB adds. While nothing has played you see the figures of
both ways. The page keeps itself up to date while it is open, so you
can start a game and look. While the helper is not running the three
lines show a dash.

Below the status is the buffer size. A smaller buffer means the sound
is closer to the picture, and a larger one means more reserve for the
moments when Windows keeps W98SB waiting. Without enough reserve you
hear short gaps or crackling. Each choice sets both ways, so you don't
need to know which one your sound card takes.

| Choice | Compatible path | DirectSound | For |
| --- | --- | --- | --- |
| Aggressive | digital sound 60 ms, FM 60 ms | digital sound 5 ms (up to 20), FM 13 ms | the fastest. Short gaps are possible. |
| Balanced | digital sound 90 ms, FM 80 ms | digital sound 5 ms (up to 40), FM 23 ms | the safe choice in most cases. The installer chooses it. |
| Relaxed | digital sound 150 ms, FM 120 ms | digital sound 10 ms (up to 60), FM 43 ms | slower PCs, if sound stutters. |

With DirectSound the buffer for digital sound adapts itself: when a
game keeps W98SB waiting, so that its sound arrives late and in a
lump, the buffer grows, up to the figure in brackets. If even that is
not enough, that game's digital sound takes the compatible path for a
while, and the status says "Compatible path (sound arrived too late)".

If your card has no DirectSound hardware buffers, try Aggressive first
and go back to Balanced when you hear gaps. If the sound crackles or
has gaps with DirectSound, choose Relaxed.

**Always use compatible path** keeps all sound on the compatible path,
also on a sound card that has DirectSound hardware buffers. It is off
after the installation. Tick it to compare the two ways, or when
DirectSound gives trouble on your card.

**Fix the timer for DOS games** is on after the installation. Some
games set the PC's timer to a new rate many times a second. Windows 98
makes them wait each time, and such a game stutters and its sound
breaks up in any DOS box, with or without W98SB. With the box ticked
the game gets its rate at once, as on a PC without Windows. Games that
leave the timer alone are not touched. The clock in the taskbar can
step by a second now and then during such a game. Clear the box if a
game behaves differently with it than without. When ticking the box
needs a restart of Windows, or the fix cannot work on your Windows
(it is made for Windows 98 SE), the page says so beside the box.

**Emulate OPL3 chip for Windows games** is off after the installation. A
few 16-bit Windows games, Warpath for one, write to the FM chip of a sound
card themselves instead of playing MIDI. On a PC without such a chip
they stay silent. With the box ticked W98SB plays their FM sound, as
it does for DOS games. Leave it off when your sound card has a real FM
chip, or when Windows plays MIDI through an FM driver: their sound
would then go to W98SB and no longer to the chip.

**Volume boost** makes digital sound and FM music louder: Off, +6 dB
or +12 dB. It is off after the installation, so every game plays as
clean as it sends its sound. Most games have volume settings of their
own, so try those first. Choose a boost when a game stays too quiet,
for example its effects next to General MIDI music. A game that
already plays at full level then sounds overdriven, because a boost
has to bend the loudest peaks (see "Too quiet or too loud").

OK works at once. A running game goes silent for a moment, and its FM
music goes on with the next notes. Options in the helper's start line
win over the choices here (`SETTINGS.TXT`).

**Export log** writes a text file `W98SB-log.txt` to your desktop and
tells you where it is. It holds the page's status, your settings and
the helper's log, saved at that moment while the sound plays on. It is
the file to send with a problem report. Each export replaces the file
of the one before (its first line has the date and time), so rename it
if you want to keep one. When the helper is not running, you get the
status and the log of its last run, and the message says so.

### The log

**Export log** on the Settings page is all you need for a problem
report. Until you ask for it, the log stays in memory, so W98SB doesn't
keep writing to your disk while you play. Windows' shutdown and a crash
end the helper without writing it, so export it first. The other ways
to save it are in `SETTINGS.TXT`.

## Game tips

- **FastDoom: use 1.3.0.** FastDoom 0.8 crashes with Adlib or Sound
  Blaster music, and it can stop with a page fault when you start it
  after another game. FastDoom 1.3.0 does neither. If its Adlib music
  is very quiet, raise the music volume in the game. The project's
  `docs/compat.md` has what helps if you stay with 0.8.
- **A game stutters and its sound breaks up** in a Windows 98 DOS box,
  although the PC is fast enough (Epic Pinball does). That is what
  "Fix the timer for DOS games" on the Settings page is for, and it is
  on unless you cleared it.
- **General MIDI** plays on Windows' default MIDI output. You choose it
  in Control Panel > Multimedia > MIDI.
- **DOS/4GW games on PCs with a lot of RAM** can stop with "DOS/16M
  error: [6]". The cure is under "Troubleshooting".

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
message on PCs with a lot of RAM. Right-click the game's EXE (or its
shortcut), choose Properties > Memory, and set MS-DOS protected-mode
(DPMI) memory to 65535 instead of Auto. This is a setting of the DOS
box, and it happens without W98SB too.

### Silence, although the game finds the card

Check that the helper is running: Ctrl+Alt+Del lists it as `W98sbh`.
Without the helper, games run normally but silently. Its log shows
whether it found the driver.

### One game plays no sound effects, although others work

The game reads only `BLASTER` (FastDoom does). Type `SET` in a DOS box
and compare `BLASTER` with the card's settings (see "BLASTER" under
"Settings").

### No FM music, or no MIDI

Another Windows driver may already use port 388h or 330h. The driver's
log names every port it could not get.

### Instruments sound wrong

If General MIDI instruments are wrong in every game, the MIDI
synthesizer is in a bad state. Stop the helper (`C:\W98SB\W98SBH.EXE
/STOP`), play any MIDI file in Media Player, which resets the
synthesizer, and start the helper again.

### Too quiet or too loud

Try the game's own volume settings first. If a game stays too quiet,
choose +6 dB or +12 dB at "Volume boost" on the Settings page in Device
Manager. It makes digital sound and FM music louder in all games.
General MIDI is not affected. Its volume is Windows' own.

W98SB up to 0.7.0 always played with +12 dB. Since 0.8.0 the boost is
off unless you choose it, so after an update everything is quieter than
before. Choose +12 dB to get the old loudness back.

With a boost, a game that plays at full level sounds overdriven: Sam &
Max Hit the Road's AdLib music does with +12 dB. Choose a smaller boost
or Off for such a game.

For a step between the page's three, or to make everything quieter,
give the helper the option `/V` (`SETTINGS.TXT`). It wins over the
page's choice.

### Choppy sound or bursts

Some sound card drivers need more sound waiting than others. Both WDM
drivers we have tried do. W98SB notices that and buffers more by itself, so a game's
first seconds may have gaps that then stop. If they come back each time
you play, or do not stop, choose Relaxed on the Settings page in Device
Manager. When you close the game's window, the buffer goes back to its
short length for the next game.

### The sound comes late

Look at the Settings page in Device Manager. If it says that your sound
goes through DirectSound, W98SB adds no delay you would notice. On the
compatible path it adds about a tenth of a second with Balanced. If
your card plays without gaps with less, choose Aggressive. The Buffers
line on the page shows the figures. The rest of a delay comes from your
sound card's driver and the game.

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
  box that last used it. Windows programs don't see it, except for its
  FM chip when "Emulate OPL3 chip for Windows games" is ticked.
- No recording (silence), no ASP/CSP, no MPU-401 interrupts.
- On a sound card without DirectSound hardware buffers the sound comes
  about 0.1 s after the picture. During long pauses (level loads) a
  little digital sound can drop.
- The volume boost on the Settings page raises digital sound and FM
  music alike, and a game with loud FM music can sound overdriven with
  it (see "Too quiet or too loud").
- The IRQ has to be free, or shared by your sound card's driver (see
  "Settings").
- Without the helper, games run normally but silently.
- The timer fix works on Windows 98 SE, the one Windows it has run on.
  On another Windows it stays off and the Settings page says so.
- After a change of the card's settings in `[W98SB]`, `BLASTER` follows
  one restart of Windows later (see "BLASTER").
- Installing over an earlier installation keeps the card's settings and
  your choices on the Settings page, but sets the helper's start line
  back to the installer's, so options you added there are gone.
- The installer does not ask for the restart it needs.

Things that are still unsolved are listed in the project's
`docs/open-points.md`.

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
Windows' MIDI output). Where the sound card has DirectSound hardware
buffers, the driver writes the digital sound into one of them itself
and the helper plays FM music through another, which is quicker. If you
want to know more, the project's `docs/design.md` explains all of it.

## Reporting a problem

Use the project's issue tracker. Reports from other sound cards and
games are welcome, good news included. It helps a lot if you send:

- the helper's log, taken right after the problem: **Export log** on the
  Settings page in Device Manager puts it on your desktop as
  `W98SB-log.txt` (or run `C:\W98SB\W98SBH.EXE /SAVELOG` and take
  `C:\W98SB\W98SBH.LOG`),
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
- `W98SB.VXD` contains the codec for Creative's ADPCM of **SoX** (Sound
  eXchange, a part of its library libSoX), (c) 2007-8
  robs@users.sourceforge.net, changed for W98SB, under the GNU LGPL 2.1
  or later ([win98/core/sox/](win98/core/sox/), `SOXADPCM.TXT` in the
  kit). Its complete source, and the driver's, is this repository,
  https://github.com/oblakhh/W98SB, and the source archive on each
  release's page, https://github.com/oblakhh/W98SB/releases.
- `W98SB.VXD`, `W98SBUI.DLL` and the DOS test programs contain parts of
  the **Open Watcom** C run-time library, covered by the Sybase Open
  Watcom Public License 1.0. Its source is available under that
  license from https://github.com/open-watcom/open-watcom-v2. Each of
  these files carries the same notice in the file itself.
- `TEST\DOS4GW.EXE` is the **DOS/4GW** 1.97 extender as distributed
  with Open Watcom, for the test program `SBTEST32.EXE`
  (`TEST\DOS4GW.TXT`).

<!-- kit-end: install/kit.sh leaves this line and everything below out of README.TXT -->

## For developers

### Building

You build on Linux with GNU make, gcc, python3, Open Watcom V2 (in
`/opt/watcom`, or `WATCOM=`) and MinGW-w64 (`i686-w64-mingw32-gcc`):

    make            # W98SB.VXD, W98SBH.EXE, W98SBUI.DLL, the VM runner, the DOS test programs
    make test       # the SB core's host tests and the version check
    make kit        # the kit: build/kit/W98SBKIT/ and build/w98sb-0.9.0.zip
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
| [docs/compat.md](docs/compat.md) | the games we tried, what each needed, and the hard cases |
| [docs/settings.md](docs/settings.md) | the helper's options, the driver's diagnostic keys, the two ways the sound can take, the log |
| [CONTRIBUTING.md](CONTRIBUTING.md) | how to work on the code, the tests, the documents and the commits |

Every code folder has a `README.md` with its files and how to build,
use and test them.

### Repository layout

| Path | What |
| --- | --- |
| `win98/vxd/`, `win98/core/` | `W98SB.VXD`: the VMM, VPICD, VDMAD and VTD glue, and the portable SB16 core, with SoX's ADPCM decoder in `core/sox/` |
| `win98/helper/` | `W98SBH.EXE`, with Nuked OPL3 in `nuked/` |
| `win98/devmgr/` | `W98SBUI.DLL`: the Settings page in Device Manager, a 16-bit DLL |
| `win98/include/` | `w98sb.h` (what the VxD and the helper share), `w98sbcfg.h` (what the helper and the page share), `version.h` (the version) |
| `win98/w98run/`, `win98/tests/` | the test VM's runner, the core's host test, `IRQHOG.VXD` and `WINFM.EXE` |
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
- **SoX**, Sound eXchange, whose codec for Creative's ADPCM decodes
  the compressed effects in the driver
  ([sox.sourceforge.net](https://sox.sourceforge.net/)).
- **Open Watcom V2**, which builds the VxD, the Settings page and the
  DOS programs and ships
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
