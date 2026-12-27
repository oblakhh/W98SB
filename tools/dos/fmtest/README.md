# tools/dos/fmtest/

`FMTEST.EXE` is a 16-bit DOS program that answers one question: is
there an OPL chip and an MPU-401? It runs the two-timer detection every
AdLib driver uses at `/A` (hex, default 388, or 220 or 228 for the Sound
Blaster's own ports), tells OPL2 from OPL3 and plays a note on each
register array. Then it tries the MPU-401's reset and UART mode at `/P`
(default 330) and plays one MIDI note. With `/N` it plays no notes. With
`/R` it detects the OPL the way Adlib Tracker II does: it waits for the
VGA's vertical retrace instead of two clock ticks and prints how many
reads of port 3DAh those waits took (a faked retrace answers within a
few). With `/K` it strikes the two OPL notes by their keys alone,
without writing the instruments: they sound only where the chip still
has what an FMTEST before wrote, which is the test of a helper started
in between. The
exit code is 0 when both are found (1 OPL missing, 2 MPU missing, 3
both). The kit carries it in `TEST\`.

| File | What |
| --- | --- |
| `fmtest.c` | the program |
| `build.sh` | `wcl -bt=dos -ms` into `build/dos/fmtest/FMTEST.EXE` (`make` runs it) |

In the test VM you run it with
`BAT=tests/vm/fmtest.bat tools/qemu/vmtest.sh fm`
([docs/testing.md](../../../docs/testing.md)).
