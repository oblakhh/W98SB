# tools/qemu/

Here are the test machines: the Windows 98 SE test VM that runs W98SB,
FreeDOS VMs for DOS programs, and the WAV analysis of what they played.
[docs/testing.md](../../docs/testing.md) tells you what the machines
need and how the tests use these scripts.

| Call | What it does |
| --- | --- |
| `w98vm.py golden [--base IMAGE]` | makes `golden.img` (raw) from a Windows 98 SE image you supply (`$SBVM_BASE`, default `$SBVM_DIR/win98-sb-base.qcow2`) |
| `w98vm.py run OUT --stage DIR --vxd NAME --ini SEC:K=V ...` | one unattended run: files into `C:\SB`, `SYSTEM.INI` entries, boot, the guest's `W98RUN.EXE` executes `RUN.TXT` and shuts down, `C:\SB\RES` back into `OUT/res`, the VxD's log in `OUT/debugcon.log`, Windows' sound in `OUT/out.wav` |
| `w98vm.py start / key / type / click / shot / hmp / stop [--commit NAME]` | the same VM interactively (driver installs, Windows programs). `click OUT X Y [left\|right\|none]` moves the mouse to that pixel of a screenshot and clicks. `--commit` saves its disk as a new image in `$SBVM_DIR`. `--sound hda` (also with `run`) is QEMU's HD Audio for a WDM driver, `--pci BDF` a host PCI device on vfio-pci |
| `vmtest.sh NAME [options]` | stages the built VxD, the helper and the DOS tests and runs a batch file from `tests/vm/` (`BAT=`, `HELPER=`, `EXTRA=`, `TMO=`). Exit 0 when SBTEST passes. Results in `$VMTEST_OUT/NAME` |
| `insttest.sh` | the installer test: installs the kit's `W98SB.INF`, boots with what it installed, removes it and checks every step in seven boots of one disk (`KIT=`, default `build/kit/W98SBKIT`). Results in `$VMTEST_OUT/inst` |
| `dosvm.py OUT --config F --autoexec F --copy SRC ...` | FreeDOS in a throwaway QEMU with QEMU's sb16, AC'97 or Intel HDA, the sound recorded to a WAV file, screenshots and scripted keys |
| `wavstat.py FILE.wav` | where in a recording there is sound (RMS and peak per window) |
| `wavtone.py FILE.wav` | the stretches of sound in a recording with length, level and pitch |
| `wavlap.py FILE.wav LAP_MS ...` | stretches of a recording that repeat the sound one lap of a game's DMA buffer before (a card that ran ahead of the game's mixer) |

Images and output: `$SBVM_DIR` (default `build/vm`), `$SBVM_BASE`,
`$VMTEST_OUT` (default `tmp/vm`). QEMU runs at nice 19, so your machine
stays usable during a run. DOS and Windows programs only run inside the
VMs, not on the host.
