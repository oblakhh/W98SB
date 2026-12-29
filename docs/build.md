# Building W98SB

Here is how you build W98SB from source on Linux: what you need, what
each make target gives you, why the build flags are what they are, where
the version lives, the build container, how CI and releases build it,
and how the installer and the kit are put together. The tests have
their own page, [testing.md](testing.md).

## Requirements

Any x86-64 Linux with:

| What | For | Where it comes from |
| --- | --- | --- |
| GNU make, gcc, python3 | everything: the host tests, `tools/lefix.py`, `tools/check_version.py` | the distribution |
| Open Watcom V2 (`wcc386`, `wcc`, `wrc`, `wlink`, `wcl`, `wcl386`) in `/opt/watcom` or `$WATCOM` | `W98SB.VXD`, `W98SBUI.DLL`, `IRQHOG.VXD`, the DOS test programs. `DOS4GW.EXE` is copied from its `binw/` | the `ow-snapshot.tar.xz` of a release on github.com/open-watcom/open-watcom-v2 |
| MinGW-w64, 32-bit (`i686-w64-mingw32-gcc`, `MINGW=` overrides) | `W98SBH.EXE`, `W98RUN.EXE`, `WINFM.EXE` | the distribution (`gcc-mingw-w64-i686`) |
| zip (or python3's `zipfile`), git | `make kit` (the zip, `VERSION.TXT`'s commit) | the distribution |

To install Open Watcom, download `ow-snapshot.tar.xz`, check its sha256
against the one GitHub shows for the asset, and unpack it with `sudo mkdir
-p /opt/watcom && sudo tar -xJf ow-snapshot.tar.xz -C /opt/watcom`. If
you put it elsewhere, set `WATCOM` for make. The release the project
pins is `OW_TAG` in `docker/Dockerfile`. If you would rather skip all
this, Docker or Podman give you the same toolchain in a container ("The
build container" below).

## Targets

    make                         # everything in the table below
    make WATCOM=$HOME/watcom     # Open Watcom elsewhere
    make test                    # the host tests and the version check
    make kit                     # the kit for users (after make)
    make clean

| Output of `make` | What | Built with |
| --- | --- | --- |
| `build/win98/W98SB.VXD` | the driver: `win98/vxd/` and `win98/core/` (`sbcore.c`, `direct.c`, `timerfix.c`, and the ADPCM decoder, "The ADPCM decoder" below) | `wcc386`, `wlink system win_vxd`, `tools/lefix.py` |
| `build/win98/W98SBH.EXE` | the helper, with Nuked OPL3 and `win98/core/timerfix.c` linked in | MinGW, no C run-time |
| `build/win98/W98SBUI.DLL` | the Settings page in Device Manager, a 16-bit DLL: `win98/devmgr/` | `wcc`, `wrc`, `wlink system windows_dll` |
| `build/win98/W98RUN.EXE` | the test VM's runner | MinGW, no C run-time |
| `build/win98/IRQHOG.VXD` | a test double that owns an IRQ | as `W98SB.VXD` |
| `build/win98/WINFM.EXE` | a Windows program at the FM chip's ports, the test of `WinFM=1` | MinGW, no C run-time |
| `build/dos/sbtest/` | `SBTEST.EXE`, `SBTEST32.EXE` with `DOS4GW.EXE` | `tools/dos/sbtest/build.sh` (Open Watcom, and the host's gcc for the ADPCM blocks) |
| `build/dos/fmtest/FMTEST.EXE` | the OPL and MPU-401 test | `tools/dos/fmtest/build.sh` (Open Watcom) |
| `build/dos/ticktest/TICKTEST.EXE` | the clock test's DOS program | `tools/dos/ticktest/build.sh` (Open Watcom) |

For a given Open Watcom and MinGW build the output is reproducible.

`make test` builds and runs the eight host tests with the host's gcc (no
Windows, no VM): `win98/tests/test_sbcore.c` against
`win98/core/sbcore.c` and the ADPCM decoder, `test_adpcm.c` against the
ADPCM decoder alone, `test_latency.c` against
`win98/helper/latency.h`, `test_direct.c` against `win98/core/direct.c`,
`test_dsmix.c` against `win98/helper/dsmix.h`, `test_timerfix.c`
against `win98/core/timerfix.c`, `test_oplload.c` against
`win98/helper/oplload.h` with Nuked OPL3 and `test_blaster.c` against
`win98/helper/blaster.h`. Then it runs `tools/check_version.py`
("The version" below).

`make kit` runs `install/kit.sh`, which gathers the kit for users:
`build/kit/W98SBKIT/` (8.3 names, CR LF text files) and
`build/w98sb-<label>.zip`. What is in it and where each file comes from
is under "The installer and the kit" below. `<label>` is the version,
followed by `$W98SB_BUILD` when that is set (development builds,
"Releases" below).

`make clean` removes `build/win98/`, the DOS programs and the kit. The
test VM's images and `tmp/` stay.

## The ADPCM decoder

The core decodes ADPCM through `win98/core/adpcm.h`
([design.md](design.md) section 17), and the build links exactly one
implementation of that header: the C file the Makefile's variable
`ADPCM` names. The default is `win98/core/sox/adpcm_sox.c`, the codec
of SoX under the GNU LGPL 2.1 or later
(`win98/core/sox/README.md`).

    make                                   # SoX's decoder
    make ADPCM=win98/core/adpcm_mine.c     # another one

Three things link that file: `W98SB.VXD` (as `adpcm.obj`), the host
tests `test_sbcore` and `test_adpcm`, and `adpcmgen`, the host program
that encodes the ADPCM blocks of `SBTEST /P4`, `/P26` and `/P2`
(`tools/dos/sbtest/`). `make test` and `make kit` take the same
variable, so give it to each of them.

The file implements the three functions of `adpcm.h`, with a state that
fits into `struct adpcm`, in the C99 subset of `win98/core/` and without
the C library, floating point or memory allocation, because the VxD runs
it in ring 0. Run `make clean` first. The tests hold no decoding rule,
so they tell you whether a tone comes through and whether the core
counts right. `make kit` writes `SOXADPCM.TXT` only for a file in
`win98/core/sox/`: a decoder from elsewhere needs its own notice in
`install/kit.sh` and in the root `README.md` "Licenses".

**As long as SoX's decoder is linked, `W98SB.VXD` contains LGPL code.**
What that asks of a distribution and how the kit meets it is under "The
kit" below.

## Flags and why

The flags are in the `Makefile`. Here are the reasons.

**The VxD (Open Watcom)**

- `wlink system win_vxd` links a static VxD. Windows 98 loads it
  (`StaticVxD` in the registry, or `device=` in SYSTEM.INI) only after
  `tools/lefix.py` has set every LE object's EXECUTABLE flag and
  relocation base 0. Without that, VMM refuses the file.
- The DDB is exported as ordinal 1 (`export W98SB_DDB.1`). All segments
  are `PRELOAD NONDISCARDABLE`, because the VxD's code runs at event
  time.
- Compiler flags (`VCFLAGS`): `-mf` flat model, `-s` no stack checks,
  `-zl -zls` no default library records, `-fpi87 -fp6` inline x87, `-ei`
  32-bit enums, `-zastd=c99`, `-bt=vxd`, warnings as errors.
- The 64-bit arithmetic of `sbcore.c` and `main.c` needs three small
  modules of Open Watcom's `lib386/nt/clib3s.lib`, the only library the
  VxD links: `i8d` (`__U8D`, division), `i8m` (`__U8M`, multiplication)
  and `i8s` (`__U8RS`, shift). Nothing else of the C library is used
  (you can see it in the link map, `build/win98/vxd/w98sb.map`).
- Because of these modules the VxD carries the notice of the Sybase Open
  Watcom Public License 1.0 section 2.2(d) in its data
  (`w98sb_ow_notice`, `win98/vxd/main.c`). The DOS programs, which link
  Open Watcom's DOS C library, and `W98SBUI.DLL`, which links its 16-bit
  Windows C library, carry the same notice from `tools/dos/ownotice.h`.
- VMM services are called through `#pragma aux` with the bytes of
  `int 20h; dw service; dw device` (`win98/vxd/vmm.h`), the C-convention
  services through naked jumps (bit 15 of the service number).
- `win98/core/` is in the C99 subset both GCC and Open Watcom compile:
  no VLAs, no compound literals. The host tests build the same files
  with GCC. That holds for the ADPCM decoder in `win98/core/sox/` too,
  which is compiled with the same flags.

**The helper and the runner (MinGW-w64)**

- No C run-time: `-nostartfiles -nodefaultlibs`, entry `_start@0`, only
  `kernel32`, `user32`, `advapi32` (the helper's registry values),
  `winmm` and `libgcc` (64-bit division). `memset`
  and `memcpy` are the helper's own. That way the programs run on a
  plain Windows 98 SE without any run-time DLL.
- `-march=i686 -mno-sse -mfpmath=387`: no SSE, for the Pentium II-class
  CPUs Windows 98 runs on.
- `opl3.c` alone is compiled with `-O3`: Nuked-OPL3-fast gains up to 30 %
  from it, the rest of the helper stays at `-O2`. `-DOPL_FIX_4OP_PITCH=1`
  goes to both compilations, because it changes the structures in
  `opl3.h` (`win98/helper/nuked/README.md`).
- `--disable-dynamicbase,--disable-nxcompat,--no-insert-timestamp`:
  Windows 98's loader knows no ASLR or NX flags, and leaving out the
  time stamp keeps the output reproducible.

**The page in Device Manager (Open Watcom, 16-bit)**

- `W98SBUI.DLL` is a 16-bit Windows DLL, because that is what Windows
  98's Device Manager loads ([design.md](design.md) section 13). `wcc
  -bt=windows -bd` compiles for a Windows DLL, `-ml` is the large model
  (far code and data pointers, as every Windows interface here wants
  them), `-zu` says the stack is not in the DLL's data segment (a DLL
  runs on its caller's stack), `-s` leaves out stack checks, `-os -2`
  is small 286 code, and warnings are errors.
- The two functions Windows calls (`EnumPropPages` and the dialog
  procedure) are `__loadds`: they load the DLL's data segment
  themselves.
- `wrc -r` compiles the dialog to a `.res` file, and a second `wrc` run
  binds it to the linked DLL. The include path has Open Watcom's
  `h/win` first, for the 16-bit `windows.h`.
- `wlink system windows_dll` links against Open Watcom's 16-bit C
  library and `windows.lib`. The link file exports `EnumPropPages` as
  ordinal 1 and imports by ordinal what Open Watcom's libraries lack:
  `COMMCTRL.160` (`CreatePropertySheetPage`) and the 16-bit KERNEL's
  registry functions 217, 218, 220, 225 and 226. The code calls those
  by names of its own (`KRegOpenKey` ...), because `shell.lib` has
  other functions of the plain names.

**The DOS programs (Open Watcom)**

- `SBTEST`, `FMTEST` and `TICKTEST` are 16-bit DOS programs (`wcl -bt=dos`).
  `SBTEST32` is a DOS/4GW program (`wcl386 -l=dos4g`) that needs
  `DOS4GW.EXE` (Open Watcom's `binw/dos4gw.exe`, DOS/4GW 1.97) beside it.

## The version

The release version is kept in one place, `win98/include/version.h`:
`W98SB_VERSION_MAJOR`, `_MINOR`, `_PATCH` and `W98SB_VERSION_STR`
("0.8.0"). The VxD's DDB takes the major and minor version from it, the
VxD's first log line and the helper's log name the string, and `kit.sh`
and the release workflow read it. The interface version of the shared
memory between the VxD and the helper, `W98SB_VERSION` in
`win98/include/w98sb.h`, is separate and changes only with that layout.

Some copies cannot include the header. `tools/check_version.py` (part of
`make test`) checks them: the INF's `Product` string, the first 12 lines
of `README.md`, `RELEASE-NOTES.md` and `INSTALL.md`, and a `## W98SB
<version>` heading in `RELEASE-NOTES.md`. For a new version, change
`version.h` and those lines and add the release notes' section, all in
one commit.

## The build container

`docker/Dockerfile` is one image with every tool `make`, `make test` and
`make kit` need. With it the project builds the same way on any x86-64
machine with Docker or Podman, and in CI. It is Debian (slim) pinned by
digest, with make, gcc, python3, MinGW-w64 (i686), zip, git, and Open
Watcom V2 in `/opt/watcom` pinned by release tag and sha256. The pins
live only in the `Dockerfile`. The repository is not copied into the
image. The checkout is mounted at `/work`, the working directory.

On your machine, as yourself (the output in `build/` belongs to you):

    tools/docker-build.sh                 # builds the image, then tools/build_all.sh
    tools/docker-build.sh make clean      # any other command
    make docker                           # the same as the first line

By hand, as CI does it:

    docker build -t w98sb-build -f docker/Dockerfile .
    docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" w98sb-build tools/build_all.sh

The container runs as the checkout's owner (`--user`), so everything in
`build/` and `dist/` belongs to that user, as in a native build. `HOME=/tmp`
gives the tools a writable home, because the user has no entry in the
image's passwd. Open Watcom's Linux tools are x86-64 binaries, so on
other hosts set `PLATFORM=linux/amd64` for `docker-build.sh`.

To move to a newer Open Watcom, change `OW_TAG` and `OW_SHA256` together.
To move to a newer base image, change its tag and its digest together.

The container's VxD, DOS programs, INF and text files equal a native
build byte for byte. Only `W98SBH.EXE` differs, because it depends on the
MinGW build.

## Continuous integration

`.github/workflows/ci.yaml` runs on every push to any branch and on pull
requests, and you can start it by hand. Changes to Markdown files,
`docs/` and `LICENSE` alone do not start it. It builds the image with
`docker/build-push-action` (cached in the GitHub Actions cache, tagged
`w98sb-build:ci`), runs `tools/build_all.sh` in it and keeps the kit's
zip as the artifact `w98sb-kit`.

## Releases

`.github/workflows/release.yaml` covers three cases:

| Trigger | Label | Result |
| --- | --- | --- |
| a push to `main` | `<version>-dev.<UTC commit time YYYYmmddHHMMSS>.g<short hash>` | the pre-release **snapshot** is deleted and created again on this commit: "Development build <label>" |
| a tag `vX.Y.Z` | `X.Y.Z` | the release `vX.Y.Z`, "W98SB X.Y.Z". If the tag is not `v` + `version.h`'s version, the workflow stops with an error. If the release exists, its files are replaced |
| a manual run | as for a push | the packages as the artifact `release` only, nothing published |

Its jobs:

- `version` reads `version.h` and checks the tag.
- `package` builds in the container with `W98SB_BUILD` set
  (`tools/build_all.sh`, then `tools/package_release.sh <label>` puts the
  kit into `dist/`), runs `tools/source_archive.sh <label>` (`git
  archive` of the commit into `dist/w98sb-<label>-source.tar.gz`) and
  keeps `dist/`.
- `publish` adds `SHA256SUMS` and the notes: for a development build a
  short line, for a release the `## W98SB <version>` section of
  `RELEASE-NOTES.md`, both with an installation paragraph.

So a release goes like this: change the version ("The version" above),
commit, `git tag vX.Y.Z`, push `main` and the tag.

## The installer and the kit

The kit is what a user gets in `w98sb-<version>.zip`. This section tells
you how it is made, how its installer works and how both are tested. The
user's side of it is [INSTALL.md](../INSTALL.md) (`INSTALL.TXT` in the
kit). The folder `install/` holds:

| File | What |
| --- | --- |
| `W98SB.INF` | the Windows 98 setupx INF: right-click > Install, removal through Add/Remove Programs |
| `SBHTEST.BAT` | the kit's check (`TEST\SBHTEST.BAT`): SBTEST and SBTEST32 in all three modes, `BLASTER` from the environment or the INF's defaults |
| `DOS4GW.TXT` | the notice next to `DOS4GW.EXE` in the kit (`TEST\DOS4GW.TXT`) |
| `kit.sh` | builds the kit: `make kit` |

### The kit

`make kit` (after `make`) runs `kit.sh`. It makes `build/kit/W98SBKIT/`
with 8.3 names and CR LF text files, and `build/w98sb-<label>.zip` with
that folder. The folder is not called `W98SB`, because unzipped to `C:\`
it would be the installer's own target folder. `<label>` is
`W98SB_VERSION_STR` of `win98/include/version.h`, followed by
`$W98SB_BUILD` when set. The release workflow sets `-dev.<UTC
time>.g<commit>` for development builds. The label then shows in
`README.TXT`'s version line and in `VERSION.TXT`, while the binaries
keep the numeric version. What each file is for is in
[INSTALL.md](../INSTALL.md) "The files of the kit". Where they come
from:

| In the kit | From |
| --- | --- |
| `W98SB.VXD`, `W98SBH.EXE`, `W98SBUI.DLL` | `build/win98/` |
| `W98SB.INF`, `TEST\SBHTEST.BAT`, `TEST\DOS4GW.TXT` | `install/` |
| `README.TXT` | the root `README.md` down to its `<!-- kit-end` line (the user part) |
| `INSTALL.TXT`, `RELNOTES.TXT`, `SETTINGS.TXT`, `LICENSE.TXT` | `INSTALL.md`, `RELEASE-NOTES.md`, `docs/settings.md`, `LICENSE` |
| `NUKEDOPL.TXT` | a header written by `kit.sh` (what, which version, where the source is) and `win98/helper/nuked/LICENSE` |
| `SOXADPCM.TXT` | a header written by `kit.sh` (what, which version, the notices of the files in `win98/core/sox/` as they stand there, where the source is) and `win98/core/sox/LICENSE` |
| `VERSION.TXT` | written by `kit.sh`: the label, the commit, the binaries' sha256 |
| `TEST\SBTEST.EXE`, `SBTEST32.EXE`, `DOS4GW.EXE`, `FMTEST.EXE` | `build/dos/sbtest/`, `build/dos/fmtest/` |

The zip's entries are sorted and carry the commit's time, so the same
commit gives the same zip.

### The LGPL parts of the kit

Two binaries of the kit contain code under the GNU LGPL 2.1 or later,
linked statically: `W98SBH.EXE` has Nuked OPL3 (`win98/helper/nuked/`)
and `W98SB.VXD` has SoX's ADPCM codec (`win98/core/sox/`). The LGPL's
section 6 lets such a binary go out under terms of our own, here the
MIT license, which allows changing it and taking it apart to debug the
change. In return it asks for the following, and this is how the kit
and the release answer:

| The LGPL asks for | Where it is |
| --- | --- |
| a notice with each copy that the library is used and that the LGPL covers it and its use | `NUKEDOPL.TXT` and `SOXADPCM.TXT` in the kit, and `README.TXT` "Licenses" |
| a copy of the license | at the end of each of the two files |
| the library's copyright notices | in the two files. `kit.sh` takes them from the source files, so they are never typed by hand |
| the library's source with the changes that were made, and the rest of the binary in a form that lets you link it again with a changed library (section 6a), offered from the same place as the binary (section 6d) | `w98sb-<label>-source.tar.gz` next to the kit on the release page: the whole repository at the kit's commit, with the Makefile and the build container. The compilers are free (Open Watcom V2, MinGW-w64) |
| changed files that say so, and when (section 2) | the files in `win98/core/sox/` say it at their top and mark each change, and the README there lists the changes. Nuked OPL3's files are unchanged |

None of the programs shows a copyright notice while it runs, so the
rule about such notices has nothing to act on. The release workflow
publishes the kit and the source archive together. **If you pass a kit
on some other way, pass the source archive of the same build on with
it.**

`TEST\SBTEST.EXE` and `SBTEST32.EXE` hold ADPCM data that a host program
made with the decoder at build time. They hold no part of the decoder
itself, so the LGPL does not reach them.

### The INF

`W98SB.INF` is a Windows 95-style INF (`Signature="$CHICAGO$"`) for
Windows 98's setupx. Right-click > Install runs its `[DefaultInstall]`
(the shell's command line: `rundll.exe setupx.dll,InstallHinfSection
DefaultInstall 132 <file>`). The Add/Remove Programs entry runs
`RunDll setupx.dll,InstallHinfSection W98SB.Remove 4 W98SB.INF` on the
copy in `WINDOWS\INF`.

| Section | Install | Removal |
| --- | --- | --- |
| files | `W98SB.VXD`, `W98SBH.EXE`, `W98SBUI.DLL` to `C:\W98SB` (LDID 30, the boot drive's root, plus `W98SB`), the INF to `WINDOWS\INF` (LDID 17) | `DelFiles` of `W98SB.VXD`, `W98SBUI.DLL`, the INF, `W98SBH.LOG` and `AUTOEXEC.OLD`, and `NUL=C:\W98SB\W98SBH.EXE` in `WININIT.INI`'s `[rename]` for the helper, which is running and which the removal still needs |
| `SYSTEM.INI` | `[W98SB]` with `Port`, `Irq`, `Dma`, `HDma`, `Mpu`, each at its default unless the key is there, `IrqMode` removed (W98SB 0.5.0 wrote it, nothing reads it now), and 0.5.0's `device=C:\W98SB\W98SB.VXD` removed (exact match only) | the `[W98SB]` keys `Port`, `Irq`, `Dma`, `HDma`, `Mpu`, `Verbose`, `Prof`, `Clock` and `WinFM`, the keys only earlier versions read (`IrqMode`, `EvFlags`, `EvBoost`, `PmWait`), and that device line |
| registry | `Services\VxD\W98SB` (`StaticVxD` = `C:\W98SB\W98SB.VXD`, `Start` = 00, `Enum` = `Root\W98SB\0000`), the Device Manager entry `Enum\Root\W98SB\0000` (class `MEDIA`, hardware ID `W98SB_SB16`, no `LogConfig`) with its driver key `Services\Class\MEDIA\W98SB` (`DevLoader` = `*CONFIGMG`, `EnumPropPages` = `C:\W98SB\W98SBUI.DLL,EnumPropPages` for the Settings page), `Software\W98SB` with `Preset` = `2`, `Compatible` = `0`, `TimerFix` = `1`, `WinFM` = `0` and `VolumeBoost` = `0` (flag 2: an existing value stays), the `Run` value `W98SBH`, the `Uninstall\W98SB` key (`DisplayName`, `UninstallString`) | all of them (`Software\W98SB` with the helper's status in it), and `Config\0001\Enum\ROOT\W98SB` (Device Manager's Disable) |
| `AUTOEXEC.BAT` | no `UpdateAutoBat`. The `RunOnce` value `W98SBBlaster` = `C:\W98SB\W98SBH.EXE /BLASTER`, which setupx runs when the installation is done, or Windows at its next start (below): one `SET BLASTER` line for `[W98SB]` (design.md section 6) | the `RunOnce` value `C:\W98SB\W98SBH.EXE /NOBLASTER`: W98SB's lines out, other `SET BLASTER` lines kept |

Why `C:\W98SB` and not `WINDOWS\SYSTEM`, where `StaticVxD=w98sb.vxd`
would need no path? One folder holds the driver, the helper and its log,
and the install document, the Run entry and the log can name it plainly.
setupx expands `%30%` to `C:\` and writes `C:\W98SB\W98SB.VXD`.

Why the registry and not `device=` in SYSTEM.INI? It is
where Windows 98 lists its own static VxDs, and the INF's `AddReg` and
`DelReg` write and remove it as a whole, with no line matching.

Here is what setupx does with these entries, measured with
`insttest.sh` in the test VM:

- `UpdateInis` has no entry that adds a key only when it is missing: a
  plain add and an add with flag 2 overwrite an existing value, and
  flag 3 adds a second line. But flag 2 with an old and a new entry
  renames a key and keeps its value: `"Old=*","New=5",2` turns
  `Old=7` into `New=7` (the `5` is not used), removes a line `New=...`
  that was there before, and does nothing without a line `Old=...`.
  That makes "add when missing" out of three entries per key, which
  the INF uses: `,"IrqNew=5"` puts the default in under another name,
  `"Irq=*","IrqNew=5",2` gives that name to an existing `Irq` with its
  value, and `"IrqNew=*","Irq=5",2` gives the name back. A missing
  `Irq` ends as `Irq=5`, `Irq=7` stays `Irq=7`, and installing twice
  leaves one line. The lines move to the section's end. With the same
  key as old and new (`"Irq=*","Irq=5",2`) an existing value is kept
  and a missing one is not added. The old device line is deleted only
  on an exact match (flag 1, because flag 0 would delete every
  `device=` line). A `SYSTEM.INI` whose last line has no line end gets
  that line moved into the section setupx appends (`w98vm.py` ends the
  file with a line end).
- `UpdateAutoBat`: `CmdAdd` appends its line every time, also when
  the same line is there. `CmdDelete=NAME` deletes every line whose
  command is the program NAME, with or without a path, an extension
  and a `CALL` before it, in any case of letters: `CmdDelete=FOO`
  takes out `call c:\tools\foo.bat` and leaves a `REM` line and an
  `IF EXIST ... CALL ...` line with that name alone. It is applied
  before `CmdAdd` of the same section, so the two together leave one
  line, at the end. Programs only: `CmdDelete=BLASTER` deletes no `SET
  BLASTER` line, and `CmdDelete=SET` deletes every `SET` line whatever
  follows the name, and `CmdDelete=IF` every `IF` line. `UnSet` is
  applied after `CmdAdd` of the same section, so `UnSet` and a `CmdAdd`
  of a `SET` line together leave a `REM` line. `UnSet=BLASTER` turns
  every `SET BLASTER=...` line into `REM - By Windows Setup - SET
  BLASTER=...`, another sound card's too, and leaves a line that starts
  with `IF` alone. A quoted `%30%` in `CmdAdd` becomes `C:\`. So an INF
  cannot keep one `SET BLASTER` line up to date, and its removal cannot
  tell W98SB's line from another card's. The INF leaves `AUTOEXEC.BAT`
  to the helper.
- A program at install time: setupx executes the values of
  `HKLM\Software\Microsoft\Windows\CurrentVersion\RunOnce` (and of
  `RunOnce\Setup`) when `InstallHinfSection` has done the section's
  entries, before any restart, and deletes them. It starts them and
  returns without waiting for them to end. That holds for flag
  128, for flag 132 and for a removal section run with flag 4. An
  `AddReg` entry there is the INF's way to run a program, after its
  `CopyFiles`. Values under `RunServicesOnce` and `RunOnceEx` are not
  run then. The removal's `DelFiles` comes before, so the removal
  leaves `W98SBH.EXE` to `WININIT.INI` alone.
- An update over a running helper is the exception. The helper's file is
  in use, so `CopyFiles` puts the new one beside it as `W98SBH.001` and
  a line into `WININIT.INI`'s `[rename]` that swaps them at the next
  start. The `RunOnce` value is then not run: it is still in the
  registry five seconds after the installer has returned (the VM, with a
  helper file that differs from the running one, and a real PC). It runs
  when Windows starts again, and then `AUTOEXEC.BAT` has its one right
  line (a real PC). Installed again over a running helper of the same
  build, the value runs at once (the VM).
- `CopyFiles` with flag 16 leaves a file that is there as it is and
  copies a missing one. Without it a file is overwritten, a newer one
  too.
- `DelFiles` skips a file in use (the running helper) without a word.
  That is what the `WININIT.INI` entry is for: it deletes the file at
  the next start.
- Neither the install (flag 132) nor the removal (flag 4) asks for a
  restart, and a `Reboot` line in the install section changes nothing.
  So the install document tells the user to restart.
- `REGEDIT /E` of the keys shows `"W98SBH"="C:\\W98SB\\W98SBH.EXE /LOG
  C:\\W98SB\\W98SBH.LOG"` and the uninstall entry as written.
- `AddReg` with flag 2 keeps a value that is there: `Preset` set to
  `3`, `Compatible` set to `1`, `TimerFix` set to `0`, `WinFM` set to
  `1` and `VolumeBoost` set to `12` are still that after the INF is
  installed again. Without the values the INF writes `2`, `0`, `1`, `0`
  and `0`.
- `EnumPropPages` with a path works: Device Manager loads
  `C:\W98SB\W98SBUI.DLL` from there.

### Testing the installer

`tools/qemu/insttest.sh` (after `make kit`) installs the kit's INF in the
test VM, uses what it installed and removes it again
([testing.md](testing.md) "The installer in the test VM").

## The build scripts

| Script in `tools/` | What it does |
| --- | --- |
| `lefix.py FILE.vxd` | the LE fix wlink's VxD output needs (every object executable, base 0) |
| `w4le.py VMM32.VXD NAME OUT.bin` | one of Windows' own VxDs out of `VMM32.VXD`, unpacked and laid out flat for a disassembler ([design.md](design.md) section 15 was written with it) |
| `check_version.py [ROOT]` | checks that the INF and the user documents name `win98/include/version.h`'s version (`make test`) |
| `build_all.sh` | make, make test, make kit |
| `docker-build.sh [COMMAND]` | builds the image of `docker/Dockerfile` and runs `build_all.sh` (or COMMAND) in it as the caller |
| `package_release.sh LABEL` | puts the release's kit into `dist/w98sb-LABEL.zip` (release workflow) |
| `source_archive.sh LABEL` | makes `dist/w98sb-LABEL-source.tar.gz` by `git archive` (release workflow) |
