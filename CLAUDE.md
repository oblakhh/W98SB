# W98SB: a Sound Blaster 16 for DOS games in Windows 98

The entry point for coding agents. `W98SB.VXD` (a static VxD),
`W98SBH.EXE` (its Win32 helper) and `W98SBUI.DLL` (its page in Device
Manager) give MS-DOS programs in Windows 98 DOS
boxes a Sound Blaster 16, OPL3 and MPU-401, played through Windows' own
sound output. Read `CONTRIBUTING.md` (the rules for code, tests,
documents and commits, which bind agents too), then `docs/design.md`
(the technical reference, code cites its section numbers) and
`docs/open-points.md` (what is open). The repository is the source of
truth for every document. Documents for people follow `CONTRIBUTING.md`
"How the documents sound": friendly, "you", reasons instead of rules.

## Build and test

    make            # W98SB.VXD, W98SBH.EXE, W98SBUI.DLL, W98RUN.EXE, IRQHOG.VXD, WINFM.EXE, the DOS test programs (SBTEST, FMTEST, TICKTEST)
    make test       # the SB core's host tests and tools/check_version.py
    make kit        # the user kit: build/kit/W98SBKIT/, build/w98sb-<version>.zip
    make clean
    tools/qemu/vmtest.sh sbtest      # the SBTEST suite in the Windows 98 test VM
    tools/qemu/insttest.sh           # the INF: install, use, remove (after make kit)

Native builds need gcc, make, python3, zip, git, Open Watcom V2 in
`/opt/watcom` (or `WATCOM=`) and `i686-w64-mingw32-gcc`. The container
build is `tools/docker-build.sh` (`docs/build.md`). The VM tests need a
Windows 98 SE image of your own (`SBVM_DIR`, `SBVM_BASE`,
`docs/testing.md` "The test bed"). `make test` before every commit, the
VM's SBTEST suite and `insttest.sh` before a release. Machine access
details, where present, are in `CLAUDE.local.md` (not in the repository).

## Rules for agents

1. Downloads are untrusted: each into its own folder under `tmp/dl/`,
   never run on the build host.
2. QEMU runs are niced.
3. Never rewrite a batch file that DOS is executing. DOS reads on at the
   old offset, so a batch file called from `AUTOEXEC.BAT` must not
   replace `AUTOEXEC.BAT`.

Everything else is in `CONTRIBUTING.md`.
