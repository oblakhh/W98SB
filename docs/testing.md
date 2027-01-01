# Testing

Here is how W98SB is tested, from a quick check on your Linux machine up
to games on a real PC: the host tests, the Windows 98 test VM and what
it needs, the SBTEST suite, the installer test and the DOS test machine.
For each run you also find what it shows when all is well. The scripts
and their call lines are in [tools/qemu/README.md](../tools/qemu/README.md).

## Levels

| Level | Command | Needs |
| --- | --- | --- |
| the SB core on the host | `make test` | gcc, python3 |
| the SBTEST suite in a Windows 98 DOS box | `tools/qemu/vmtest.sh sbtest` | the test VM |
| the installer: install, use, remove | `tools/qemu/insttest.sh` | the test VM, `make kit` |
| the Settings page in Device Manager | by hand with `w98vm.py start`, `key`, `shot` | the test VM, `make kit` |
| what Windows plays | `vmtest.sh` with `HELPER=` or `--golden golden-snd.img`, `wavtone.py` | the test VM |
| SBTEST under FreeDOS | `tools/dos/sbtest/selftest.sh` | QEMU, GRUB, mtools |
| games by ear | the kit's `TEST\SBHTEST.BAT`, then games | a real Windows 98 PC |

Before a release we run `make test`, the SBTEST suite, the installer
test, and on a real PC `SBHTEST.BAT` and a game.

## `make test`

`make test` builds ten host tests with gcc, runs them and then runs
`tools/check_version.py` ([build.md](build.md) "The version"). They
need no Windows and no VM: the SB core with a fake clock and a fake DMA
channel (`test_sbcore`), the ADPCM decoder the build links
(`test_adpcm`), the helper's delay control (`test_latency`) and growing queue
(`test_waveq`), the direct path's writer and its automatic lead against a model of a
sound card (`test_direct`), the helper's mix in a DirectSound buffer
(`test_dsmix`), the timer fix's decoding and sums (`test_timerfix`),
the FM registers a starting helper loads, with Nuked OPL3
(`test_oplload`) and the helper's edit of `AUTOEXEC.BAT`
(`test_blaster`), and of `SYSTEM.INI` (`test_sysini`).
Each prints its name and `all checks pass`. What each one covers is in
[win98/tests/README.md](../win98/tests/README.md).

## The test bed

The Windows 98 tests run in QEMU with KVM. You need:

- `qemu-system-x86_64` with KVM access (`/dev/kvm`), `qemu-img`, mtools,
  `setsid`, python3 with Pillow (screenshots).
- **A Windows 98 SE disk image of your own.** We cannot provide one, and
  the scripts download none. It can be in any format `qemu-img` reads.
  It needs `C:` as one FAT32 partition starting at 1 MiB, a display
  driver that runs on QEMU's standard VGA and installs without prompts,
  and no sound driver.
- For the tests of what Windows really plays, optionally a second image
  with Windows' own SB16 driver ("Two images" below).

Images live in `$SBVM_DIR` (default `build/vm`). The base image is
`$SBVM_BASE` (default `$SBVM_DIR/win98-sb-base.qcow2`).
`tools/qemu/w98vm.py golden` makes the raw `golden.img` from it once.
The base image is only read:

    make
    SBVM_BASE=/path/to/win98se.qcow2 tools/qemu/w98vm.py golden   # once: $SBVM_DIR/golden.img

`golden.img` is a raw copy of the base with `MSDOS.SYS` set to boot
without menu, logo and disk scan and `WIN.INI`'s `run=C:\SB\W98RUN.EXE`.
Each test run copies it (640 MB in use, sparse).

The machine `w98vm.py` gives the guest: i440FX, KVM, one vCPU
(`pentium3,+sse2`), 256 MB, standard VGA, no network, QEMU at nice 19.
The results in these documents are from Windows 98 SE 4.10.2222 on it.

**Two images.** `golden.img` has no sound driver. W98SB runs at its
defaults there (220h, IRQ 5, DMA 1 and 5), the helper finds no device,
and its `/WAV` recording is the evidence. `golden-snd.img` has Windows'
own "Sound Blaster 16 or AWE-32 or compatible" driver for QEMU's sb16 at
220h, IRQ 5, DMA 1 and 5. To make it:

1. `w98vm.py start OUT --golden golden.img`.
2. Install that driver with the Add New Hardware wizard (not in the
   list, select from a list, Sound, video and game controllers,
   Creative, factory defaults, from the Windows 98 setup files).
3. Let it shut down, then `w98vm.py stop OUT --commit golden-snd.img`.

W98SB then runs at 240h, IRQ 7, DMA 3 and 7 (`tests/vm/sbtest240.bat`,
`duke240.bat`) and still gets all 22 ports.

## Runs in the test VM

A run (`w98vm.py run OUT ...`) does this:

1. It copies `golden.img` to `OUT/c.img` and puts the staged files into
   `C:\SB` with mtools (`--stage DIR`).
2. It adds `device=C:\SB\<name>` lines (`--vxd`) and `SYSTEM.INI` entries
   (`--ini SEC:KEY=VALUE`) and ends `SYSTEM.INI` with a line end.
   `--ini-tail TEXT` then adds text without one.
3. It boots and waits. In the guest, `W98RUN.EXE` executes
   `C:\SB\RUN.TXT` line by line and shuts Windows down
   ([win98/w98run/README.md](../win98/w98run/README.md)).
4. QEMU exits. `C:\SB\RES` is copied to `OUT/res`. The VxD's log (QEMU's
   debug console, port E9h) is `OUT/debugcon.log`, Windows' sound (with
   `--sound sb16`) `OUT/out.wav`, screenshots `OUT/shotNNN.png`.

One run takes about 25 s. `--keep` reuses `OUT/c.img`, `--keep-disk`
leaves it (several boots of one disk).

For interactive use there is `w98vm.py start OUT`, then `key`, `type`,
`shot`, `hmp`, and `stop OUT [--commit NAME]` (saves the disk as a new
image in `$SBVM_DIR`).

## The SBTEST suite and its variants

    tools/qemu/vmtest.sh sbtest                                  # -> tmp/vm/sbtest/

This stages the built VxD, the helper, `SBTEST.EXE`, `SBTEST32.EXE` and
`DOS4GW.EXE`, runs `tests/vm/sbtest.bat` (real mode and DOS/4GW, `/S8`,
`/A8`, `/A16`) in a DOS box and exits 0 when every result says PASS. The
expected interrupt counts: 1 for `/S8`, 12 for `/A8` (10 expected, at
least half pass), 43-45 for `/A16`. Variables: `BAT` (another batch
file from `tests/vm/`), `TMO` (its time-out), `HELPER` (start the helper
with these options), `EXTRA` (more files for `C:\SB`), `VMTEST_OUT`
(default `tmp/vm`).

| Variant | Command | Shows |
| --- | --- | --- |
| loaded twice | `REG=tests/vm/twice.reg vmtest.sh twice --keep-disk`, then `vmtest.sh twice --keep --keep-disk` | the second boot has the registry's `StaticVxD` and the `device=` line: one copy logs `another W98SB.VXD is loaded already ... this copy unloads`, the other passes SBTEST |
| the IRQ owned exclusively | `EXTRA=build/win98/IRQHOG.VXD vmtest.sh hog0 --vxd IRQHOG.VXD` | W98SB leaves the IRQ alone: `IRQHOG: IRQ 05 (exclusive)`, then `irq: IRQ 5 is taken by a driver that does not share it`. SBTEST fails with 0 interrupts and does not hang, so `vmtest` reports rc=1 here |
| the IRQ owned, shared | the same with `--ini IRQHOG:Share=1` | the shared virtual IRQ beside another owner |
| a sound driver on the SB's IRQ | `w98vm.py run` with `--golden golden-snd.img --sound sb16 --ini W98SB:Port=240 --ini W98SB:Dma=3 --ini W98SB:HDma=7`, `BLASTER A240 I5 D3 H7`, the helper running | Windows' SB16 driver keeps IRQ 5 and plays (the helper's waveOut opens), W98SB logs that IRQ 5 is taken |
| FM and MPU-401 | `BAT=tests/vm/fmtest.bat EXTRA=build/dos/fmtest/FMTEST.EXE vmtest.sh fm` | OPL3 found at 388h, 220h, 228h, and the MPU answers `FEh` |
| FM through a new helper | `BAT=tests/vm/fmkeep.bat EXTRA=build/dos/fmtest/FMTEST.EXE HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' vmtest.sh fmkeep`, then `wavtone.py` on `res/MIX.WAV` and `res/MIX2.WAV` | FMTEST plays its two notes, a second helper is started with `/RESTART` and records `MIX2.WAV`, and `FMTEST /K` strikes the two keys without writing the instruments. Both recordings have two stretches of about 1 s at about 440 and 660 Hz (wavtone's estimate), and `res/H2.LOG` says `FM registers taken over from the driver at the start: 18 set`. `FMTEST /K` alone, on an empty chip, records silence |
| Adlib Tracker II's detection | `BAT=tests/vm/at2.bat EXTRA=build/dos/fmtest/FMTEST.EXE vmtest.sh at2 --retrace precise` (or `dumb`, QEMU's default) | `FMTEST /R` finds the OPL3 at 388h and 220h and prints how many reads of 3DAh the retrace waits took |
| a Windows program at the FM chip | `BAT=tests/vm/winfm.bat EXTRA=build/win98/WINFM.EXE vmtest.sh winfm --ini W98SB:WinFM=1` | `winfm: status 00 then c0 then 00: PASS`: the chip test passes from the System VM, and the VxD's log has the two `winfm:` lines. With `HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV'` the note is in the recording. Without `--ini W98SB:WinFM=1` the line says `ff then ff then ff: FAIL` in the VM, which has no FM chip, and `vmtest` reports rc=1 |
| ADPCM | `BAT=tests/vm/adpcm.bat HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' vmtest.sh adpcm` | `SBTEST /P4`, `/P26` and `/P2` pass with 2 interrupts each, the first after about 500 ms. The VxD's log has `dsp: ADPCM, 2 samples a byte, reference byte` and the like for each block. `wavtone.py` lists the tones in the recording, 1 s for each run, some as two stretches with a short gap between the two blocks. Its estimate for a triangle is rough, 400 to 441 Hz. The period in the recording is 99.2 samples at 44100 Hz in all three kinds, 444 Hz, which is the triangle's 25 samples at the 11111 Hz the DSP's time constant gives |
| the DMA registers | `BAT=tests/vm/dma.bat vmtest.sh dma` | address and count move and wrap |
| the DSP alone | `BAT=tests/vm/dsp.bat vmtest.sh dsp` | reset, version 4.05 |

## Sound in the test VM

    HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' tools/qemu/vmtest.sh helper
    tools/qemu/wavtone.py tmp/vm/helper/res/MIX.WAV

The helper's recording of the suite holds six stretches of SBTEST's
square wave at 450 to 500 Hz (wavtone's estimate), 1 to 2.5 s each.
`/NODEV` plays the queue as a card would, so a pause of the helper
shortens a stretch. Recording slows the DOS box (the file writes), so
these runs are not timing evidence. On `golden-snd.img` with `--sound
sb16` QEMU records what Windows played (`OUT/out.wav`). Windows' SB16
driver there plays in bursts until the helper's queue has grown, so
start it with `/Q 200` when the first seconds matter. `wavstat.py` shows where a recording has sound.

## The direct path in the test VM

The VM's sound driver has no DirectSound hardware buffers, so the
direct path ([design.md](design.md) section 11) never starts there by
itself. That makes two kinds of runs:

- **The fallbacks.** Any run with the helper and its `/LOG`. On
  `golden.img` the log says `helper: digital sound goes through
  waveOut: DirectSoundCreate failed (88780078)` (no driver), on
  `golden-snd.img` `... the sound card's driver has no DirectSound
  hardware buffers`. SBTEST passes in both, and the sound is where it
  was.
- **The code of the direct path and of the mix in DirectSound**
  ([design.md](design.md) section 12), with the test option `/DSSW`,
  which takes software buffers and never opens waveOut:

      BAT=tests/vm/sbtest240.bat HELPER='/DSSW /DL 200 /FL 200 /LOG C:\SB\RES\H.LOG' \
          tools/qemu/vmtest.sh dssw --golden golden-snd.img --sound sb16 \
          --ini W98SB:Port=240 --ini W98SB:Irq=7 --ini W98SB:Dma=3 --ini W98SB:HDma=7

  SBTEST passes six times. The helper's log says `digital sound goes
  straight into a DirectSound software buffer`, the VxD's log has a
  `direct: buffer at ...` line for each new sample rate, and the
  `direct:` lines count the frames taken. With `/DL 200`
  SBTEST's tones are in `OUT/out.wav`. With the default lead you hear
  only clicks, because this driver's play cursor leaps
  ([design.md](design.md) section 8). So these runs show that the code
  runs and stays in its buffer, not how it sounds.

  For FM, run a game with FM music the same way, for example Duke
  Nukem 3D (below) with `TMO=180 BAT=tests/vm/duke240.bat`, its files
  in `EXTRA=` and its `DUKE3D.CFG` set to 240h, IRQ 7, DMA 3 and 7. The
  helper's log then says `FM and the helper's mix go through a
  DirectSound software buffer`, its next line counts the rounds and
  the gaps, and the music is in `OUT/out.wav`.

To see what happens when the helper dies while a game plays, give the
helper a time limit in `RUN.TXT` (`40 C:\SB\W98SBH.EXE /DSSW /DL 200`
after `& C:\COMMAND.COM /C C:\SB\T.BAT`): the runner ends it after
40 s the hard way. The VxD's log then has `direct: stopped (the
helper's handle was closed)`, and a helper started after it gets a new
buffer.

## Duke Nukem 3D in the test VM

`tests/vm/duke.bat` and `duke240.bat` start `DUKE3D.EXE` (1.3D) from the
staged game files. The game is not in the repository: bring your own
with `--stage DIR`, with `DUKE3D.CFG` set to Sound Blaster for effects
and music. What you should see: no "Error initializing sound", the title
and the demo loop with effects and FM music until the runner's time-out.
The VxD's statistics count blocks and OPL writes.

## Duke Nukem II in the test VM

Duke Nukem II keeps most of its digital effects as ADPCM
([design.md](design.md) section 17), and its intro plays some of them
without a key press. The shareware episode is not in the repository.
Bring its files (`NUKEM2.EXE`, `NUKEM2.CMP`, `NUKEM2.F1` to `.F5`) with
`EXTRA=` or `--stage`:

    BAT=tests/vm/dn2.bat TMO=200 HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' \
        EXTRA="DIR/NUKEM2.EXE DIR/NUKEM2.CMP DIR/NUKEM2.F1 ..." \
        tools/qemu/vmtest.sh dn2 --ini W98SB:Verbose=2

The game takes the card from `BLASTER`. About 100 s after the start of
the VM the intro's shooting range begins. `vmtest` reports rc=1, because
no SBTEST result is there. What to look at is the VxD's log: `dsp: play
7042 Hz flags 0 single block 3477 bytes` with `dsp: ADPCM, 2 samples a
byte, reference byte` for each of the ten shots, later pairs of a block
with a reference byte and one without, and two blocks with 3 samples a
byte. With `Verbose=2` the log has every port access, so you see the
DSP commands themselves: in a run of 200 s 75h 19 times, 74h 4 times
and 77h twice. `wavtone.py` and `wavstat.py` show the recording's
sound: the shots and the voice over the FM music.

## Warpath in the test VM

Warpath 1.0 is a 16-bit Windows game that writes its sound effects to
the FM chip's ports itself ([design.md](design.md) section 16). It is
the test of `WinFM=1` with a real game (`WINFM.EXE` in the table of
variants above is the quick one). It is not in the repository: bring
`WARPATH.EXE`, `MYIPX.DLL`, `WARPATH.HLP` and its `.WAV` files with
`--stage`. The game needs the mouse, so the run is an interactive one:

    printf '& C:\\SB\\W98SBH.EXE /NODEV /WAV C:\\SB\\RES\\MIX.WAV /LOG C:\\SB\\RES\\H.LOG\r\n600 C:\\SB\\WARPATH.EXE\r\n5 C:\\SB\\W98SBH.EXE /STOP\r\n' > STAGE/RUN.TXT
    tools/qemu/w98vm.py start OUT --stage STAGE --vxd W98SB.VXD --sound none --ini W98SB:WinFM=1

Then steer it with `w98vm.py key`, `click` and `shot`, on a 640 by 480
screen: Enter closes the About box, and the main menu's OPTIONS has the
check boxes "FM Synth" (on) and "WAV File" (off). The game keeps them
in `C:\WINDOWS\WARPATH.INI` as `AdlibSound=1` and `WaveFiles=0` under
`[Configuration]`, so a later run can bring that file and copy it there
from `RUN.TXT`. NEW GAME, Solo, PLAY GAME, a name, PLAY GAME starts a
game. A left click in the black sector screen sends the ship there, and
a right click fires the laser. Alt+F4 and Enter end the game, the
runner stops the helper and shuts Windows down, and `w98vm.py stop OUT`
reads the results back.

What you should see with `WinFM=1`: the VxD's log has `winfm: ports
388-38B of the System VM are the emulated FM chip's (WinFM=1)` and
`winfm: the System VM writes the FM ports`, the helper's log counts
`opl writes` (about 2000 for two minutes with a few shots) with `pcm
records 0`, and `wavtone.py OUT/res/MIX.WAV` lists the game's sounds:
the ship's start as a stretch of 5 s near 195 Hz, a laser shot as one
of 1.7 to 3.2 s, mostly around 2.2 kHz. Without the key the same
session gives `opl writes 0` and a silent recording.

For the other side run the suite and FMTEST with the switch on:
`tools/qemu/vmtest.sh sbtest --ini W98SB:WinFM=1` and the FM variant
above with the same option. Both give what they give without it.

To see that a Windows program's FM leaves a DOS program's transfer
alone, run both at once: start Warpath with `&` in `RUN.TXT`, then the
suite's batch file with a wait in front (`CHOICE /C:YN /T:Y,99 > NUL`
gives you 99 s to start a game), add `--ini W98SB:Verbose=2`, and keep
firing while the suite runs. Every SBTEST result says PASS, the VxD's
log has one `owner:` line, and its `io sys out 389` lines go on between
the suite's `dsp: play` lines.

## Epic Pinball in the test VM

Epic Pinball 2.1 (shareware) is the hardest test of the interrupt's
timing: it mixes by the DMA count in its timer interrupt and sets the
timer anew in every frame ([design.md](design.md) sections 5, 9 and
15). It is not in the repository. Bring
its files with `EXTRA=` or `--stage`. Its `SETUP.EXE` asks for the card
on the screen, so configure it once in a VM started with `w98vm.py
start` (Sound Blaster 16, then "No" to the `BLASTER` question on
`golden-snd.img`, and the port, IRQ and DMA of the emulated card), and
keep the two files it writes for later runs: `SOUNDCRD.INF` and the
driver it patches, `MDRV004R.MUS`.

A batch file that sets `BLASTER` and starts `PINBALL.EXE` plays the
title music. Four times Enter, a few seconds apart, start the first
table, and the screen changes from 400 to 480 lines when the table is
there (a script can wait for that with `w98vm.py shot`). The menus and
the play are different loads: in play the game runs its timer at 189 Hz
and reads the DMA count about 450 times a second. What to look at in
the helper's log after a minute of play:

- `block end to acknowledgement`: nearly all within 6 ms, a handful
  later.
- `block ends before the last was acknowledged`: a handful.
- `tools/qemu/wavlap.py OUT/res/MIX.WAV 63.8` on a recording of the
  play (the helper with `/NODEV /WAV C:\SB\RES\MIX.WAV`): no stretch
  that repeats the sound one lap (63.8 ms at 16,050 Hz) before.
- `interrupt requests held until the handler's IRET`: a handful, and
  `made again by the 20 ms watchdog`: a dozen or two. Duke Nukem 3D
  holds about 1000 of 14,800.

The same counters for Duke Nukem 3D's demo loop (below) show the other
kind of game, with blocks of 5.8 ms: about 13,500 of 14,800
acknowledgements within 1 ms. FastDoom 1.3.0's demo loop gives about
3200 of 3500.

## The clock test

`TICKTEST.EXE` ([tools/dos/ticktest](../tools/dos/ticktest/README.md))
is a DOS program that treats the PC's timer the ways games do: it runs
it at 18.2, 60, 189 and 1000 Hz, keeps interrupts off for 5, 20 and
60 ms, stays 10 ms in its timer handler, waits for the vertical retrace
in the handler, and sets the timer anew in every frame as Epic Pinball
does. It is the test of the timer fix ([design.md](design.md) section
15), and it needs no sound card.

**On a real PC** run it full screen, with the helper running:

    TICKTEST /G /E > TT.TXT

Each phase prints how far apart its timer interrupts came and, for the
first ten of 25 ms and more, what the tick before did. This is what the
timer fix has to give:

| Phase | What it does | With the timer fix | Without it |
| --- | --- | --- | --- |
| `epic`, `epicnm`, `epiceoi` | Epic Pinball's writes: FFFEh, the wait for the retrace, 6300, each with a control word | no interval of 12 ms or more | about 110 intervals of 55 to 60 ms in 10 s |
| `epicmiss` | the same, and every 16th frame waits for a second retrace | none over 25 ms but those waits | the same long intervals |
| `epicnl` | the same without FFFEh | no interval of 12 ms or more | the same |
| `epicnc` | `epic`'s counts without control words | about 110 intervals of 55 to 60 ms: a count alone waits for the period's end, on the chip as well | the same |

Then stop the helper (`W98SBH /STOP`) and read its log. The first
`timer:` line says that the fix is on, how many control words for the
timer it saw, how often it started the chip anew (nearly as often: a
control word for a count of 65536 starts nothing), how many of those
starts waited for a period's end, and how many counts came without a
control word (`epicnc`'s). The second says how far Windows' timer
device got ahead or behind by the starts, what was kept from the millisecond
clocks (the same figure, give or take a millisecond) and by how much
the time of day was set right. The clock in the taskbar should be
right to a second or so afterwards, after a long game too: the helper
sets it only when a whole second has come together
([design.md](design.md) section 15, "How well the clock is kept"). The
VxD's log at the end of the file says how long the chip takes to start
(`timer: the chip starts N/100 ticks after a count is written`). It was
about 150 on both real PCs measured.

With the check box on the Settings page cleared, or `TimerFix` set to
`0` in `HKEY_LOCAL_MACHINE\Software\W98SB` and Windows started anew, the
right-hand column is what you should see, and the `timer:` line says
that the fix is switched off.

**In the VM** the phases show no long interval either way: QEMU's
timer starts anew at any count. What the VM can check is that the
hooks are there and count what `TICKTEST` does:

    printf '@ECHO OFF\r\nC:\r\nCD \\SB\r\nTICKTEST /G > C:\\SB\\RES\\TTG.TXT\r\nECHO PASS > C:\\SB\\RES\\DONE.TXT\r\n' > tmp/ttg.bat
    HELPER='/NODEV /LOG C:\SB\RES\H.LOG' BAT=tmp/ttg.bat TMO=140 EXTRA=build/dos/ticktest/TICKTEST.EXE \
        tools/qemu/vmtest.sh tt --sound none --retrace precise --ini W98SB:Clock=2

`tests/vm/ticktest.bat` runs it in a window and full screen instead.
The VxD's log has `timer: the timer fix is on`, and the helper's log
(`tmp/vm/tt/res/H.LOG`) about 4470 control words seen, two fewer
starts, none after waiting, and about 850 counts left alone, which are
`epicnc`'s. For the other side import `"TimerFix"="0"` with `REG=` in a
first run with `--keep-disk` and run the test with `--keep`: the log
says `timer: the timer fix is switched off (TimerFix=0 in the
registry): nothing hooked`, and every counter stays 0.

`--ini W98SB:Clock=2` makes the card's clock the CPU's counter in the
VM, whose CPU does not say that the counter keeps one rate. Without it
the card runs on VTD's clock there, which QEMU's timer makes lose time
whenever a program sets the timer anew: use it for Epic Pinball and for
anything else that plays with the timer.

`TICKTEST` also prints what a read of a trapped port costs the program:
0.3 to 0.7 microseconds for the DMA count and the Sound Blaster's
status in the VM, 8 for the VGA's status in a window (that one leaves
the VM for QEMU). With other VMs running beside it these figures
scatter widely.

## Is the game held up?

When a game's picture hangs for a moment while its sound plays, three
lines of the helper's log say where the time went
([design.md](design.md) section 14). Play the same scene twice, once
each way you want to compare (the two paths, two presets, `/CP 5` and
`/CP 50` in the helper's Run entry), stop the helper each time
(`W98SBH /STOP`) and keep the log.

- `program: its port accesses while a transfer ran, the time between
  two` is the game's own rhythm. Epic Pinball in play reads the card
  about 450 times a second and then waits for the retrace, so most
  intervals are `<=1.5 ms` and one per frame is `<=20`. A hang is one
  frame more: an interval in `<=50` or `more`. Divide those two figures
  by the seconds played. The run with fewer of them per minute is the
  smoother one, and `longest` is the worst single hang.
- `program: the driver's time in one of them ... in a time-out` is what
  W98SB.VXD took. Everything in `<=10 us` to `<=100` is harmless. A
  count in `<=1000` or `more` is the driver holding the game for a
  millisecond, which is enough to miss a retrace.
- `helper: a round's work while a stream runs took` is the helper's
  share, with the sound card's driver under it. Rounds of `<=1` ms and
  more that come as often as the hangs are the suspect.

## The installer in the test VM

    make kit
    tools/qemu/insttest.sh                                       # -> tmp/vm/inst/

This is seven boots of one disk. Every step is checked on the disk with
mtools and with `REGEDIT /E` exports of the Run key, the uninstall key,
the VxD's key, the Device Manager entry's keys and `Software\W98SB`
(`resN/` per boot). It
exits 0 when every check passes:

1. Install W98SB 0.5.0's INF (taken from git, it writes a `device=`
   line), then 0.6.0's (it writes `/Q 60` into the helper's Run
   value), then this one twice with `RUNDLL.EXE setupx.dll,InstallHinfSection
   DefaultInstall 128 C:\SB\W98SB.INF` (128 means no restart), then once
   with right-click > Install's flag 132. Before all that a line `SET
   BLASTER=A220 I5 D1 T4` is appended to `AUTOEXEC.BAT`, as a sound
   card's own installer may write it, and `SYSTEM.INI` ends with a line
   without a line end, which the old INFs move into `[W98SB]`. Checks: the three files in
   `C:\W98SB` equal the kit's, the INF in `C:\WINDOWS\INF`, no W98SB
   device line left, `StaticVxD` in the registry, each `[W98SB]` key
   once and no other section's line in it, `C:\W98SB\SYSTEM.OLD` there. After this INF's first installation
   `AUTOEXEC.BAT` has one `SET BLASTER` line of W98SB's in place of the
   two old versions' two, so setupx ran `W98SBH /BLASTER` from the
   `RunOnce` value without a restart. It still has one after all three,
   for the defaults and as the last `SET BLASTER` line, the sound
   card's line is still there, `C:\W98SB\AUTOEXEC.OLD` exists and the
   `RunOnce` value is gone. Then the Run value (without a `/Q`), the
   preset `2`, `Compatible` `0`, `TimerFix` `1`, `WinFM` `0`,
   `VolumeBoost` `0`, the uninstall entry and the Device Manager entry
   (class `MEDIA`, named in the VxD's key, `DevLoader` `*CONFIGMG`,
   `EnumPropPages` naming `W98SBUI.DLL`).
2. Without `vmtest`'s device line: `W98SB.VXD <version>` in the VxD's
   log, loaded from the registry and only once. The kit's
   `TEST\SBHTEST.BAT /NOPAUSE` passes six times with `BLASTER from the
   environment` (`AUTOEXEC.BAT`'s line). The
   helper started from the Run key (its log, written at `/SAVELOG`),
   finds `BLASTER` in its own environment as the card's, leaves
   `AUTOEXEC.BAT` as it is and
   plays with the preset Balanced and a volume boost of 0 dB. Then
   `Preset` is set to `3`, `Compatible` to `1`, `TimerFix` to `0`,
   `WinFM` to `1` and `VolumeBoost` to `12`, and a helper is started
   with `/RESTART`, as the
   page does it: its log names Relaxed and 100, 50, 10 and 40 ms and a
   volume boost of 12 dB and
   says digital sound goes through waveOut by your choice, and the
   status in the registry says the driver runs and names the same.
   `W98SBH.EXE /EXPORT`, the page's "Export log", writes
   `W98SB-log.txt` to the desktop with the settings and the log
   "written just now", and leaves its answer with the path in the
   status. Config
   Manager runs the entry with no problem (`HKEY_DYN_DATA`). Then
   `CSConfigFlags=1` is imported, as Device Manager's Disable writes it.
3. Disabled: the VxD logs `disabled in Device Manager` and traps no port,
   the helper ends with `no W98SB.VXD` in its log and `Driver` = `not
   loaded ...` in the status. Then the flag is
   cleared and the entry deleted, as Device Manager's Remove does.
4. Removed: the VxD logs `removed in Device Manager` and traps no port.
   Then the INF is installed again, over a `[W98SB]` whose `Irq` was
   set to 7 before the boot, as a user does it: `Irq=7` is still there,
   each of the five keys once and nothing else, and W98SB's line in
   `AUTOEXEC.BAT` says `I7`.
5. Reinstalled, with a `Clock=1` line added to `[W98SB]` for the
   removal to find and `Irq` set to 10 by hand: the VxD emulates IRQ
   10, `BLASTER` still says `I7`, so the status says `Running, but
   BLASTER is not A220 I10 D1 H5 P330: restart Windows` and the
   starting helper writes W98SB's line anew with `I10`. The INF,
   installed once more after that (the fifth time), keeps the 10, and
   `AUTOEXEC.BAT` still has one line of W98SB's and the sound card's.
   The VxD traps its 22 ports again, `Preset` is still `3`,
   `Compatible` still `1`, `TimerFix` still `0`, `VolumeBoost` still
   `12` and `WinFM` still `1`, which the VxD's log confirms.
6. A DOS box has `BLASTER=A220 I10 D1 H5 P330 T6` now, and the status
   says `Running`. Then the removal with the `UninstallString` as
   Add/Remove Programs runs it,
   while the helper runs: `WININIT.INI` gets `NUL=C:\W98SB\W98SBH.EXE`.
7. Windows starts. The VxD is not loaded, the six files are gone,
   `Software\W98SB` is gone (the helper that ran during the removal
   did not bring its status back), and
   there is no device line, no `[W98SB]` key (`Clock` included), no
   `SET BLASTER` line of W98SB's (the sound card's is the one left),
   no `RunOnce` value, no Run value, no VxD key, no Device
   Manager entry and no uninstall key.

setupx starts the program of a `RunOnce` value and returns without
waiting for it, so the next job in `RUN.TXT` can run before the helper
has written `AUTOEXEC.BAT`. After an installation or a removal that
changes the file the test therefore runs `WAIT.BAT`, which looks every
two seconds, ten times at most, whether the file has the lines it
should have.

What setupx does with each INF entry is in [build.md](build.md) "The
installer and the kit".

## The page in Device Manager

The Settings page ([design.md](design.md) section 13) is looked at by
hand, with the keyboard, in a VM started with `w98vm.py start`. No
script checks it, because the checks are screenshots a person reads.
What the page rests on (the files, the registry values, a helper that
takes a new preset at `/RESTART`, the status it writes) is in
`insttest.sh` above.

    make kit
    mkdir -p tmp/vm/page-stage
    cp build/kit/W98SBKIT/W98SB* tmp/vm/page-stage/
    printf '60 C:\\WINDOWS\\RUNDLL.EXE setupx.dll,InstallHinfSection DefaultInstall 128 C:\\SB\\W98SB.INF\r\n' \
        > tmp/vm/page-stage/RUN.TXT
    tools/qemu/w98vm.py run tmp/vm/page --stage tmp/vm/page-stage --keep-disk --sound none   # installs, shuts down
    tools/qemu/w98vm.py start tmp/vm/page --keep --sound none                                 # the desktop, 45 s later
    tools/qemu/w98vm.py key tmp/vm/page meta_l-pause     # System Properties
    tools/qemu/w98vm.py key tmp/vm/page ctrl-tab         # Device Manager
    tools/qemu/w98vm.py key tmp/vm/page tab s right down # the tree, "Sound, ...", open it, W98SB's entry
    tools/qemu/w98vm.py key tmp/vm/page alt-r            # Properties
    tools/qemu/w98vm.py key tmp/vm/page ctrl-tab         # Settings
    tools/qemu/w98vm.py shot tmp/vm/page tmp/vm/page/settings.png

Give each key a second or two (a `sleep` between the commands). The
presets have the keys Alt+A, Alt+B and Alt+R, then Space to choose and
Enter for OK. Alt+C turns the compatible path's check box, Alt+T the
timer fix's, Alt+W the one for Windows games, Alt+V goes to the list
"Volume boost" (Down and Up choose), Alt+E is "Export log" (its message
box closes with Enter).
After OK or after a DOS box has closed, Alt+Tab brings System
Properties back to the front. `C:\W98SB\W98SBH.EXE /STOP` through
Start > Run (`meta_l-r`, `w98vm.py type`) writes the helper's log,
which `mtype` reads from the stopped VM's disk. Do not start the VM
again before that: a start empties `C:\SB\RES`.

What to look for, and what the VM showed:

- The entry's properties have three tabs: General, Settings, Driver.
- Idle after the start: `Running` twice, `Idle` twice, `Buffers:
  DirectSound: 5 / 23 ms, compatible: 90 / 80 ms`, and the same under
  the presets.
- With Windows' SB16 driver (`--golden golden-snd.img --sound sb16` and
  W98SB at 240h as under "Sound in the test VM"), after `SBTEST` and
  `FMTEST` have played in a DOS box while the page was open: digital
  sound and FM both `Compatible path (hardware buffers not available)`,
  `Digital sound: 90 ms, FM: 80 ms`.
- The DirectSound texts: while the helper runs and nothing changes for
  it, import a `.reg` file that sets `Digital`, `FM`, `Buffers` and
  `Path` (`DD`) in `Software\W98SB\Status`. The helper writes a string
  only when its own text changes, so the page shows them: `DirectSound
  (hardware buffers)`, `Digital sound: 5 ms, FM: 23 ms`, and with
  Aggressive selected `Digital sound: 5 ms, FM: 13 ms` under the
  presets.
- The check box and OK: the page, opened again, has it ticked, and both
  lines say `Compatible path (forced by setting)`.
- "Volume boost" shows Off after the installation. +12 dB and OK: the
  helper's log has `helper: volume boost 12 dB`, and the page, opened
  again, shows +12 dB. A helper started with `/V 9 ... /RESTART`: the
  list is grey and `Set on command line: +9 dB` stands beside it.
- Installed over a `[W98SB]` with `Irq=7` (`--ini W98SB:Irq=7` at the
  installing run): `Driver: Running, but BLASTER is not A220 I7 D1 H5
  P330: restart Windows`, in two lines. After a restart of Windows
  (Start > Run > `RUNDLL32 USER,ExitWindows`, then `stop` and `start
  --keep`) it says `Running`.
- A helper started with `/Q 200 ... /RESTART`: `Digital sound: 230 ms,
  FM: 220 ms (set on command line)`, and the line under the presets is
  grey.
- "Export log": a message box `The log is saved as
  C:\WINDOWS\Desktop\W98SB-log.txt.` Read the file from the stopped
  VM's disk with `mtype -i tmp/vm/page/c.img@@1M
  '::/WINDOWS/Desktop/W98SB-log.txt'`: the date, the status lines, `In
  detail` with the exact reasons, `Settings: Preset=2 Compatible=1
  TimerFix=1 WinFM=0 VolumeBoost=0`,
  the Run value and the helper's log. With the helper stopped the box
  adds that the file holds the log of its last run.
- The timer fix's check box cleared and OK: the VxD's log says `timer:
  the timer fix is switched off (the Settings page's switch)`, and
  `switched on` when the box is ticked again. With `TimerFix` `0` when
  Windows starts and the box ticked, `(after a restart of Windows)`
  appears beside it.
- Aggressive and OK: the helper's log has `helper: delays: preset
  Aggressive; waveOut: /Q 40 ms, /P 20 ms; DirectSound: /DL 5 ms, /FL
  10 ms`.
- After `/STOP`: `Helper: Not running`, a dash in the three lines below
  and nothing under the presets. Another preset and OK start the helper
  again.
- With the driver not loaded (the entry disabled and Windows restarted,
  or `Driver` set by a `.reg` file with the helper stopped): `Driver:
  Not loaded (disabled, or Windows not restarted)`, and a new preset is
  saved for the next start.

The VM has no sound card with DirectSound hardware buffers, so the
status lines of the DirectSound path are seen on a real PC only.

## The DOS test machine

`tools/dos/sbtest/selftest.sh` runs SBTEST and SBTEST32 under FreeDOS in
a throwaway QEMU (i440FX with QEMU's sb16). Both pass in all three
modes. `tools/qemu/dosvm.py` runs any DOS program under FreeDOS with
QEMU's sb16, AC'97 or Intel HDA recorded to a WAV file (`--help`). Both
need `qemu-system-i386`, `grub-mkrescue` with the i386-pc modules,
xorriso, sfdisk, `mkfs.fat`, mtools, curl and unzip. FreeDOS 1.3's
kernel and FreeCOM are fetched from ibiblio once into
`build/dos/freedos/`.

## A real PC

You need Windows 98 SE with a sound card that has a working Windows
driver, and the kit (`make kit`) copied over. Install, check and set it
up the way a user does ([INSTALL.md](../INSTALL.md)): the kit's
`TEST\SBHTEST.BAT` (six PASS lines, six beeps), then games by ear. Write
what each game needs into [compat.md](compat.md). For numbers, use the
helper's `/LOG` (`W98SBH /SAVELOG` writes it while the helper plays
on). Its `vxd: interrupts` line shows how quickly interrupts were
delivered and acknowledged. On a sound card with DirectSound hardware
buffers, `helper: digital sound goes ...` says which way the digital
sound took, and the `direct:` lines hold its gaps, its lead and its
time-outs ([design.md](design.md) section 11). The profiling counters
give the costs: `W98SBH /ZERO`, play 30 s, `W98SBH /DUMP file`. Both
are described in [design.md](design.md) section 7.

## Test-bed facts

- If you rewrite a batch file while DOS is executing it, DOS reads on at
  the old offset and runs whatever is there. So a batch file called from
  `AUTOEXEC.BAT` cannot safely replace `AUTOEXEC.BAT`.
- setupx mishandles a `SYSTEM.INI` whose last line has no line end
  ([build.md](build.md) "The INF"). `w98vm.py` ends the file with a line
  end in every run without `--ini-tail`.
- A DOS file write during a transfer stalls SBTEST's main loop in the VM
  for about 3 s, while its interrupt handler and the transfer keep time:
  real-mode `SBTEST /A8` with redirected output counts 21 to 31
  interrupts instead of 12. The DOS/4GW build and `/A16` do not show it.
- With the helper recording (`/WAV`) `SBTEST32 /A16` starts its transfer
  and does not return in 1 of 4 runs. Run it again.
- `w98vm.py --sound hda` gives the guest QEMU's Intel HD Audio instead of
  the sb16. Windows 98 SE has no driver for it, so bring a WDM driver
  with `--stage` and point the wizard at `C:\SB`. What Windows plays is
  in `OUT/out.wav`. With the one driver tested, W98SB takes the
  compatible path (`DirectSound gives no hardware buffer with global
  focus`).
- After the VM was held up, QEMU's HD Audio plays 1.2 to 1.4 times too
  fast for up to some seconds. That empties what the helper holds in
  reserve, and its log counts `underruns` although nothing is wrong. A
  busy host makes it more frequent. Compare several runs.
- `w98vm.py --pci BDF` hands a host PCI device to the guest. A device
  that cannot mask its interrupt needs a host interrupt line of its own.
  On a shared line QEMU ends at once, `OUT/qemu.log` says `Failed to set
  up TRIGGER eventfd signaling for interrupt INTX-0 ... Device or
  resource busy`, and the kernel log says `genirq: Flags mismatch`.
- During the Add New Hardware wizard's Plug and Play search the standard
  VGA screen shows garbage for about 40 s.
- QEMU's `wav` audio back end with Windows' SB16 driver takes about 40 s
  to shut down in some runs. Such a run takes 110 s.
