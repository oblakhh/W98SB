# tools/dos/fmtest/

`FMTEST.EXE`, a 16-bit DOS program: is there an OPL chip and an MPU-401?
It runs the two-timer detection every AdLib driver uses at `/A` (hex,
default 388, or 220 or 228 for the Sound Blaster's own ports), tells
OPL2 from OPL3 and plays a note on each register array. Then it tries
the MPU-401's reset and UART mode at `/P` (default 330) and plays one
MIDI note. `/N` plays no notes. Exit code 0 when
both are found (1 OPL missing, 2 MPU missing, 3 both). The kit carries it
in `TEST\`.

| File | What |
| --- | --- |
| `fmtest.c` | the program |
| `build.sh` | `wcl -bt=dos -ms` into `build/dos/fmtest/FMTEST.EXE` (`make` runs it) |

In the test VM: `BAT=tests/vm/fmtest.bat tools/qemu/vmtest.sh fm`
([docs/testing.md](../../../docs/testing.md)).
