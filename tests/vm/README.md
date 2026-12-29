# tests/vm/

These are the batch files the Windows 98 test VM runs in a DOS box.
`tools/qemu/vmtest.sh` stages one as `C:\SB\T.BAT` together with the
built VxD, the helper and the DOS test programs
([docs/testing.md](../../docs/testing.md)). Each sets `BLASTER` where
its program reads it, writes its results to `C:\SB\RES\` and ends with
`C:\SB\RES\DONE`, which tells the runner it is done.

| File | Runs | Settings |
| --- | --- | --- |
| `sbtest.bat` | the SBTEST suite: `SBTEST` and `SBTEST32`, `/S8`, `/A8`, `/A16` (the default of `vmtest.sh`) | 220h, IRQ 5, DMA 1, 5 |
| `sbtest240.bat` | the same beside Windows' own SB16 driver (`golden-snd.img`) | 240h, IRQ 7, DMA 3, 7 |
| `dsp.bat` | `SBTEST /S8` alone: DSP reset and version | 220h |
| `dma.bat` | `SBTEST /A8` and `/A16`: the DMA address and count as a program reads them | 220h |
| `adpcm.bat` | `SBTEST /P4`, `/P26`, `/P2` and `SBTEST32 /P4`: a tone as ADPCM in each of the three kinds | 220h, IRQ 5, DMA 1 |
| `fmtest.bat` | `FMTEST` at 388h, 220h and 228h, and the MPU-401 | 220h |
| `fmkeep.bat` | `FMTEST`, a new helper with `/RESTART`, then `FMTEST /K`: the notes after the restart without their instruments written again (needs `EXTRA=build/dos/fmtest/FMTEST.EXE` and `HELPER=` with `/NODEV /WAV C:\SB\RES\MIX.WAV`) | 220h |
| `at2.bat` | `FMTEST /R`, Adlib Tracker II's OPL detection, at 388h and 220h (needs `EXTRA=build/dos/fmtest/FMTEST.EXE`) | 220h |
| `winfm.bat` | `WINFM.EXE`, a Windows program at the FM chip's ports (needs `EXTRA=build/win98/WINFM.EXE` and `--ini W98SB:WinFM=1`) | none |
| `ticktest.bat` | `TICKTEST` in a window and in mode 13h: the clock test (needs `EXTRA=build/dos/ticktest/TICKTEST.EXE`, `TMO=150`, and `HELPER=` with `/LOG` for the timer fix's counters) | none |
| `duke.bat` | Duke Nukem 3D's start-up and demo loop (the game's files staged with `--stage`) | 220h, IRQ 5, DMA 1, 5 |
| `dn2.bat` | Duke Nukem II's intro with its ADPCM effects (the game's files staged with `EXTRA=` or `--stage`) | 220h, IRQ 5, DMA 1 |
| `duke240.bat` | the same beside Windows' SB16 driver | 240h, IRQ 7, DMA 3, 7 |

`twice.reg` is not a batch file: `REG=tests/vm/twice.reg` makes
`vmtest.sh` import it before the batch file. It loads the staged
`W98SB.VXD` from the registry as the installer does, so at the next boot
of the same disk it loads beside `vmtest.sh`'s `device=` line too
([docs/testing.md](../../docs/testing.md)).

To run one, name it in `BAT`, for example
`BAT=tests/vm/fmtest.bat tools/qemu/vmtest.sh fm`.
