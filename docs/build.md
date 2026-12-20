# Building W98SB

Here is how you build W98SB from source on Linux: what you need, what
each make target gives you, why the build flags are what they are, where
the version lives, the build container, how CI and releases build it,
and how the installer and the kit are put together. The tests have
their own page, [testing.md](testing.md).

Contents: Requirements, Targets, Flags and why, The version, The build
container, Continuous integration, Releases, The installer and the kit,
The build scripts.

## Requirements

Any x86-64 Linux with:

| What | For | Where it comes from |
| --- | --- | --- |
| GNU make, gcc, python3 | everything: the host tests, `tools/lefix.py`, `tools/check_version.py` | the distribution |
| Open Watcom V2 (`wcc386`, `wlink`, `wcl`, `wcl386`) in `/opt/watcom` or `$WATCOM` | `W98SB.VXD`, `IRQHOG.VXD`, the DOS test programs. `DOS4GW.EXE` is copied from its `binw/` | the `ow-snapshot.tar.xz` of a release on github.com/open-watcom/open-watcom-v2 |
| MinGW-w64, 32-bit (`i686-w64-mingw32-gcc`, `MINGW=` overrides) | `W98SBH.EXE`, `W98RUN.EXE` | the distribution (`gcc-mingw-w64-i686`) |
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
| `build/win98/W98SB.VXD` | the driver: `win98/vxd/` and `win98/core/sbcore.c` | `wcc386`, `wlink system win_vxd`, `tools/lefix.py` |
| `build/win98/W98SBH.EXE` | the helper, Nuked OPL3 linked in | MinGW, no C run-time |
| `build/win98/W98RUN.EXE` | the test VM's runner | MinGW, no C run-time |
| `build/win98/IRQHOG.VXD` | a test double that owns an IRQ | as `W98SB.VXD` |
| `build/dos/sbtest/` | `SBTEST.EXE`, `SBTEST32.EXE` with `DOS4GW.EXE` | `tools/dos/sbtest/build.sh` (Open Watcom) |
| `build/dos/fmtest/FMTEST.EXE` | the OPL and MPU-401 test | `tools/dos/fmtest/build.sh` (Open Watcom) |

For a given Open Watcom and MinGW build the output is reproducible.

`make test` builds and runs `win98/tests/test_sbcore.c` against
`win98/core/sbcore.c` and `win98/tests/test_latency.c` against
`win98/helper/latency.h` with the host's gcc (no Windows, no VM), then
`tools/check_version.py` ("The version" below).

`make kit` runs `install/kit.sh`, which gathers the kit for users:
`build/kit/W98SBKIT/` (8.3 names, CR LF text files) and
`build/w98sb-<label>.zip`. What is in it and where each file comes from
is under "The installer and the kit" below. `<label>` is the version,
followed by `$W98SB_BUILD` when that is set (development builds,
"Releases" below).

`make clean` removes `build/win98/`, the DOS programs and the kit. The
test VM's images and `tmp/` stay.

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
  Open Watcom's DOS C library, carry the same notice from
  `tools/dos/ownotice.h`.
- VMM services are called through `#pragma aux` with the bytes of
  `int 20h; dw service; dw device` (`win98/vxd/vmm.h`), the C-convention
  services through naked jumps (bit 15 of the service number).
- The SB core (`win98/core/sbcore.c`) is in the C99 subset both GCC and
  Open Watcom compile: no VLAs, no compound literals. The host tests
  build the same file with GCC.

**The helper and the runner (MinGW-w64)**

- No C run-time: `-nostartfiles -nodefaultlibs`, entry `_start@0`, only
  `kernel32`, `user32`, `winmm` and `libgcc` (64-bit division). `memset`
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

**The DOS programs (Open Watcom)**

- `SBTEST` and `FMTEST` are 16-bit DOS programs (`wcl -bt=dos`).
  `SBTEST32` is a DOS/4GW program (`wcl386 -l=dos4g`) that needs
  `DOS4GW.EXE` (Open Watcom's `binw/dos4gw.exe`, DOS/4GW 1.97) beside it.
- DOS/4GW programs in a Windows 98 DOS box on a PC with much RAM stop with
  "DOS/16M error: [6]" unless the box's DPMI memory is set
  ([compat.md](compat.md) "DOS/4GW and much memory").

## The version

The release version is kept in one place, `win98/include/version.h`:
`W98SB_VERSION_MAJOR`, `_MINOR`, `_PATCH` and `W98SB_VERSION_STR`
("0.6.0"). The VxD's DDB takes the major and minor version from it, the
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
| `W98SB.VXD`, `W98SBH.EXE` | `build/win98/` |
| `W98SB.INF`, `TEST\SBHTEST.BAT`, `TEST\DOS4GW.TXT` | `install/` |
| `README.TXT` | the root `README.md` down to its `<!-- kit-end` line (the user part) |
| `INSTALL.TXT`, `RELNOTES.TXT`, `LICENSE.TXT` | `INSTALL.md`, `RELEASE-NOTES.md`, `LICENSE` |
| `NUKEDOPL.TXT` | a header written by `kit.sh` (what, which version, where the source is) and `win98/helper/nuked/LICENSE` |
| `VERSION.TXT` | written by `kit.sh`: the label, the commit, the binaries' sha256 |
| `TEST\SBTEST.EXE`, `SBTEST32.EXE`, `DOS4GW.EXE`, `FMTEST.EXE` | `build/dos/sbtest/`, `build/dos/fmtest/` |

The zip's entries are sorted and carry the commit's time, so the same
commit gives the same zip.

### The INF

`W98SB.INF` is a Windows 95-style INF (`Signature="$CHICAGO$"`) for
Windows 98's setupx. Right-click > Install runs its `[DefaultInstall]`
(the shell's command line: `rundll.exe setupx.dll,InstallHinfSection
DefaultInstall 132 <file>`). The Add/Remove Programs entry runs
`RunDll setupx.dll,InstallHinfSection W98SB.Remove 4 W98SB.INF` on the
copy in `WINDOWS\INF`.

| Section | Install | Removal |
| --- | --- | --- |
| files | `W98SB.VXD`, `W98SBH.EXE` to `C:\W98SB` (LDID 30, the boot drive's root, plus `W98SB`), the INF to `WINDOWS\INF` (LDID 17) | `DelFiles` of the three and of `W98SBH.LOG`, and `NUL=C:\W98SB\W98SBH.EXE` in `WININIT.INI`'s `[rename]` for the running helper |
| `SYSTEM.INI` | `[W98SB]` with `Port`, `Irq`, `Dma`, `HDma`, `Mpu` at their defaults, `IrqMode` removed (its default is 0), and 0.5.0's `device=C:\W98SB\W98SB.VXD` removed (exact match only) | the `[W98SB]` keys `Port`, `Irq`, `Dma`, `HDma`, `Mpu`, `IrqMode`, `Verbose`, `Prof`, `EvFlags`, `EvBoost` and `PmWait`, and that device line |
| registry | `Services\VxD\W98SB` (`StaticVxD` = `C:\W98SB\W98SB.VXD`, `Start` = 00, `Enum` = `Root\W98SB\0000`), the Device Manager entry `Enum\Root\W98SB\0000` (class `MEDIA`, hardware ID `W98SB_SB16`, no `LogConfig`) with its driver key `Services\Class\MEDIA\W98SB` (`DevLoader` = `*CONFIGMG`), the `Run` value `W98SBH`, the `Uninstall\W98SB` key (`DisplayName`, `UninstallString`) | all of them, and `Config\0001\Enum\ROOT\W98SB` (Device Manager's Disable) |
| `AUTOEXEC.BAT` | `CmdAdd`: `SET BLASTER=A220 I5 D1 H5 P330 T6` | `UnSet=BLASTER` |

Why `C:\W98SB` and not `WINDOWS\SYSTEM`, where `StaticVxD=w98sb.vxd`
would need no path? One folder holds the driver, the helper and its log,
and the install document, the Run entry and the log can name it plainly.
setupx expands `%30%` to `C:\` and writes `C:\W98SB\W98SB.VXD`.

Why the registry and not `device=` in SYSTEM.INI, as up to 0.5.0? It is
where Windows 98 lists its own static VxDs, and the INF's `AddReg` and
`DelReg` write and remove it as a whole, with no line matching.

Here is what setupx does with these entries, measured with
`insttest.sh` in the test VM:

- `UpdateInis`: each `[W98SB]` key is first deleted by key (`"Port=*",`,
  flag 0), then added. So installing twice leaves each key once, at its
  default. The old device line is deleted only on an exact match (flag 1,
  because flag 0 would delete every `device=` line). A
  `SYSTEM.INI` whose last line has no line end gets that line moved into
  the section setupx appends (`w98vm.py` ends the file with a line end).
- `UpdateAutoBat`: `UnSet` is applied after `CmdAdd` in the same
  section, so an install cannot remove an earlier `SET BLASTER` line
  first (`UnSet` then `CmdAdd` turns the new line into a `REM` line).
  Every install appends one `SET BLASTER` line, and `UnSet` turns every
  one into `REM - By Windows Setup - SET BLASTER=...`.
- `DelFiles` skips a file in use (the running helper) without a word.
  That is what the `WININIT.INI` entry is for: it deletes the file at
  the next start.
- Neither the install (flag 132) nor the removal (flag 4) asks for a
  restart, and a `Reboot` line in the install section changes nothing.
  So the install document tells the user to restart.
- `REGEDIT /E` of the keys shows `"W98SBH"="C:\\W98SB\\W98SBH.EXE /Q 60
  /LOG C:\\W98SB\\W98SBH.LOG"` and the uninstall entry as written.

### Testing the installer

`tools/qemu/insttest.sh` (after `make kit`) installs the kit's INF in the
test VM and boots with what it installed: the kit's `SBHTEST.BAT` passes
with `BLASTER` from `AUTOEXEC.BAT`, and the helper starts from the Run
key. Then it removes W98SB with the Add/Remove Programs command line and
checks that everything is gone and Windows starts. The details are in
[testing.md](testing.md) "The installer in the test VM".

## The build scripts

| Script in `tools/` | What it does |
| --- | --- |
| `lefix.py FILE.vxd` | the LE fix wlink's VxD output needs (every object executable, base 0) |
| `check_version.py [ROOT]` | checks that the INF and the user documents name `win98/include/version.h`'s version (`make test`) |
| `build_all.sh` | make, make test, make kit |
| `docker-build.sh [COMMAND]` | builds the image of `docker/Dockerfile` and runs `build_all.sh` (or COMMAND) in it as the caller |
| `package_release.sh LABEL` | puts the release's kit into `dist/w98sb-LABEL.zip` (release workflow) |
| `source_archive.sh LABEL` | makes `dist/w98sb-LABEL-source.tar.gz` by `git archive` (release workflow) |
