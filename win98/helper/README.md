# win98/helper/

`W98SBH.EXE` is the Win32 helper without a window. It reads the record
ring the VxD fills in the shared memory and plays it through Windows.
PCM is resampled to 44.1 kHz 16-bit stereo, OPL register writes drive
Nuked OPL3 20 ms after their time stamps, MIDI bytes go to `midiOut` a
fixed delay after theirs (`/M`), the mix gets the SB16 mixer's volumes and
a soft limiter, with the volume boost before it when one is chosen (the
Settings page, `/V`), and leaves through `waveOut` in
10 ms blocks with a queue of `/Q` ms. Digital sound waits about `/P` ms
(default 30) before the mix, and a delay beyond that, from a time the
helper did not get to run, is taken out again (`latency.h`). Where the
sound card's driver has DirectSound hardware buffers, the helper lends
the VxD one, and the digital sound never passes through here
([docs/design.md](../../docs/design.md) section 11), and the helper's
own mix goes into a second DirectSound buffer instead of waveOut's
queue (`dsmix.h`, section 12). It also writes the log (`/LOG`,
`/SAVELOG`, `/EXPORT`) and the profiling report (`/ZERO`, `/DUMP`). Its
four delays come as one preset from the registry, and it writes its
status there for the page in Device Manager (`win98/devmgr/`, section
13). When it starts it checks that `BLASTER` names the card and keeps
its `SET BLASTER` line in `C:\AUTOEXEC.BAT` equal to the card's settings
(`blaster.h`, `/BLASTER`, section 6). It passes the page's switches for
the timer fix and the OPL3 chip for Windows games to the VxD and, for
the timer fix, sets Windows' time of day right (sections 15 and 16).
The protocol is in [docs/design.md](../../docs/design.md) sections 4 and
7, the options in [docs/settings.md](../../docs/settings.md).

| File | What |
| --- | --- |
| `w98sbh.c` | the helper |
| `waveq.h` | finds gaps in what the card plays and decides when the waveOut queue grows, checked on the host by `win98/tests/test_waveq.c` |
| `latency.h` | the delay control: the decision once per 250 ms, the same for digital sound and FM, checked on the host by `win98/tests/test_latency.c` |
| `dsmix.h` | the mix in a DirectSound buffer: what to render and where each round, silence behind the play cursor, the FM cursor against the VxD's clock, checked on the host by `win98/tests/test_dsmix.c` |
| `sysini.h` | the `[W98SB]` section in the text of `SYSTEM.INI`: added, completed or taken out, a line that an earlier installer moved into it put back, other lines untouched, checked on the host by `win98/tests/test_sysini.c` |
| `blaster.h` | W98SB's `SET BLASTER` line in the text of `AUTOEXEC.BAT`: one line for the card, other lines untouched, checked on the host by `win98/tests/test_blaster.c` |
| `oplload.h` | what a starting helper loads into its synthesizer: the FM chip's registers as the VxD kept them, in a safe order and without the key-on bits, checked on the host by `win98/tests/test_oplload.c` |
| `nuked/` | Nuked-OPL3-fast, a faster version of Nuked OPL3 1.8 (`opl3.c`, `opl3.h`, `wf_rom.h`), unmodified, LGPL 2.1 or later, with its origin and hashes in `nuked/README.md` |

## Build

`make` builds `build/win98/W98SBH.EXE` with MinGW-w64
(`i686-w64-mingw32-gcc`) from `w98sbh.c`, `nuked/opl3.c` and
`win98/core/timerfix.c`, without a C run-time, against kernel32, user32,
advapi32 and winmm. `DSOUND.DLL` is loaded by name when it is needed, so the
helper starts on a PC without DirectX. The reasons for the flags are in
[docs/build.md](../../docs/build.md) "Flags and why".

## Use and test

The helper starts with Windows from the registry's Run key (the
installer writes `C:\W98SB\W98SBH.EXE /LOG C:\W98SB\W98SBH.LOG`).
One instance runs at a time, `/STOP` ends it, `/RESTART` ends it and
takes its place, and `/SAVELOG` makes it write its log while it plays
on. Without the VxD it
exits with code 3. In the test VM, `HELPER='/NODEV /WAV
C:\SB\RES\MIX.WAV' tools/qemu/vmtest.sh helper` records the mix, and
`tools/qemu/wavtone.py` measures it
([docs/testing.md](../../docs/testing.md) "Sound in the test VM").

## License

The helper links Nuked OPL3 (LGPL 2.1 or later), so a distributed
`W98SBH.EXE` follows the LGPL for that part: its complete source is this
repository, and the kit carries the LGPL's text and where the source is
(`NUKEDOPL.TXT`, written by `install/kit.sh`).
