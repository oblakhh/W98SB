# win98/helper/

`W98SBH.EXE` is the Win32 helper without a window. It reads the record
ring the VxD fills in the shared memory and plays it through Windows.
PCM is resampled to 44.1 kHz 16-bit stereo, OPL register writes drive
Nuked OPL3 20 ms after their time stamps, MIDI bytes go to `midiOut` a
fixed delay after theirs (`/M`), the mix gets the SB16 mixer's volumes and
a make-up gain with a soft limiter (`/V`) and leaves through `waveOut` in
10 ms blocks with a queue of `/Q` ms. Digital sound waits about `/P` ms
(default 30) before the mix, and a delay beyond that, from a time the
helper did not get to run, is taken out again (`latency.h`). It also
writes the log (`/LOG`) and
the profiling report (`/ZERO`, `/DUMP`). The protocol is in
[docs/design.md](../../docs/design.md) sections 4 and 7, the options in
the root `README.md` under "Settings".

| File | What |
| --- | --- |
| `w98sbh.c` | the helper |
| `latency.h` | the delay control: the decision once per 250 ms, the same for digital sound and FM, checked on the host by `win98/tests/test_latency.c` |
| `nuked/` | Nuked-OPL3-fast, a faster version of Nuked OPL3 1.8 (`opl3.c`, `opl3.h`, `wf_rom.h`), unmodified, LGPL 2.1 or later, with its origin and hashes in `nuked/README.md` |

## Build

`make` builds `build/win98/W98SBH.EXE` with MinGW-w64
(`i686-w64-mingw32-gcc`), without a C run-time, against kernel32, user32
and winmm. The reasons for the flags are in
[docs/build.md](../../docs/build.md) "Flags and why".

## Use and test

The helper starts with Windows from the registry's Run key (the
installer writes `C:\W98SB\W98SBH.EXE /Q 60 /LOG C:\W98SB\W98SBH.LOG`).
One instance runs at a time, `/STOP` ends it, and `/SAVELOG` makes it
write its log while it plays on. Without the VxD it
exits with code 3. In the test VM, `HELPER='/NODEV /WAV
C:\SB\RES\MIX.WAV' tools/qemu/vmtest.sh helper` records the mix, and
`tools/qemu/wavtone.py` measures it
([docs/testing.md](../../docs/testing.md) "Sound in the test VM").

## License

The helper links Nuked OPL3 (LGPL 2.1 or later), so a distributed
`W98SBH.EXE` follows the LGPL for that part: its complete source is this
repository, and the kit carries the LGPL's text and where the source is
(`NUKEDOPL.TXT`, written by `install/kit.sh`).
