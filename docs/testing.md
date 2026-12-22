# Testing

Here is how W98SB is tested, from a quick check on your Linux machine up
to games on a real PC: the host tests, the Windows 98 test VM and what
it needs, the SBTEST suite, the installer test and the DOS test machine.
For each run you also find what it shows when all is well. The scripts
and their call lines are in [tools/qemu/README.md](../tools/qemu/README.md).

Contents: Levels, `make test`, The test bed, Runs in the test VM, The
SBTEST suite and its variants, Sound in the test VM, Duke Nukem 3D in the
test VM, The installer in the test VM, The DOS test machine, A real PC,
Test-bed facts.

## Levels

| Level | Command | Needs |
| --- | --- | --- |
| the SB core on the host | `make test` | gcc, python3 |
| the SBTEST suite in a Windows 98 DOS box | `tools/qemu/vmtest.sh sbtest` | the test VM |
| the installer: install, use, remove | `tools/qemu/insttest.sh` | the test VM, `make kit` |
| what Windows plays | `vmtest.sh` with `HELPER=` or `--golden golden-snd.img`, `wavtone.py` | the test VM |
| SBTEST under FreeDOS | `tools/dos/sbtest/selftest.sh` | QEMU, GRUB, mtools |
| games by ear | the kit's `TEST\SBHTEST.BAT`, then games | a real Windows 98 PC |

Before a release we run `make test`, the SBTEST suite, the installer
test, and on a real PC `SBHTEST.BAT` and a game.

## `make test`

`win98/tests/test_sbcore.c` drives `win98/core/sbcore.c` with a fake
clock and a fake DMA channel. It checks the DSP's reset and version, the
single-cycle and auto-init transfers with their block-end interrupts at
the right times, a stalled (masked) channel, a late poll that owes
several interrupts, the OPL timers of the AdLib detection, and the
MPU-401's reset and UART mode. It prints `test_sbcore: all checks pass`.
`win98/tests/test_latency.c` checks the helper's delay control
(`win98/helper/latency.h`): the decision per window, and a model of the
digital sound's path through a pause of the helper, which must end with
the delay back at its target, drained or skipped. It prints
`test_latency: all checks pass`.
Then `tools/check_version.py` runs ([build.md](build.md) "The version").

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
| Simulate_Int | `vmtest.sh sim --ini W98SB:IrqMode=2` | the experimental interrupt path (mode 2). SBTEST's line `the PIC showed IRQ 5 in service at 0 of N interrupts` is expected there (N of N in mode 1) |
| loaded twice | `REG=tests/vm/twice.reg vmtest.sh twice --keep-disk`, then `vmtest.sh twice --keep --keep-disk` | the second boot has the registry's `StaticVxD` and the `device=` line: one copy logs `another W98SB.VXD is loaded already ... this copy unloads`, the other passes SBTEST |
| the IRQ owned exclusively | `EXTRA=build/win98/IRQHOG.VXD vmtest.sh hog0 --vxd IRQHOG.VXD` | W98SB leaves the IRQ alone: `IRQHOG: IRQ 05 (exclusive)`, then `irq: IRQ 5 is taken by a driver that does not share it`. SBTEST fails with 0 interrupts and does not hang, so `vmtest` reports rc=1 here |
| the IRQ owned exclusively, mode 2 | the same with `vmtest.sh hog2 ... --ini W98SB:IrqMode=2` | `irq: IRQ 5 by Simulate_Int (IrqMode=2, experimental)`, SBTEST passes |
| the IRQ owned, shared | the same with `--ini IRQHOG:Share=1` | the shared virtual IRQ beside another owner |
| a sound driver on the SB's IRQ | `w98vm.py run` with `--golden golden-snd.img --sound sb16 --ini W98SB:Port=240 --ini W98SB:Dma=3 --ini W98SB:HDma=7`, `BLASTER A240 I5 D3 H7`, the helper running | Windows' SB16 driver keeps IRQ 5 and plays (the helper's waveOut opens), W98SB logs that IRQ 5 is taken (with `--ini W98SB:IrqMode=2`: `Simulate_Int`, and SBTEST passes on IRQ 5) |
| FM and MPU-401 | `BAT=tests/vm/fmtest.bat EXTRA=build/dos/fmtest/FMTEST.EXE vmtest.sh fm` | OPL3 found at 388h, 220h, 228h, and the MPU answers `FEh` |
| Adlib Tracker II's detection | `BAT=tests/vm/at2.bat EXTRA=build/dos/fmtest/FMTEST.EXE vmtest.sh at2 --retrace precise` (or `dumb`, QEMU's default) | `FMTEST /R` finds the OPL3 at 388h and 220h and prints how many reads of 3DAh the retrace waits took |
| the DMA registers | `BAT=tests/vm/dma.bat vmtest.sh dma` | address and count move and wrap |
| the DSP alone | `BAT=tests/vm/dsp.bat vmtest.sh dsp` | reset, version 4.05 |

## Sound in the test VM

    HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' tools/qemu/vmtest.sh helper
    tools/qemu/wavtone.py tmp/vm/helper/res/MIX.WAV

The helper's recording of the suite holds six stretches of SBTEST's
square wave at 450 to 500 Hz (wavtone's estimate), 1 to 2.5 s each.
`/NODEV` plays the queue as a card would, so a pause of the helper
shortens a stretch. Recording
slows the DOS box (the file writes), so these runs are not timing
evidence. On `golden-snd.img` with `--sound sb16` QEMU records what
Windows played (`OUT/out.wav`). Windows' SB16 driver there needs the
helper's `/Q 200` (with less it plays in bursts). `wavstat.py` shows
where a recording has sound.

## Duke Nukem 3D in the test VM

`tests/vm/duke.bat` and `duke240.bat` start `DUKE3D.EXE` (1.3D) from the
staged game files. The game is not in the repository: bring your own
with `--stage DIR`, with `DUKE3D.CFG` set to Sound Blaster for effects
and music. What you should see: no "Error initializing sound", the title
and the demo loop with effects and FM music until the runner's time-out.
The VxD's statistics count blocks and OPL writes.

## The installer in the test VM

    make kit
    tools/qemu/insttest.sh                                       # -> tmp/vm/inst/

This is seven boots of one disk. Every step is checked on the disk with
mtools and with `REGEDIT /E` exports of the Run key, the uninstall key,
the VxD's key and the Device Manager entry's keys (`resN/` per boot). It
exits 0 when every check passes:

1. Install W98SB 0.5.0's INF (taken from git, it writes a `device=`
   line), then this one twice with `RUNDLL.EXE setupx.dll,InstallHinfSection
   DefaultInstall 128 C:\SB\W98SB.INF` (128 means no restart), then once
   with right-click > Install's flag 132. Checks: the two files in
   `C:\W98SB` equal the kit's, the INF in `C:\WINDOWS\INF`, no W98SB
   device line left, `StaticVxD` in the registry, each `[W98SB]` key
   once, the last `SET BLASTER` line the INF's, the Run value, the
   uninstall entry and the Device Manager entry (class `MEDIA`, named in
   the VxD's key, `DevLoader` `*CONFIGMG`).
2. Without `vmtest`'s device line: `W98SB.VXD <version>` in the VxD's
   log, loaded from the registry and only once. The kit's
   `TEST\SBHTEST.BAT /NOPAUSE` passes six times with `BLASTER from the
   environment` (`AUTOEXEC.BAT`). The
   helper started from the Run key (its log, written at `/STOP`). Config
   Manager runs the entry with no problem (`HKEY_DYN_DATA`). Then
   `CSConfigFlags=1` is imported, as Device Manager's Disable writes it.
3. Disabled: the VxD logs `disabled in Device Manager` and traps no port,
   the helper ends with `no W98SB.VXD` in its log. Then the flag is
   cleared and the entry deleted, as Device Manager's Remove does.
4. Removed: the VxD logs `removed in Device Manager` and traps no port.
   Then the INF is installed again.
5. Reinstalled: the VxD traps its 22 ports again.
6. Removal with the `UninstallString` as Add/Remove Programs runs it,
   while the helper runs: `WININIT.INI` gets `NUL=C:\W98SB\W98SBH.EXE`.
7. Windows starts. The VxD is not loaded, the four files are gone, and
   there is no device line, no `[W98SB]` key, no active `SET BLASTER`
   line (they are `REM` lines), no Run value, no VxD key, no Device
   Manager entry and no uninstall key.

What setupx does with each INF entry is in [build.md](build.md) "The
installer and the kit".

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
helper's `/LOG` (`W98SBH /SAVELOG` writes it while the helper plays on). Its `vxd:
interrupts` line shows how quickly interrupts were delivered and
acknowledged, the line after it how mode 2 delivered them. The profiling
counters give the costs: `W98SBH /ZERO`, play 30 s, `W98SBH /DUMP file`.
Both are described in [design.md](design.md) section 7.

## Test-bed facts

- If you rewrite a batch file while DOS is executing it, DOS reads on at
  the old offset and runs whatever is there. So a batch file called from
  `AUTOEXEC.BAT` cannot safely replace `AUTOEXEC.BAT`.
- setupx mishandles a `SYSTEM.INI` whose last line has no line end
  ([build.md](build.md) "The installer and the kit"). `w98vm.py` ends
  the file with a line end in every run.
- During the Add New Hardware wizard's Plug and Play search the standard
  VGA screen shows garbage for about 40 s.
- QEMU's `wav` audio back end with Windows' SB16 driver takes about 40 s
  to shut down in some runs. Such a run takes 110 s.
- `SBTEST /A8` with redirected output can count 21 to 31 interrupts
  instead of 12 in the VM ([open-points.md](open-points.md) "Interrupt
  and timing").
