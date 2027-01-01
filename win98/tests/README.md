# win98/tests/

Here you find the tests of the VxD's parts that need no Windows, and a
test double for the test VM. `make test` runs the first, and the test
VM's variants use the second.

| File | What |
| --- | --- |
| `test_sbcore.c` | the SB core (`win98/core/sbcore.c`) on the host with a fake clock and a fake DMA channel: the DSP protocol, transfers and their interrupts at the right times, a stalled channel, a late poll, a poll so late that the card stands still, a game that mixes behind the position it reads, one that keeps its own time with a long buffer, ADPCM through whichever decoder is linked (a tone in each of the three kinds, the reference byte, blocks that go on, a reset, auto-init, pause and continue, a masked channel, the interrupt when the last sample's time is over), the OPL timer detection, the copy of the OPL's registers for a helper that starts later, the System VM's own index registers and timers at the OPL (`WinFM=1`), the MPU-401 |
| `test_adpcm.c` | the ADPCM decoder the build links, through `win98/core/adpcm.h` alone: a tone in each kind, encoded by trying and decoded again, comes back within a stated tolerance. The number of samples a byte gives, a copy of the state, a block that goes on, the reference byte, the reset, and no wrap at the ends of the range |
| `adpcm_enc.h` | the tests' ADPCM encoder. It holds no decoding rule: it tries all 256 values of each byte through the decoder interface and keeps the nearest. `test_sbcore.c`, `test_adpcm.c` and SBTEST's block generator (`tools/dos/sbtest/adpcmgen.c`) use it |
| `test_waveq.c` | the growing waveOut queue (`win98/helper/waveq.h`): drivers that are content, one that needs more, a helper held off, clocks that drift |
| `test_latency.c` | the helper's delay control (`win98/helper/latency.h`): the decision per window, and a model of the digital sound's path through a pause of the helper |
| `test_direct.c` | the direct path's writer (`win98/core/direct.c`) with a model of a sound card that plays the looping buffer on its own clock: every frame plays once and in order, a card 500 ppm fast or slow is followed by single frames, a late poll leaves a gap of silence and no old sound, a pause of the helper is bridged, the memory is left alone once the helper stays away or says the buffer is lost, chunks of one frame, a pause of the time-out, a leaping cursor and useless pairs, the automatic lead (growing, its limit, coming down, a new buffer), a chunk longer than the buffer, the smallest and the largest buffer, formats, volumes, gain and limiter, and nothing is written outside the buffer |
| `test_timerfix.c` | the timer fix's arithmetic (`win98/core/timerfix.c`): which instruction is a control word for the timer, a model of Windows' timer device beside a chip that is started anew, the sums at their edges, an hour of starts with parts of a tick, and the time of day read and set in whole ticks, as Windows does it |
| `test_dsmix.c` | the helper's mix in a DirectSound buffer (`win98/helper/dsmix.h`) with a card that plays the looping buffer: rounds on time and late, gaps that play silence and never old sound, a pause longer than half the buffer, and the FM cursor held to the clock against drift |
| `test_sysini.c` | the helper's edit of `SYSTEM.INI` (`win98/helper/sysini.h`): the section added after a last line with and without a line end, missing keys completed, values kept, a line moved in by an earlier installer put back, two such lines left alone, an end-of-file mark, the removal, too little room, a second run changes nothing |
| `test_blaster.c` | the helper's edit of `AUTOEXEC.BAT` (`win98/helper/blaster.h`): an empty file, the line appended, the piled-up lines of earlier installers made one, a sound card's own line kept before and after W98SB's, CR LF and LF kept, a last line without a line end, an end-of-file mark, the removal, a second run changes nothing |
| `test_oplload.c` | the FM registers a starting helper loads from the VxD's copy (`win98/helper/oplload.h`), with Nuked OPL3 as the helper builds it: the modes first, every register once, no key-on bit and no timer, held keys stay silent, and the next note has the level and pitch of a synthesizer that heard every write, on both register sets |
| `irqhog/irqhog.c` | `IRQHOG.VXD`: a static VxD that virtualises an IRQ through VPICD before W98SB initialises (`SYSTEM.INI` `[IRQHOG]` `Irq=`, default 5, and `Share=1` allows sharing) and does not raise it: "the SB's IRQ belongs to another driver" in the test VM |
| `winfm/winfm.c` | `WINFM.EXE`: a Windows program that looks for the FM chip at 388h the way programs do (the timer test) and plays one note for 1.5 s, all with port accesses from the System VM. It writes `winfm: status 00 then c0 then 00: PASS` to `C:\SB\RES\WINFM.TXT` where the emulated chip answers (`WinFM=1`, [docs/design.md](../../docs/design.md) section 16) and FAIL where nothing does |

## Build and run

    make test        # builds the ten tests with gcc and runs them: "all checks pass"
    make             # also builds build/win98/IRQHOG.VXD and WINFM.EXE

`IRQHOG.VXD` in the test VM:
`EXTRA=build/win98/IRQHOG.VXD tools/qemu/vmtest.sh hog0 --vxd IRQHOG.VXD`
([docs/testing.md](../../docs/testing.md) "The SBTEST suite and its
variants").

`WINFM.EXE` in the test VM:
`BAT=tests/vm/winfm.bat EXTRA=build/win98/WINFM.EXE tools/qemu/vmtest.sh winfm --ini W98SB:WinFM=1`
([docs/testing.md](../../docs/testing.md) "The SBTEST suite and its
variants").
