# win98/core/

This is the emulated Sound Blaster 16 as a DOS program sees it at its
ports, in portable C: the DSP 4.05 (8- and 16-bit, single-cycle and auto-init
playback, the SB and SB Pro commands, the timing of block ends and
interrupts), the SB16 mixer with its interrupt status, the OPL3's register
interface with the two timers, the MPU-401 in UART mode. It knows nothing
of Windows. Its environment supplies the DMA reads, the interrupt line,
the output records, the wake-up and the log. The timing model is
explained in [docs/design.md](../../docs/design.md) section 4.

| File | What |
| --- | --- |
| `sbcore.h` | the interface: what the core calls (`sbh_*`) and what the environment calls (`sb_*`) |
| `sbcore.c` | the core |

There are two environments: `win98/vxd/main.c` (the VxD, built with Open
Watcom) and `win98/tests/test_sbcore.c` (the host test, built with GCC).
That is why the file stays in the C99 subset both compilers take
([docs/build.md](../../docs/build.md) "Flags and why"). `make test` runs
the host test.
