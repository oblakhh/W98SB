# tools/dos/sbtest/

`SBTEST.EXE` and `SBTEST32.EXE` are the DOS programs of the SBTEST
suite. They answer one question: does a Sound Blaster, or an emulation
of one, play? Every W98SB test in a DOS box runs them, and the kit
carries them in `TEST\`.

| File | What |
| --- | --- |
| `sbtest.c` | both programs: `SBTEST.EXE` (16-bit real mode) and `SBTEST32.EXE` (32-bit, DOS/4GW) |
| `build.sh` | builds the two into `build/dos/sbtest/` and copies Open Watcom's `DOS4GW.EXE` beside them (`make` runs it) |
| `selftest.sh` | runs both under FreeDOS in a throwaway QEMU with QEMU's sb16 |

## The modes

`SBTEST [/S8|/A8|/A16]` takes port, IRQ and DMA channels from `BLASTER`,
resets the DSP (expects AAh), reads its version (E1h) and plays a quiet
square wave of about 460 Hz. It prints the DMA count and address every
110 ms and ends with `sbtest: PASS` or `sbtest: FAIL`. A last line says at how
many interrupts the PIC showed the IRQ in service when the handler began
(it reads the in-service register, as a game does that checks for a
spurious IRQ 7). It does not decide the result. Exit code 0 is a
pass, 1 a fail, 2 means no DSP.

| Mode | Transfer | DSP commands | Pass |
| --- | --- | --- | --- |
| `/S8` (default) | 1 s of 8-bit mono at 11025 Hz, single-cycle DMA | 14h | the one end-of-block interrupt came |
| `/A8` | 2 s of 8-bit mono at 22050 Hz, auto-init DMA, SB Pro style | 48h, then 1Ch | half the expected interrupts or more |
| `/A16` | 2 s of 16-bit stereo at 44100 Hz, auto-init on the 16-bit channel, SB16 style, like Duke Nukem 3D at 44 kHz | 41h, then B6h 30h | half the expected interrupts or more |

`SBTEST32` is the same program as a 32-bit DOS/4GW 1.97 client, the
extender of Doom and Duke Nukem 3D. Its interrupt handler runs in
protected mode and its DMA buffer comes from DPMI function 0100h. Put
`DOS4GW.EXE` beside it or on the path, or it will not start.

## Build and test

`make` runs `build.sh` (Open Watcom: `wcl -bt=dos`, `wcl386 -l=dos4g`).
The output is reproducible for a given Open Watcom build. `DOS4GW.EXE` is
Open Watcom's own `binw/dos4gw.exe` (sha256
`b8265123ac8a189637448618409ef3ecd2e9f3e1a47062c685a02240f688dec1`),
which may be shipped with programs built by Open Watcom. The kit carries
it with a notice ([install/DOS4GW.TXT](../../../install/DOS4GW.TXT)).

`selftest.sh` expects three PASS lines from each program on QEMU's sb16.
To run it you need qemu-system-i386, grub-mkrescue with the i386-pc modules
(`/usr/lib/grub/i386-pc`), xorriso, sfdisk, mkfs.fat, mtools, curl and
unzip. It fetches FreeDOS 1.3's kernel and FreeCOM from ibiblio once
into `build/dos/freedos/`. The runs in the Windows 98 test VM are in
[docs/testing.md](../../../docs/testing.md).
