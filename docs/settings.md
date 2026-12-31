# W98SB: advanced settings

Most people never need this file. The Settings page in Device Manager
has the choices that matter, and the root `README.md` (`README.TXT` in
the kit) explains them. Here you find what the page does not offer: the
helper's options, the driver's diagnostic keys, how the two ways of
playing sound are chosen and tuned, and the log. In the kit this file
is `SETTINGS.TXT`.

## The helper's options

The helper starts with Windows from the registry
(`HKLM\Software\Microsoft\Windows\CurrentVersion\Run`, value `W98SBH`)
with `C:\W98SB\W98SBH.EXE /LOG C:\W98SB\W98SBH.LOG`. To add an option,
open that value with regedit, append the option to the line and restart
Windows.

To start the helper by hand: Start > Run > `C:\W98SB\W98SBH.EXE /LOG
C:\W98SB\W98SBH.LOG`. Without the driver it ends at once with exit
code 3, and its log says `device no W98SB.VXD`.

The everyday options:

| Option | Effect |
| --- | --- |
| `/V dB` | Volume boost on digital sound and FM in dB, -24 to 24, for example `/V 9` or `/V -6` (quieter). Loud peaks are bent softly instead of clipped. MIDI is not affected. Without `/V` the choice "Volume boost" on the Settings page counts (Off after the installation). |
| `/Q ms` | Compatible path: how much sound is kept queued for Windows (60 with the choice Balanced). Less means less delay. Without `/Q` the helper starts with the choice's value and raises it by itself, up to 200, when the sound card's driver needs more and the sound has gaps. When the game's DOS box closes it goes back. With `/Q` it stays as you set it. |
| `/P ms` | Compatible path: how much digital sound the helper keeps in reserve (30 with Balanced, 5 to 300). Less means less delay, but on a busy PC you may hear a short gap now and then. It grows together with `/Q`, unless you set it. |
| `/M ms` | MIDI bytes are sent this long after the game wrote them (default 40, at most 500). The music's rhythm then stays even when the helper is held up briefly. |
| `/IDLE ms` | Close the sound device when no DOS program has played anything for this long (default 3000). It opens when you open a DOS box, for at least 10 seconds. MIDI and DirectSound close after ten times as long. `/IDLE 0` keeps them open all the time. |
| `/NODS` | Do not use DirectSound at all. Everything then plays on the compatible path. The check box "Always use compatible path" on the Settings page does the same. |
| `/DL ms` | DirectSound: how far ahead the driver writes digital sound (5 with Balanced, 1 to 200). More means more delay and fewer tiny gaps on a busy PC. |
| `/DLMAX ms` | DirectSound: how far the driver may raise `/DL` by itself when a game's sound keeps coming too late (20, 40 or 60 with the three choices, at most 200). `/DLMAX 0` keeps `/DL` fixed. |
| `/FL ms` | DirectSound: how far ahead the helper renders FM music (20 with Balanced, 5 to 200). Less means less delay. If FM music has short gaps, raise it (`/FL 30`, `/FL 40`). |
| `/LOG file` | When the helper ends, save the driver's log and the statistics to this file. |
| `/SAVELOG` | Save the running helper's log now, to its `/LOG` file. The sound keeps playing. |
| `/EXPORT` | Write the status and the log (saved now, when a helper runs) to `W98SB-log.txt` on the desktop. |
| `/STOP` | End the running helper. Only one runs at a time. |
| `/RESTART` | End the running helper and start this one in its place, for example with other options. |

And the ones for testing and measuring:

| Option | Effect |
| --- | --- |
| `/WAV file` | Record the helper's mix to a WAV file. This disturbs the game's timing, so use it for tests only. Digital sound that the driver writes into DirectSound itself is not in the file: add `/NODS` to get it there. |
| `/NODEV` | Open no sound device (with `/WAV`, for tests). |
| `/DSSW` | Use DirectSound even when the sound card has no hardware buffers. For tests only: it sounds bad. |
| `/CP ms` | DirectSound: how often the helper tells the driver where the sound card is playing (default 5, 1 to 1000). |
| `/BLASTER` | Write W98SB's `SET BLASTER` line in `C:\AUTOEXEC.BAT` for the card's settings in `[W98SB]`, then end. One line, in the place of earlier ones, and only when something would change. The installer runs this, and every starting helper does the same by itself. Use it from Windows (Start > Run), not from a batch file that `AUTOEXEC.BAT` calls. |
| `/NOBLASTER` | Take W98SB's `SET BLASTER` line out of `C:\AUTOEXEC.BAT`, then end. The removal runs this. The next start of the helper puts the line back. |
| `/ZERO` | Start or reset the driver's profiling counters. They cost nothing until then. |
| `/DUMP file` | Write the profiling counters to a file: how much time the driver takes for the game's port accesses and for its own timer, and how quickly an interrupt reaches the game. Typical use: `/ZERO`, play for 30 s, `/DUMP C:\W98SB\PROF.TXT`. |

## Options and the Settings page

The three choices on the Settings page are sets of these options:

| Choice | `/Q` | `/P` | `/DL` | `/DLMAX` | `/FL` |
| --- | --- | --- | --- | --- | --- |
| Aggressive | 40 | 20 | 5 | 20 | 10 |
| Balanced | 60 | 30 | 5 | 40 | 20 |
| Relaxed | 100 | 50 | 10 | 60 | 40 |

The figures the page shows follow from them. On the compatible path
digital sound is buffered `/Q` + `/P` and FM `/Q` + 20 ms. With
DirectSound digital sound is buffered `/DL` and FM `/FL` + 3 ms.

An option in the helper's Run value wins over the page's choice. With
`/Q`, `/P`, `/DLMAX` or `/FL` there the page's Buffers line says "(set
on command line)", and the line under the three choices turns grey.
`/DL` alone is not marked that way. `/NODS` keeps the compatible path
whatever the check box says. With `/V` there the list "Volume boost" is
grey, and the page says beside it what `/V` sets.

"Volume boost" on the page is the value `VolumeBoost` in
`HKEY_LOCAL_MACHINE\Software\W98SB`: `0` (Off), `6` or `12`. W98SB up
to 0.7.0 always played with 12.

## The two ways the sound can take

**The compatible path** works with every sound card. The helper mixes
digital sound and FM and hands them to Windows' wave output, which
keeps a queue. The queue and the helper's reserve make sound about
0.1 s late with Balanced.

**DirectSound** skips the queue. The driver writes the game's digital
sound (effects, speech, and the music of games that mix it themselves)
straight into a DirectSound buffer on your sound card, and it plays
about 15 ms late. FM music goes into a second such buffer and plays
about 35 ms late. W98SB uses this way by itself when DirectX is
installed and your sound card's driver offers DirectSound hardware
buffers. Otherwise everything plays on the compatible path. MIDI goes to
Windows' MIDI output either way. The helper's log tells you which way
the sound went and why: look for the lines `helper: digital sound goes
...` and `helper: FM and the helper's mix go ...`. The Settings page
shows the same in plain words.

With DirectSound the lead for digital sound adapts itself. Most games
keep the short one (`/DL`). The driver can only pick up the sound for
the time that has passed since it last ran. When a game keeps it
waiting, that sound arrives late and in a lump, and each lump would
leave a tiny gap. So the driver writes further ahead for such a game,
up to `/DLMAX`, and comes back down slowly when things are calm. If even `/DLMAX` is not enough, that game's digital
sound takes the compatible path for a while.

Tested with an Audigy 2 ZS and Creative's driver. How it works inside
is in the project's `docs/design.md`, sections 11, 12 and 14.

## The driver's diagnostic keys

The driver reads the `[W98SB]` section of `C:\WINDOWS\SYSTEM.INI` when
Windows starts. The card's own keys (`Port`, `Irq`, `Dma`, `HDma`,
`Mpu`) are in the README under "Settings". These are the others:

| Key | Default | Meaning |
| --- | --- | --- |
| `Verbose` | 0 | log detail. 1: transfers and DMA programming. 2: every port access |
| `Prof` | 0 | 1: the profiling counters also time the game's interrupt handler |
| `WinFM` | 0 | for tests. 1: "Emulate OPL3 chip for Windows games" is on whatever the check box on the Settings page says |
| `Clock` | 1 | where the emulated card's time comes from. 1: the CPU's own counter where the CPU says that it keeps one rate (newer CPUs do), and Windows' timer on all others. 0: always Windows' timer. Try 0 if all sound plays too fast or too slow. 2: the CPU's counter on any CPU |

The installer does not write these keys. Removing W98SB deletes them.

## The log

Until you ask for it, the log stays in memory, so W98SB doesn't keep
writing to your disk (an SSD or an SD card) while you play. It holds
the helper's statistics and the driver's log: the settings it read and
whether it got every port.

- **Export log** on the Settings page writes the status and the log to
  `W98SB-log.txt` on your desktop (`C:\W98SB\W98SBH.EXE /EXPORT` is
  that button as a command).
- `C:\W98SB\W98SBH.EXE /SAVELOG` writes `C:\W98SB\W98SBH.LOG` at once,
  and the sound keeps playing.
- The helper also writes the log when you stop it (`/STOP`).

Windows' shutdown ends the helper without writing the log, and so does
a crash, so save it first.
