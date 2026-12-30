# Installing W98SB 0.8.1

Here is how to get W98SB onto your Windows 98 PC, check that it plays,
set up your games, and later update or remove it. The short version is
the quick start in `README.TXT`. This file takes each step slowly and
tells you what the installer changes. In the kit it is `INSTALL.TXT`.

The settings and what to do when a game stays silent are in `README.TXT`
(the project's `README.md`). What changed in this version is in
`RELNOTES.TXT`.

## Before you start

- You need Windows 98 SE with a sound card that plays sound in Windows.
  A quick test: Control Panel > Sounds plays a sound. W98SB sends its
  sound to the card through Windows' driver.
- You need an unzip program: Windows 98 can't open zip files by itself.
- If a DOS-side Sound Blaster emulation from the card's maker is
  installed (Creative's "SB16 Emulation" device, `SBEINIT` lines in
  `AUTOEXEC.BAT`), remove it first. It would claim the same ports.

## Installing

1. Unzip `w98sb-0.8.1.zip` with your unzip program, for example to
   `C:\`. It holds one folder, `W98SBKIT`. (The folder is not called
   `W98SB` because `C:\W98SB` is where the installer puts the driver.)
   Keep the folder: its `TEST\` is the check described under "Checking".
2. Right-click `W98SB.INF` > **Install**. There is no dialog, and the
   installer is done within a second. It
   - copies `W98SB.VXD`, `W98SBH.EXE` and `W98SBUI.DLL`
     to `C:\W98SB`, and `W98SB.INF` to `C:\WINDOWS\INF` (for the
     removal),
   - makes Windows load the driver at every start, through an entry in
     the registry (it removes the `device=` line that W98SB 0.5.0 wrote
     into `SYSTEM.INI`),
   - adds a `[W98SB]` section to `C:\WINDOWS\SYSTEM.INI` with the
     defaults `Port=220`, `Irq=5`, `Dma=1`, `HDma=5`, `Mpu=330`. A key
     that is there already keeps its value. The helper writes the
     section, together with the `SET BLASTER` line below, and keeps the
     file as it was before as `C:\W98SB\SYSTEM.OLD`,
   - adds "Sound Blaster 16 Emulation (W98SB)" to Device Manager,
     where you can switch it off and where its Settings page shows the
     status and sets the delay (`README.TXT`, "Device Manager"),
   - sets the buffer size to Balanced, leaves DirectSound in use,
     switches the timer fix on and the volume boost off (the values
     `Preset`, `Compatible`, `TimerFix` and `VolumeBoost` in
     `HKEY_LOCAL_MACHINE\Software\W98SB`), unless you have chosen
     otherwise before,
   - starts the helper with Windows (`C:\W98SB\W98SBH.EXE /LOG
     C:\W98SB\W98SBH.LOG`, the value `W98SBH` in
     `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`),
   - adds "W98SB 0.8.1" to Add/Remove Programs,
   - puts the line `SET BLASTER=A220 I5 D1 H5 P330 T6` into
     `C:\AUTOEXEC.BAT`, for DOS programs (with your values, if
     `[W98SB]` has others). The helper writes it, right at the end of a
     first installation. In an update that can wait until Windows
     restarts. A line of an earlier installation is replaced, so there
     is only ever one. The file as it was before is kept as
     `C:\W98SB\AUTOEXEC.OLD`.
3. If you want another IRQ than 5, change it now (see "Choosing the
   IRQ").
4. **Restart Windows** (Start > Shut Down > Restart). The installer does
   not ask for it, but the driver loads only when Windows starts.

## Choosing the IRQ

5 and 7 are tested, and 2 and 10 also work. The IRQ may be the one your
sound card uses, if the card's driver lets others share it: W98SB then
shares it, and your card keeps working. Drivers of PCI cards usually
share. If yours doesn't, games find no working Sound Blaster, and the
helper's log says that the IRQ is taken (`README.TXT`,
"Troubleshooting"). Then choose one that no device uses. To see which
IRQ your card uses: Control Panel > System > Device Manager > Sound,
video and game controllers > the card > Properties > Resources >
"Interrupt Request". For all IRQs in use, double-click "Computer" at the
top of Device Manager's list.

To use IRQ 7:

1. Open `C:\WINDOWS\SYSTEM.INI` in Notepad. In `[W98SB]` change `Irq=5`
   to `Irq=7`.
2. Open `C:\AUTOEXEC.BAT` in Notepad. In the line `SET BLASTER=A220 I5
   D1 H5 P330 T6` change `I5` to `I7`. (Or click Start > Run and enter
   `C:\W98SB\W98SBH.EXE /BLASTER`, which does the same.)
3. Restart Windows, and use IRQ 7 in every game's sound setup.

If you skip step 2, W98SB does it for you when Windows starts, but DOS
programs get the new `BLASTER` only after one more restart. Until then
the Settings page in Device Manager says "Running, but BLASTER is not
A220 I7 D1 H5 P330: restart Windows" (`README.TXT`, "BLASTER").

The other settings (port, DMA channels) are described in `README.TXT`
under "Settings", and the helper's options in `SETTINGS.TXT`.

## Checking

**Turn the volume down first.** W98SB plays whatever a DOS program
sends, and a fault can be loud. Prefer speakers or an
amplifier you can turn down at once, and put headphones on only after
you have heard the beeps play at a sane level (`README.TXT`, "Mind your
ears").

1. Double-click `TEST\SBHTEST.BAT` in the kit's folder
   (`C:\W98SBKIT\TEST`). A DOS box opens and plays a quiet beep six
   times: three tests in real mode (`SBTEST`), three under DOS/4GW
   (`SBTEST32`).
2. It ends with six result lines. Each says PASS. The details are in
   `TEST\SBHTEST.TXT`.
3. The first line says where `BLASTER` came from. "BLASTER is not set"
   means `C:\AUTOEXEC.BAT` has no `SET BLASTER` line, or Windows has
   not been restarted since the installation. Restart, or add the line
   shown under "Installing" and restart.

If a line says `FAIL, 0 IRQ(s)`, the IRQ is most likely taken by a
driver that does not share it. `README.TXT` tells you how to make sure
("Troubleshooting"), and "Choosing the IRQ" above how to change it.

If the DOS/4GW tests stop with "DOS/16M error: [6] not enough memory to
load program", right-click `SBHTEST.BAT` > Properties > Memory, set
MS-DOS protected-mode (DPMI) memory to 65535, click OK and run it again.
Games that use DOS/4GW need the same setting on PCs with a lot of RAM.

The test passes without the helper too, but then it is silent. So if
the lines say PASS and you heard nothing, the helper is not running
(`README.TXT`, "Troubleshooting").

`TEST\FMTEST.EXE` checks the FM chip and the MPU-401. Run it in a DOS
box. It plays one FM note on each register set and one MIDI note.

## Setting up games

In the game's setup program (`SETUP.EXE`, `SETSOUND.EXE`, ...) choose:

- for digital sound and effects, **Sound Blaster 16** (or Sound Blaster
  Pro, or Sound Blaster) at port 220, IRQ 5, DMA 1, 16-bit DMA 5,
- for music, **Sound Blaster** or AdLib (FM), or **General MIDI** at
  port 330.

Start games from a DOS box or their shortcut as usual. `README.TXT` has
tips for games under "Game tips", and the settings that mattered for the
games we tried are in the project's `docs/compat.md`.

## Installing by hand

If you prefer not to use the INF, these five steps get W98SB running
too. You then have no entry in Device Manager (and so no Settings page:
the helper plays with the buffer size Balanced, its options `/Q`, `/P`,
`/DL` and `/FL` change that, and the timer fix is on) and none in
Add/Remove Programs, so to remove W98SB you undo the steps by hand.

1. Copy `W98SB.VXD` and `W98SBH.EXE` to `C:\W98SB`.
2. In `C:\WINDOWS\SYSTEM.INI` add `device=C:\W98SB\W98SB.VXD` to the
   `[386Enh]` section, so that Windows loads the driver, and at the end:

       [W98SB]
       Port=220
       Irq=5
       Dma=1
       HDma=5
       Mpu=330

3. Make the helper start with Windows. Either put a shortcut into Start
   Menu > Programs > StartUp with the command line `C:\W98SB\W98SBH.EXE
   /LOG C:\W98SB\W98SBH.LOG`, or enter that command line with
   regedit as the string value `W98SBH` in
   `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`.
4. Add `SET BLASTER=A220 I5 D1 H5 P330 T6` to `C:\AUTOEXEC.BAT`. (The
   helper adds the line itself when it first starts, but then DOS
   programs see it only after one more restart. It keeps a copy of
   the file as `C:\W98SB\AUTOEXEC.OLD` then.)
5. Restart Windows.

## Updating

Unzip the new kit, right-click its `W98SB.INF` > **Install**, and
restart Windows. The card's settings in `[W98SB]` and what you chose on
the Settings page stay. The helper's Run value goes back to the
installer's, so add your options again if you had any. If you had
installed W98SB by hand with a `device=` line, that's fine too: W98SB
still loads only once.

Without the INF: stop the helper (`C:\W98SB\W98SBH.EXE /STOP`), copy the
new `W98SB.VXD`, `W98SBH.EXE` and `W98SBUI.DLL` over the ones in
`C:\W98SB`, and restart Windows.

**After an update from 0.7.0 or earlier everything is quieter than
before.** Those versions always played with +12 dB. Now the volume
boost is a choice on the Settings page, and it starts as Off. Choose
+12 dB there to get the old loudness back (`README.TXT`, "Too quiet or
too loud").

Versions up to 0.7.0 also added a `SET BLASTER` line to
`C:\AUTOEXEC.BAT` at every installation. W98SB now turns those lines
into one that matches `[W98SB]`, so an `Irq=7` you had stays, and
`BLASTER` says `I7`. It counts every line of exactly the form `SET
BLASTER=A220 I5 D1 H5 P330 T6` as its own, with any values. A line that
looks different (a real sound card's installer writes for example `T4`,
or no `H`) is not touched, and W98SB's line goes after it, because DOS
keeps the last one. If you have both a real Sound Blaster's DOS driver
and W98SB, decide for one ("Before you start").

### If you had 0.8.0 or earlier

When `SYSTEM.INI` ended without a line break, the installers up to 0.8.0
put `[W98SB]` before the last line instead of after it. Usually that is a
line of Windows' font cache (such as `0 22=13 22`), and it makes no
difference. Only if it was a driver's `device=` line, Windows doesn't
load that driver.

Installing this version puts the line back, so there is nothing to do by
hand. If a driver was affected, it loads again after a second restart.

If you have removed W98SB already and want to check: look for a `[W98SB]`
section in `C:\WINDOWS\SYSTEM.INI`. If it has a line that is not
W98SB's, move that line to the end of the section above, and delete
`[W98SB]`. Or install this version, restart Windows, and remove it again.

W98SB moves only a single line back. Two or more lines that are not its
own come from somebody's editing, and it leaves them alone.

## Removing

1. Control Panel > Add/Remove Programs > **W98SB** > Add/Remove. It
   undoes everything the installer did: the registry entries (your
   choices on the Settings page too), the Device Manager entry, the
   `[W98SB]` keys in `SYSTEM.INI` (and a `device=C:\W98SB\W98SB.VXD`
   line, if you had one). It takes its `SET BLASTER` line out of
   `C:\AUTOEXEC.BAT` (another sound card's line stays) and deletes
   `W98SB.VXD`, `W98SBUI.DLL`, `AUTOEXEC.OLD`, `SYSTEM.OLD`,
   `W98SBH.LOG` and the
   INF. The helper's `W98SBH.EXE` is still running, so it is deleted at
   the next start.
2. Restart Windows. What is left you may delete by hand: the folder
   `C:\W98SB` (once it is empty).

## The files of the kit

| File | What |
| --- | --- |
| `W98SB.INF` | the installer (right-click > Install) |
| `W98SB.VXD` | the driver |
| `W98SBH.EXE` | the helper |
| `W98SBUI.DLL` | the Settings page in Device Manager |
| `README.TXT` | what W98SB is, the quick start, the settings, game tips, troubleshooting, known limits |
| `INSTALL.TXT` | this file |
| `RELNOTES.TXT` | the release notes |
| `SETTINGS.TXT` | the advanced settings: the helper's options, the driver's diagnostic keys, the log |
| `VERSION.TXT` | which build this is (version, commit, the binaries' sha256) |
| `LICENSE.TXT` | the MIT license of W98SB |
| `NUKEDOPL.TXT` | Nuked OPL3's license (LGPL 2.1) and where its source is |
| `SOXADPCM.TXT` | the license of SoX's ADPCM decoder in `W98SB.VXD` (LGPL 2.1) and where its source is |
| `TEST\SBHTEST.BAT` | the check described under "Checking" |
| `TEST\SBTEST.EXE`, `TEST\SBTEST32.EXE` | the Sound Blaster test in real mode and under DOS/4GW |
| `TEST\DOS4GW.EXE`, `TEST\DOS4GW.TXT` | the DOS/4GW extender `SBTEST32.EXE` needs, and its notice |
| `TEST\FMTEST.EXE` | the FM (OPL) and MPU-401 test |
