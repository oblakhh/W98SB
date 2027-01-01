# W98SB release notes

W98SB gives MS-DOS programs in Windows 98 DOS boxes a Sound Blaster 16.
It is a Windows driver (`W98SB.VXD`) and a small helper program
(`W98SBH.EXE`) that plays the sound through Windows' own sound output.
Below you find what each release brings, newest first. In the kit this
file is `RELNOTES.TXT`. To install, follow `INSTALL.TXT` (`INSTALL.md`).
The settings and troubleshooting are in `README.TXT` (`README.md`).

## W98SB 0.9.1 (2027-01-01)

A small release with three fixes: W98SB uses the sound card only when a
game plays, Windows' clock keeps the right time, and a rare crash is
gone.

### What's fixed

- **W98SB leaves the sound card alone until a game plays.** 0.9.0 took it
  for about 10 seconds whenever a DOS box opened, and Windows opens
  hidden ones for some small programs, too. If your sound card can play
  only one program at a time, other Windows programs could be silent for
  that long. Now this happens only while a DOS program plays sound, and
  for a few seconds after.
- **The clock in the taskbar stays right.** While you played Epic Pinball,
  Windows' clock fell behind, by about 5 seconds in an hour on our test
  PC. The cause was our own timer fix for DOS games, which is on after
  the installation. Other games that set the PC's timer many times a
  second could do the same.
- **A rare crash of W98SB's helper is fixed.** The helper is the small
  program that plays the sound. When a Windows game or another program
  that draws with DirectX is closed by force, for example with
  Ctrl+Alt+Del, it can leave something behind in DirectX. The next
  program that plays sound through DirectX may then crash or get no
  sound. On one of our PCs the helper was that next program. It now
  clears such a leftover away first.

### Good to know

- With some sound card drivers the very first sound of a game can be
  missing, for up to a second, because opening the card takes that long.
  It can happen again after a few seconds of silence in a game. Apart
  from that, games sound as they did in 0.9.0.
- During a game such as Epic Pinball, and after it, the clock can be up
  to a second off. W98SB sets it right once a whole second has come
  together.

### Updating

Install the new kit's `W98SB.INF` over the old installation and restart
Windows. Your settings stay. Have a look at the clock in the taskbar
after the restart, and set it once if it is off. W98SB doesn't make up
for what an earlier version lost.

### Tested on

- A real Windows 98 SE PC with a Creative Audigy 2 ZS: Epic Pinball and
  Duke Nukem 3D by ear, and the clock over half an hour of Epic Pinball's
  demo.
- A real Windows 98 SE PC with a Creative Audigy and its WDM driver: the
  clock over about ten minutes of the same demo. On both PCs it was right
  to a tenth of a second, apart from the last part of a second described
  above.
- A test VM (Windows 98 SE in QEMU): the test suite, the installer, and
  the crash, which we brought about on purpose. Its fix has been tried
  only there.

## W98SB 0.9.0 (2026-12-31)

Smoother sound with WDM sound card drivers, and a cleaner start when a
game begins to play.

### What's new

- **W98SB finds the buffer size your sound card's driver needs.** Some
  drivers need more sound waiting than others, and both WDM drivers we
  have tried do. W98SB now notices that and buffers more by itself. You
  may hear a few short gaps at the start of a game while it finds the
  right size.
- **Each game starts with the short delay again.** One game may need more
  than another. When you close a game's window, the buffer goes back to
  its short length.
- **Epic Pinball runs smoothly with WDM drivers, too.** With such a driver
  the game could stop for up to 55 ms, many times a minute. The cause was
  our own timer fix, which gave Windows' drivers a wrong time for a
  moment. That is fixed. It may also help other games that set the PC's
  timer the same way.
- **A game's first sounds come sooner.** Some drivers take up to a second
  until the first sound can play, and it then came late. W98SB now gets
  the sound device ready when the DOS box opens.
- **The log shows gaps** that earlier versions could not see. If you hear
  gaps, export the log on the Settings page and send it along.

### Good to know

- Where the driver offers no DirectSound hardware buffers, the sound comes
  a little later. On our test PC with onboard HD Audio, Doom has about
  0.12 seconds of digital sound waiting, and Duke Nukem 3D up to about
  0.2.
- Cards that play through DirectSound hardware buffers sound as before,
  and a game's first sounds come sooner there too. An Audigy has such
  buffers with Creative's WDM driver as well, and W98SB uses them.
- An Audigy or SB Live in a PC with more than 2 GB of memory may play
  noise. That is not W98SB's doing, and one line in `SYSTEM.INI` helps
  (`README.TXT`, "White noise on some sounds").
- W98SB holds the sound device for about 10 seconds after you open a DOS
  box, even without a game. If your sound card can play only one program
  at a time, other Windows programs may be silent for that long.
- If you set `/Q` yourself, the buffer keeps that size.

### Updating

Install the new kit's `W98SB.INF` over the old installation and restart
Windows. Your settings stay. If you still have 0.8.0 or earlier, this also
puts back a line of `SYSTEM.INI` that those installers may have moved
(`INSTALL.TXT`, "If you had 0.8.0 or earlier").

### Tested on

- A real Windows 98 SE PC with onboard Intel HD Audio and a WDM driver:
  Epic Pinball, Duke Nukem 3D and Doom, by ear and with the log.
- The same PC with a Creative Audigy (SB0090) and Creative's WDM driver:
  short rounds of Epic Pinball and Duke Nukem 3D, through DirectSound
  hardware buffers and on the compatible path.
- A real Windows 98 SE PC with a Creative Audigy 2 ZS: Epic Pinball, Duke
  Nukem 3D and Doom. In a blind test with Epic Pinball, one round each,
  against a build from shortly before 0.8.0, 0.9.0 was the smoother one.
- A test VM (Windows 98 SE in QEMU): the test suite, the installer, and
  Duke Nukem 3D with a WDM driver.

## W98SB 0.8.1 (2026-12-30)

A small release that fixes the installer. The sound is the same as in
0.8.0.

### What's fixed

- **The last line of `SYSTEM.INI` stays in its section.** When this file
  ended without a line break, earlier installers put W98SB's section
  before the last line instead of after it. Usually that is a line of
  Windows' font cache, and you won't notice anything. Only if it was a
  driver's `device=` line, Windows doesn't load that driver.
- **Installing 0.8.1 puts such a line back.** There is nothing to do by
  hand. If you have removed W98SB already, see `INSTALL.TXT`, "If you had
  0.8.0 or earlier".
- W98SB keeps a copy of your `SYSTEM.INI` as `C:\W98SB\SYSTEM.OLD`
  before it changes the file, and removing W98SB takes its whole section
  out.

### Updating

Install the new kit's `W98SB.INF` over the old installation and restart
Windows. Your settings stay. If a driver was affected, it loads again
after a second restart.

## W98SB 0.8.0 (2026-12-29)

**After the update everything is quieter than before: the volume boost
is now a choice, and it starts as Off.** Choose +12 dB on the Settings
page to get the loudness of 0.7.0 back.

### What's new

- **FM sound for Windows games.** A few 16-bit Windows games, Warpath
  for one, write to a sound card's FM chip themselves instead of
  playing MIDI. On a PC without such a chip they were silent. Tick
  "Emulate OPL3 chip for Windows games" on the Settings page in Device
  Manager, and W98SB plays their FM sound. It is off after the
  installation, because it would take the sound away from a real FM
  chip.
- **A volume boost you can choose.** Earlier versions made digital sound
  and FM music 12 dB louder in every game, and games with loud FM music
  sounded overdriven. Now every game plays as clean as it sends its
  sound. If one stays too quiet, choose +6 dB or +12 dB at "Volume
  boost" on the Settings page.
- **Compressed sound effects (ADPCM) play.** Some early Sound Blaster
  games, Duke Nukem II for one, keep their effects in the card's own
  compressed format. Those effects were silent until now.
- **FM music survives a change on the Settings page.** After OK a
  running game's music goes on with the right instruments. Before, they
  were wrong until the next tune.
- **Installing again keeps your card settings.** An `Irq=7` you chose in
  `[W98SB]` stays, and `C:\AUTOEXEC.BAT` has one `SET BLASTER` line that
  follows those settings by itself, in place of the lines earlier
  versions piled up. A real sound card's own line is not touched. If
  `BLASTER` does not match the card, the Settings page says so.

### Updating

Install the new kit's `W98SB.INF` over the old installation and restart
Windows. Your settings stay. Only options you added to the helper's
start entry yourself are gone and want adding again.

### Tested on

- A real Windows 98 SE PC with a Sound Blaster Audigy 2 ZS and
  Creative's driver: Duke Nukem 3D, Blood, Comanche 3, Epic Pinball,
  Jazz Jackrabbit, Sam & Max, Duke Nukem II and Warpath, by ear.
- A test VM (Windows 98 SE in QEMU): the test suite, the installer over
  0.5.0 and 0.6.0, and the Settings page.

The ADPCM decoder comes from SoX and is under the GNU LGPL
(`SOXADPCM.TXT` in the kit).

## W98SB 0.7.0 (2026-12-26)

### What's new

- **Sound in step with the picture.** Until now every sound came about
  a tenth of a second after the picture. On sound cards whose driver
  has DirectSound hardware buffers (the SB Live and Audigy with
  Creative's drivers do), effects and FM music now play without a
  delay you would notice. You hear it most when you play notes by hand:
  Adlib Tracker II feels like a real card. It happens by itself. On
  every other sound card the sound plays as before.
- **A Settings page in Device Manager.** Open the properties of "Sound
  Blaster 16 Emulation (W98SB)" under "Sound, video and game
  controllers". The page shows whether everything runs and which way
  the sound goes. Three choices (Aggressive, Balanced, Relaxed) trade a
  shorter delay against more safety from gaps, and "Export log" puts a
  report file on your desktop. A change works at once, without a
  restart of Windows.
- **Smoother games and steadier sound.** Some games reset the PC's
  timer many times a second, and Windows 98 makes them wait each time.
  In any Windows 98 DOS box such a game stutters and its sound breaks
  up. Epic Pinball is one. W98SB's new timer fix lets them play
  smoothly. It is on after the installation, and "Fix the timer for
  DOS games" on the Settings page switches it.
- **More games find the card.** Some Sierra and LucasArts games test
  the card with a very short sound and said that there was no sound
  hardware. The demos of King's Quest VI and Day of the Tentacle play
  now.

### Updating from 0.6.0

Unzip the new kit and install its `W98SB.INF` over the old installation,
then restart Windows. The kit now has three files beside the INF, and
all three have to be of this version. The installer sets the `[W98SB]`
settings back to their defaults and adds a new `SET BLASTER` line with
IRQ 5 to `C:\AUTOEXEC.BAT`. So if you had chosen another IRQ, port or
DMA channel, set it again in both places before you restart
(`INSTALL.TXT`, "Choosing the IRQ" and "Updating"). The helper's start
entry no longer carries `/Q 60`: the delay is the Settings page's
choice now, Balanced after the installation, which is what you had.
Options you had added there yourself are gone and want adding again.

### Tested on

- A real Windows 98 SE PC with a Sound Blaster Audigy 2 ZS and
  Creative's driver: Duke Nukem 3D, Doom, FastDoom, Comanche 3, Hexen,
  F-22 Lightning II, Wolfenstein 3D, Terminal Velocity, Commander Keen
  4, Warcraft II's demo, Epic Pinball, One Must Fall 2097, Jazz
  Jackrabbit, Tyrian, Adlib Tracker II and the demos of Sam & Max,
  King's Quest VI and Day of the Tentacle, with digital sound, FM and
  General MIDI. Other sound cards are not tested with DirectSound.
- A test VM (Windows 98 SE in QEMU): the test suite, the installer over
  0.5.0 and 0.6.0, and the Settings page.

What each game needed is in the project's `docs/compat.md`.

### Known limits

- A sound card without DirectSound hardware buffers plays with about
  0.1 s of delay as before.
- The timer fix works on Windows 98 SE only. On another Windows it
  stays off, and the Settings page says so.
- Loud FM music can sound overdriven (Sam & Max). A lower volume cures
  it (README, "Too quiet or too loud").
- Some old games run too fast on a fast PC or stop with "Runtime error
  200" (Jazz Jackrabbit, Tyrian). That happens on any fast PC, in plain
  DOS too. Once such a game is patched against the error, its sound
  works.
- Use FastDoom 1.3.0. FastDoom 0.8 can crash (README, "Game tips").
- Installing over an earlier installation still sets `[W98SB]` back to
  the defaults and adds another `SET BLASTER` line, and the installer
  still does not ask for the restart it needs.
- The full list is in the README under "Known limits".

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
