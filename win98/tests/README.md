# win98/tests/

Here you find the tests of the VxD's parts that need no Windows, and a
test double for the test VM. `make test` runs the first, and the test
VM's variants use the second.

| File | What |
| --- | --- |
| `test_sbcore.c` | the SB core (`win98/core/sbcore.c`) on the host with a fake clock and a fake DMA channel: the DSP protocol, transfers and their interrupts at the right times, a stalled channel, a late poll, the OPL timer detection, the MPU-401 |
| `test_latency.c` | the helper's delay control (`win98/helper/latency.h`): the decision per window, and a model of the digital sound's path through a pause of the helper |
| `irqhog/irqhog.c` | `IRQHOG.VXD`: a static VxD that virtualises an IRQ through VPICD before W98SB initialises (`SYSTEM.INI` `[IRQHOG]` `Irq=`, default 5, and `Share=1` allows sharing) and does not raise it: "the SB's IRQ belongs to another driver" in the test VM |

## Build and run

    make test        # builds test_sbcore and test_latency with gcc and runs them: "all checks pass"
    make             # also builds build/win98/IRQHOG.VXD

`IRQHOG.VXD` in the test VM:
`EXTRA=build/win98/IRQHOG.VXD tools/qemu/vmtest.sh hog0 --vxd IRQHOG.VXD`
([docs/testing.md](../../docs/testing.md) "The SBTEST suite and its
variants").
