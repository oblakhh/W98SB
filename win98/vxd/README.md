# win98/vxd/

`W98SB.VXD` is the static Windows 98 VxD, the environment of the SB16
core (`win98/core/`) inside Windows 98. It traps the Sound Blaster's, the
OPL's and the MPU-401's ports in every DOS VM, takes the two DMA channels
from VDMAD, raises the virtual IRQ through VPICD, advances transfers
from a 1 ms time-out and hands sound data to the helper through shared
memory, or writes digital sound straight into a DirectSound buffer the
helper lends it. It also keeps the emulated card's clock and holds the
timer fix for DOS games. How and why is explained in
[docs/design.md](../../docs/design.md) sections 2 to 7, 11 (the direct
path) and 15 (the clock and the timer fix).

| File | What |
| --- | --- |
| `main.c` | the DDB and control procedure, `Device_Init` (the `[W98SB]` settings, the Device Manager entry, the traps, the DMA channels, the shared memory), `Init_Complete` (the DMA address and count ports), the I/O trap, the IRQ claimed at the first DOS access, the DMA channel model, the interrupt, the time-out, the short block ended a few instructions after its command, the card's clock, the timer fix's hooks, the profiling counters, `W32_DeviceIoControl` for the helper, the direct path's checks on the helper's buffer |
| `vmm.h` | the VMM, VPICD, VDMAD and VTD services used (`#pragma aux` dynalinks), constants and structures. Each number's source is in design.md section 3 |
| `vmm.c` | the C-convention services as naked jumps |
| `log.c` | the log: QEMU's debug console (port E9h, only when it reads back E9h) and the log ring in the shared memory |
| `vxd.h` | the VxD's internal declarations |

The shared interface with the helper is `win98/include/w98sb.h`. The
version comes from `win98/include/version.h`.

## Build

`make` compiles these files, `win98/core/`'s `sbcore.c`, `direct.c`
and `timerfix.c` and the ADPCM decoder (`win98/core/sox/`, under the
GNU LGPL, [docs/build.md](../../docs/build.md) "The ADPCM decoder")
with Open Watcom's
`wcc386`, links them with `wlink system win_vxd` and fixes the LE header
with `tools/lefix.py`. The result is `build/win98/W98SB.VXD`. The
reasons for the flags are in [docs/build.md](../../docs/build.md) "Flags
and why".

## Use and test

Windows loads it from the registry: the installer writes
`StaticVxD=C:\W98SB\W98SB.VXD` under
`HKLM\System\CurrentControlSet\Services\VxD\W98SB`. A
`device=C:\W98SB\W98SB.VXD` line in `SYSTEM.INI`'s `[386Enh]` does the
same, and with both it still loads once. Its settings are the
`[W98SB]` keys described in the root `README.md` under "Settings" and
in docs/settings.md. It is a static VxD, so it loads when Windows
starts and not later. `tools/qemu/vmtest.sh` and `insttest.sh` test it
in the test VM ([docs/testing.md](../../docs/testing.md)). Its log is
in the helper's `/LOG` file and, in the VM, on QEMU's debug console.
