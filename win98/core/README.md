# win98/core/

This is the emulated Sound Blaster 16 as a DOS program sees it at its
ports, in portable C: the DSP 4.05 (8- and 16-bit, single-cycle and auto-init
playback, the SB and SB Pro commands, the timing of block ends and
interrupts), the SB16 mixer with its interrupt status, the OPL3's register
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
| `direct.h`, `direct.c` | the direct path: the play cursor extrapolated from the helper's cursor pairs, the samples converted and scaled to 16-bit stereo, silence behind the play cursor, the lead held against the two clocks' drift |
| `timerfix.h`, `timerfix.c` | the timer fix's arithmetic ([docs/design.md](../../docs/design.md) section 15): the instruction that carries a control word for the timer, and what is taken out of Windows' clocks. The VxD and the helper use it, `win98/tests/test_timerfix.c` tests it |

There are two environments: `win98/vxd/main.c` (the VxD, built with Open
Watcom) and the host tests `win98/tests/test_sbcore.c`,
`test_direct.c` and `test_timerfix.c` (built with GCC).
That is why the files stay in the C99 subset both compilers take
([docs/build.md](../../docs/build.md) "Flags and why"). `make test` runs
the host tests.
