# Contributing

Thanks for wanting to help! This page tells you what the code relies
on, what to test before a change goes in, how we write the documents,
and what we keep out of the repository. It applies to everyone the same
way, people and coding agents alike.

## What the code relies on

1. **The emulation's timing does not depend on the helper.** The DMA
   position and the block-end interrupts follow the card's clock only
   (the CPU's time stamp counter, [docs/design.md](docs/design.md)
   section 15). The helper may lag, stop or be absent,
   and the game does not notice ([docs/design.md](docs/design.md)
   section 4). A change that makes the game wait for the helper breaks
   games.
2. **`win98/core/` is portable C.** Both GCC (the host tests) and Open
   Watcom (the VxD) compile it, so it stays in the C99 subset without
   VLAs and compound literals ([docs/build.md](docs/build.md) "Flags and
   why"). OS-specific code lives in `win98/vxd/`, `win98/helper/` and
   `win98/w98run/`.
3. **`win98/include/w98sb.h` is an interface** between the VxD and the
   helper. If you change the shared memory in an incompatible way, bump
   `W98SB_VERSION`, or an old helper will misread a new driver. The
   release version lives only in `win98/include/version.h`.
4. **Every Windows 98 interface fact has a source.** When you use a
   VMM, VPICD, VDMAD or VTD service, list its number and convention in
   [docs/design.md](docs/design.md) section 3 with where it comes from
   (Ralf Brown's Interrupt List, the DDK documentation, a header, or
   "seen in the VM"). When you measure behaviour in the VM or on a PC,
   write down how you measured it.

Style: C99, four spaces, short functions, comments that say why. The
existing files are the model. Shell scripts are POSIX `sh`. Python runs
with `python3 -I`. The VxD logs through `sbh_log()`, which goes to the
log ring the helper saves and, in the test VM, to QEMU's debug console.

## Tests before a change

- Run `make test` before every commit (the host tests and the version
  check). Warnings are errors in this build (`-wx -we`, `-Wall
  -Wextra`), so `make` stays warning-free, natively and in the build
  container.
- If you changed the VxD, the core or the helper, run the SBTEST suite
  in the test VM (`tools/qemu/vmtest.sh sbtest`) and the variant that
  exercises your change ([docs/testing.md](docs/testing.md)).
- If you changed the INF or the kit, run `make kit &&
  tools/qemu/insttest.sh`.
- Where a change can be heard, play games by ear on a real PC, and
  write the result into [docs/compat.md](docs/compat.md).

The VM tests need your own Windows 98 SE disk image. We cannot provide
one.

## Documentation

Update the docs in the same commit as the code. A newcomer with their
own machines should be able to follow them.

### How the documents sound

We want the docs to read as if a person explained things to you.

- **Talk to the reader.** Say "you", in short, plain sentences. Start
  each document with a friendly sentence or two about what the reader
  will find. A sentence about the document itself or its audience ("This
  document is for developers") can go.
- **Give the reason, not the rule.** Instead of "never" or "must", say
  what happens: "If you don't set `BLASTER`, FastDoom plays no effects."
  Keep a strong word only where it really is the clearest one.
- **One bold warning per section at most**, right where it applies.
- **Say what was tested** ("tested with ...") instead of making a
  blanket claim.
- **No semicolons in prose.** Code, INI and INF syntax and command lines
  keep theirs.
- **"License"** is our spelling. Third-party license texts stay exactly
  as they are.

### What goes where

- **Facts live once**, and everything else links to them. The
  emulation, Windows 98 internals, measurements and decisions are in
  `docs/design.md`. setupx and the kit are in `docs/build.md` "The
  installer and the kit", games in `docs/compat.md`, the build and its
  flags in `docs/build.md`, the tests in `docs/testing.md`, user
  settings and symptoms in the root `README.md`, the helper's options
  and the driver's diagnostic keys in `docs/settings.md`, install steps
  in `INSTALL.md`. Each code folder's `README.md` has its files and how
  to build, use and test them.
- **Present facts only.** Present tense, no development history, no
  dates, no session stories. A measured number says how it was measured.
  Generic text names no particular machine: "a real PC", "the VM".
- **Open items live only in [docs/open-points.md](docs/open-points.md)**,
  and only defects a user can meet, risks, and checks that are missing.
  Ideas and rare cases without a known game stay out. When you close one, move its fact to the reference document and delete
  the item, in the same commit.
- **Citations.** Code comments cite docs by path, section number and
  heading, so grep before you rename a file or a heading. The section
  numbers of `docs/design.md` are stable, and new sections are appended.
- **The user documents** (`README.md` down to its kit-end marker,
  `INSTALL.md`, `RELEASE-NOTES.md`, `docs/settings.md`) are what users
  read in the kit. Use plain words and Windows 98 paths there, and keep
  repository jargon below the marker.
- **Other projects are not discussed.** Third-party components keep
  their credits and license notices, and a source of an interface fact
  is named as the source.

## Commits

Keep commits small, one concern each, with the subject prefixed by the
area: `harness:` (the VxD, the core, the helper), `install:`, `tools:`,
`build:`, `ci:`, `docs:`. The message says what and why.

## What stays out of the repository

- Private matters go into the gitignored folder `private/`: notes about
  your own machines, access details, and reports about bugs found in
  other software, which are filed with its maintainers.
- Tracked files hold no IP addresses, host names, user names, local
  paths, keys or e-mail addresses.
- Scratch files such as test output, captures and one-off scripts go to
  `tmp/` (ignored), reusable tools into `tools/`. Nothing in the build
  needs `tmp/`.
- Treat downloads as untrusted. Each goes into its own new folder under
  `tmp/dl/`, and nothing downloaded is run on the build host.

## Licensing and provenance

W98SB is under the MIT license (`LICENSE`, Copyright (c) 2026 W98SB
contributors). Contributions are accepted under it. Third-party code
keeps its own license and notices and stays unmodified in its own folder:
Nuked OPL3 in `win98/helper/nuked/` (LGPL 2.1 or later, with its origin
and hashes in its README). SoX's ADPCM codec in `win98/core/sox/` (LGPL
2.1 or later) is the one exception to "unmodified": it is reduced to
what the driver needs, every change is marked in the file with its
date, and its README lists them. Headers that describe Windows 98 interfaces
are written from interface facts with their sources listed
([docs/design.md](docs/design.md) section 3). The repository holds no DDK
headers, no Microsoft or Creative sample code and no copied code of other
SB emulators (VSBHDA and DOSBox were read for behaviour only). Every
external binary in the kit is named with its license in the root
`README.md` "Licenses".
