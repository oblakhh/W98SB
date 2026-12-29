# win98/core/

This is the emulated Sound Blaster 16 as a DOS program sees it at its
ports, in portable C: the DSP 4.05 (8- and 16-bit, single-cycle and auto-init
playback, the SB and SB Pro commands, ADPCM playback decoded to 8-bit
samples (section 17), the timing of block ends and interrupts), the
SB16 mixer with its interrupt status, the OPL3's register
interface with the two timers (once for the DOS boxes and once for the
System VM, section 16) and a copy of the registers as last written for
a helper that starts later (section 12), the MPU-401 in UART mode. It knows nothing
of Windows. Its environment supplies the DMA reads, the interrupt line,
the output records, the wake-up and the log. The timing model is
explained in [docs/design.md](../../docs/design.md) section 4. Beside it
lives the direct path's writer: it puts a transfer's samples into a
looping DirectSound buffer and keeps them in step with the buffer's play
cursor (section 11).

| File | What |
| --- | --- |
| `sbcore.h` | the interface: what the core calls (`sbh_*`) and what the environment calls (`sb_*`) |
| `sbcore.c` | the core |
| `adpcm.h` | the ADPCM decoder as the core uses it: a state and three functions, nothing about how a code becomes a sample ([docs/design.md](../../docs/design.md) section 17) |
| `sox/` | the decoder that is linked: SoX's codec for Creative's ADPCM, reduced, with `adpcm_sox.c` that puts `adpcm.h` on it. GNU LGPL 2.1 or later, unlike the rest of this folder, with its origin, hashes and changes in `sox/README.md` |
| `direct.h`, `direct.c` | the direct path: the play cursor extrapolated from the helper's cursor pairs, the samples converted and scaled to 16-bit stereo, silence behind the play cursor, the lead held against the two clocks' drift |
| `timerfix.h`, `timerfix.c` | the timer fix's arithmetic ([docs/design.md](../../docs/design.md) section 15): the instruction that carries a control word for the timer, and what is taken out of Windows' clocks. The VxD and the helper use it, `win98/tests/test_timerfix.c` tests it |

There are two environments: `win98/vxd/main.c` (the VxD, built with Open
Watcom) and the host tests `win98/tests/test_sbcore.c`,
`test_direct.c` and `test_timerfix.c` (built with GCC).
That is why the files stay in the C99 subset both compilers take
([docs/build.md](../../docs/build.md) "Flags and why"). `make test` runs
the host tests.

## The ADPCM decoder can be swapped

`sbcore.c` knows `adpcm.h` and no decoder. The build links the one C
file the Makefile's `ADPCM` names, by default `sox/adpcm_sox.c`. With
`make ADPCM=<your file>` another decoder takes its place, and neither
the core nor the tests change
([docs/build.md](../../docs/build.md) "The ADPCM decoder").

## License

The files in `sox/` are under the GNU LGPL 2.1 or later, so a
distributed `W98SB.VXD` follows the LGPL for that part: its complete
source is this repository, and the kit carries the LGPL's text, the
files' notices and where the source is (`SOXADPCM.TXT`, written by
`install/kit.sh`). Everything else here is under the MIT license.
