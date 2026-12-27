# win98/devmgr/

`W98SBUI.DLL` is the page "Settings" on W98SB's entry in Device Manager.
It shows whether the driver and the helper run, which way digital sound
and FM go and why, and it sets the delay as one of three presets, the
compatible path, the timer fix, the OPL3 chip for Windows games and the
volume boost.
Windows 98's Device Manager takes pages from 16-bit DLLs, so this is
one: Device Manager loads it by the `EnumPropPages` value the INF
writes and calls its `EnumPropPages`. How it works, where the status
comes from and how a new preset reaches the helper is in
[docs/design.md](../../docs/design.md) section 13, the interface facts
and their sources in section 3 "Device Manager's pages".

| File | What |
| --- | --- |
| `w98sbui.c` | the DLL: `EnumPropPages`, the page's dialog procedure, the status lines placed by their texts, the registry, the helper's restart, the export |
| `w98sbui.rc` | the page's dialog (its caption is the tab's name) |
| `w98sbui.h` | the control numbers both use |
| `../include/w98sbcfg.h` | what the page shares with the helper: the registry names, the hidden window's class and message, the presets |

## Build

`make` builds `build/win98/W98SBUI.DLL` with Open Watcom's 16-bit
compiler `wcc`, the resource compiler `wrc` and `wlink system
windows_dll`. Windows' functions that Open Watcom's libraries do not
know (COMMCTRL's `CreatePropertySheetPage`, the 16-bit KERNEL's
registry functions) are imported by ordinal in the link file the
`Makefile` writes. The reasons for the flags are in
[docs/build.md](../../docs/build.md) "Flags and why".

## Use and test

The INF copies the DLL to `C:\W98SB` and names it in the entry's driver
key. To see the page: Control Panel > System > Device Manager > Sound,
video and game controllers > Sound Blaster 16 Emulation (W98SB) >
Properties > Settings. `tools/qemu/insttest.sh` checks the file, the
registry values and that a helper started with `/RESTART` takes a new
preset. The page itself is driven by hand in the test VM
([docs/testing.md](../../docs/testing.md) "The page in Device Manager").
