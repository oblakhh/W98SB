# install/

The installer and the kit: what a user gets in `w98sb-<version>.zip`, and
how it is made and tested. It is for developers. The user's guide is
[GUIDE.md](GUIDE.md) (`GUIDE.TXT` in the kit).

| File | What |
| --- | --- |
| `W98SB.INF` | the Windows 98 setupx INF: right-click > Install, removal through Add/Remove Programs |
| `GUIDE.md` | the installation guide for users (`GUIDE.TXT`) |
| `SBHTEST.BAT` | the kit's check (`TEST\SBHTEST.BAT`): SBTEST and SBTEST32 in all three modes, `BLASTER` from the environment or the INF's defaults |
| `DOS4GW.TXT` | the notice next to `DOS4GW.EXE` in the kit (`TEST\DOS4GW.TXT`) |
| `kit.sh` | builds the kit: `make kit` |

## The kit

`make kit` (after `make`) runs `kit.sh`: `build/kit/W98SBKIT/` with 8.3
names and CR LF text files, and `build/w98sb-<label>.zip` with that
folder. The folder is not called `W98SB`: unzipped to `C:\` it would be
the installer's own target folder. `<label>` is `W98SB_VERSION_STR` of
`win98/include/version.h`, followed by `$W98SB_BUILD` when set. The
release workflow sets `-dev.<UTC time>.g<commit>` for development builds.
The label then shows in `README.TXT`'s version line and in `VERSION.TXT`,
while the binaries keep the numeric version. The files and what each is:
[GUIDE.md](GUIDE.md) section 9. Where they come from:

| In the kit | From |
| --- | --- |
| `W98SB.VXD`, `W98SBH.EXE` | `build/win98/` |
| `W98SB.INF`, `TEST\SBHTEST.BAT`, `TEST\DOS4GW.TXT` | this folder |
| `README.TXT` | the root `README.md` down to its `<!-- kit-end` line (the user part) |
| `GUIDE.TXT`, `RELNOTES.TXT`, `LICENSE.TXT` | `GUIDE.md`, `RELEASE-NOTES.md`, `LICENSE` |
| `NUKEDOPL.TXT` | a header written by `kit.sh` (what, which version, where the source is) and `win98/helper/nuked/LICENSE` |
| `VERSION.TXT` | written by `kit.sh`: the label, the commit, the binaries' sha256 |
| `TEST\SBTEST.EXE`, `SBTEST32.EXE`, `DOS4GW.EXE`, `FMTEST.EXE` | `build/dos/sbtest/`, `build/dos/fmtest/` |

The zip's entries are sorted and carry the commit's time, so the same
commit gives the same zip.

## The INF

`W98SB.INF` is a Windows 95-style INF (`Signature="$CHICAGO$"`) for
Windows 98's setupx. Right-click > Install runs its `[DefaultInstall]`
(the shell's command line: `rundll.exe setupx.dll,InstallHinfSection
DefaultInstall 132 <file>`). The Add/Remove Programs entry runs
`RunDll setupx.dll,InstallHinfSection W98SB.Remove 4 W98SB.INF` on the
copy in `WINDOWS\INF`.

| Section | Install | Removal |
| --- | --- | --- |
| files | `W98SB.VXD`, `W98SBH.EXE` to `C:\W98SB` (LDID 30, the boot drive's root, plus `W98SB`), the INF to `WINDOWS\INF` (LDID 17) | `DelFiles` of the three and of `W98SBH.LOG`, and `NUL=C:\W98SB\W98SBH.EXE` in `WININIT.INI`'s `[rename]` for the running helper |
| `SYSTEM.INI` | `device=C:\W98SB\W98SB.VXD` in `[386Enh]`, and `[W98SB]` with `Port`, `Irq`, `Dma`, `HDma`, `Mpu`, `IrqMode` at their defaults | the device line (exact match only) and every `[W98SB]` key the driver reads |
| registry | the `Run` value `W98SBH`, the `Uninstall\W98SB` key (`DisplayName`, `UninstallString`) | both |
| `AUTOEXEC.BAT` | `CmdAdd`: `SET BLASTER=A220 I5 D1 H5 P330 T6` | `UnSet=BLASTER` |

Why `C:\W98SB` and not `WINDOWS\SYSTEM` (where `device=w98sb.vxd` would
need no path): one folder holds the driver, the helper and its log, and
the guide, the Run entry and the log can name it plainly. setupx expands
`%30%` to `C:\` and writes `device=C:\W98SB\W98SB.VXD`.

What setupx does with these entries, measured with `insttest.sh` in the
test VM:

- `UpdateInis`: each `[W98SB]` key is first deleted by key (`"Port=*",`,
  flag 0), then added: installing twice leaves each key once, at its
  default. The device line is deleted only on an exact match (flag 1:
  flag 0 would delete every `device=` line) and added again. A
  `SYSTEM.INI` whose last line has no line end gets that line moved into
  the section setupx appends (`w98vm.py` ends the file with a line end).
- `UpdateAutoBat`: `UnSet` is applied after `CmdAdd` in the same
  section, so an install cannot remove an earlier `SET BLASTER` line
  first (`UnSet` then `CmdAdd` turns the new line into a `REM` line).
  Every install appends one `SET BLASTER` line, and `UnSet` turns every
  one into `REM - By Windows Setup - SET BLASTER=...`.
- `DelFiles` skips a file in use (the running helper) without a word.
  Hence the `WININIT.INI` entry, which deletes it at the next start.
- Neither the install (flag 132) nor the removal (flag 4) asks for a
  restart, and a `Reboot` line in the install section changes nothing.
  The guide tells the user to restart.
- `REGEDIT /E` of the keys shows `"W98SBH"="C:\\W98SB\\W98SBH.EXE /Q 60
  /LOG C:\\W98SB\\W98SBH.LOG"` and the uninstall entry as written.

## Testing

`tools/qemu/insttest.sh` (after `make kit`) installs the kit's INF in the
test VM, boots with what it installed (the kit's `SBHTEST.BAT` passes
with `BLASTER` from `AUTOEXEC.BAT`, the helper starts from the Run key),
removes it with the Add/Remove Programs command line and checks that
everything is gone and Windows starts: [docs/testing.md](../docs/testing.md)
"The installer in the test VM".
