# W98SB 0.5.0 installation guide

How to install, check, update and remove W98SB, the Sound Blaster 16 for
DOS games in Windows 98 DOS boxes, step by step. It is for the person
installing it on a Windows 98 PC. In the kit this file is `GUIDE.TXT`.
What W98SB does, its settings and what to do when a game stays silent are
in `README.TXT` (the project's `README.md`). What changed in this version
is in `RELNOTES.TXT`.

Contents: 1 Before you start, 2 Installing, 3 Choosing the IRQ,
4 Checking, 5 Setting up games, 6 Installing by hand, 7 Updating,
8 Removing, 9 The files of the kit.

## 1. Before you start

- Windows 98 SE with a sound card that plays sound in Windows (a test:
  Control Panel > Sounds plays a sound). W98SB sends its sound to the
  card through Windows' driver.
- Note the IRQ your sound card uses: Control Panel > System > Device
  Manager > Sound, video and game controllers > the card > Properties >
  Resources > "Interrupt Request". W98SB's IRQ (default 5) must be a
  different one.
- If a DOS-side Sound Blaster emulation from the card's maker is
  installed (Creative's "SB16 Emulation" device, `SBEINIT` lines in
  `AUTOEXEC.BAT`), remove it first: it would claim the same ports.

## 2. Installing

1. Unzip `w98sb-0.5.0.zip`, for example to `C:\`: it holds one folder,
   `W98SBKIT` (not `C:\W98SB`, where the installer puts the driver).
   Keep it: `TEST\` is the check of section 4.
2. Right-click `W98SB.INF` > **Install**. There is no dialog, and the
   installer is done within a second. It
   - copies `W98SB.VXD` and `W98SBH.EXE` to `C:\W98SB`, and `W98SB.INF`
     to `C:\WINDOWS\INF` (for the removal),
   - adds `device=C:\W98SB\W98SB.VXD` to `[386Enh]` in
     `C:\WINDOWS\SYSTEM.INI`, and a `[W98SB]` section with the defaults
     `Port=220`, `Irq=5`, `Dma=1`, `HDma=5`, `Mpu=330`, `IrqMode=0`,
   - starts the helper with Windows: the value `W98SBH` in
     `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`,
     `C:\W98SB\W98SBH.EXE /Q 60 /LOG C:\W98SB\W98SBH.LOG`,
   - adds "W98SB 0.5.0" to Add/Remove Programs,
   - appends `SET BLASTER=A220 I5 D1 H5 P330 T6` to `C:\AUTOEXEC.BAT`.
3. If your sound card is on IRQ 5, change W98SB's IRQ now (section 3).
4. Restart Windows (Start > Shut Down > Restart). The installer does not
   ask for it, but the driver loads only at Windows' start.

## 3. Choosing the IRQ

The emulated card's IRQ must be one your real sound card does not use. 5
and 7 are tested, and 2 and 10 also work. To use IRQ 7:

1. Open `C:\WINDOWS\SYSTEM.INI` in Notepad. In `[W98SB]` change `Irq=5`
   to `Irq=7`.
2. Open `C:\AUTOEXEC.BAT`. In the last `SET BLASTER` line change `I5` to
   `I7`.
3. Restart Windows, and use IRQ 7 in every game's sound setup.

The other settings (port, DMA channels, the helper's options) are
described in `README.TXT` "Configuration".

## 4. Checking

Turn the volume down first. Prefer speakers or an amplifier you can turn
down at once, and put headphones on only after you have heard the beeps
play at a sane level: W98SB plays whatever a DOS program sends, raised by
12 dB, and a fault can be loud (README.TXT "Installing", "Mind your
ears").

1. Double-click `TEST\SBHTEST.BAT` in the kit's folder
   (`C:\W98SBKIT\TEST`). A DOS box opens and plays a quiet beep six
   times: three tests in real mode (`SBTEST`), three under DOS/4GW
   (`SBTEST32`).
2. It ends with six result lines. Each says PASS. The details are in
   `TEST\SBHTEST.TXT`.
3. The first line says where `BLASTER` came from. "BLASTER is not set"
   means `C:\AUTOEXEC.BAT` has no `SET BLASTER` line: add the line of
   section 2 and restart.

If the DOS/4GW tests stop with "DOS/16M error: [6] not enough memory to
load program": right-click `SBHTEST.BAT` > Properties > Memory >
MS-DOS protected-mode (DPMI) memory: 65535, OK, and run it again. Games
that use DOS/4GW need the same setting on PCs with a lot of RAM.

The test passes without the helper too, but then it is silent: if the
lines say PASS and nothing was heard, the helper is not running
(`README.TXT` "Troubleshooting"). `TEST\FMTEST.EXE` checks the FM chip
and the MPU-401: run it in a DOS box. It plays one FM note on each
register set and one MIDI note.

## 5. Setting up games

In the game's setup program (`SETUP.EXE`, `SETSOUND.EXE`, ...):

- digital sound / effects: **Sound Blaster 16** (or Sound Blaster Pro,
  or Sound Blaster), port 220, IRQ 5, DMA 1, 16-bit DMA 5,
- music: **Sound Blaster** or AdLib (FM), or **General MIDI** at port
  330.

Start games from a DOS box or their shortcut as usual. The settings that
mattered for the games already tried are in the project's
`docs/compat.md`.

## 6. Installing by hand

Without the INF, the same in five steps:

1. Copy `W98SB.VXD` and `W98SBH.EXE` to `C:\W98SB`.
2. In `C:\WINDOWS\SYSTEM.INI` add `device=C:\W98SB\W98SB.VXD` to the
   `[386Enh]` section, and at the end:

       [W98SB]
       Port=220
       Irq=5
       Dma=1
       HDma=5
       Mpu=330
       IrqMode=0

3. Make the helper start with Windows: either a shortcut in Start Menu >
   Programs > StartUp with the command line `C:\W98SB\W98SBH.EXE /Q 60
   /LOG C:\W98SB\W98SBH.LOG`, or that command line as the string value
   `W98SBH` in
   `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`
   (regedit).
4. Add `SET BLASTER=A220 I5 D1 H5 P330 T6` to `C:\AUTOEXEC.BAT`.
5. Restart Windows.

## 7. Updating

To a newer version with the same settings: stop the helper
(`C:\W98SB\W98SBH.EXE /STOP`), copy the new `W98SB.VXD` and `W98SBH.EXE`
over the ones in `C:\W98SB`, restart Windows.

Installing the new kit's `W98SB.INF` also works, but sets the `[W98SB]`
keys back to their defaults and adds one more `SET BLASTER` line to
`C:\AUTOEXEC.BAT` (the last one counts): check both afterwards.

## 8. Removing

1. Control Panel > Add/Remove Programs > **W98SB** > Add/Remove. It
   removes the `device=` line and the `[W98SB]` keys from `SYSTEM.INI`,
   the helper's registry value and the Add/Remove Programs entry, turns
   the `SET BLASTER` lines of `C:\AUTOEXEC.BAT` into `REM` lines, and
   deletes `W98SB.VXD`, `W98SBH.LOG` and the INF. The running helper's
   `W98SBH.EXE` is deleted at the next start.
2. Restart Windows. The empty `[W98SB]` line in `SYSTEM.INI`, the `REM`
   lines in `C:\AUTOEXEC.BAT` and the folder `C:\W98SB` (once empty) may
   be deleted by hand.

## 9. The files of the kit

| File | What |
| --- | --- |
| `W98SB.INF` | the installer (right-click > Install) |
| `W98SB.VXD` | the driver |
| `W98SBH.EXE` | the helper |
| `README.TXT` | what W98SB is, the settings, troubleshooting, known limits |
| `GUIDE.TXT` | this guide |
| `RELNOTES.TXT` | the release notes |
| `VERSION.TXT` | which build this is (version, commit, the binaries' sha256) |
| `LICENSE.TXT` | the MIT license of W98SB |
| `NUKEDOPL.TXT` | Nuked OPL3's license (LGPL 2.1) and where its source is |
| `TEST\SBHTEST.BAT` | the check of section 4 |
| `TEST\SBTEST.EXE`, `TEST\SBTEST32.EXE` | the Sound Blaster test in real mode and under DOS/4GW |
| `TEST\DOS4GW.EXE`, `TEST\DOS4GW.TXT` | the DOS/4GW extender `SBTEST32.EXE` needs, and its notice |
| `TEST\FMTEST.EXE` | the FM (OPL) and MPU-401 test |
