# Open points

Things we know about but haven't solved yet. If you'd like to help,
start here: each entry says what happens, what we already know, and what
would settle it. Limits we chose on purpose, such as no recording, no
ADPCM and one emulated card for all DOS boxes, are in the root
`README.md` under "Known limits" and in [design.md](design.md) section 1
instead.

When you settle a point, move its fact into the reference document the
entry names, with how it was measured, and delete the entry here, all in
the same commit. If it led to a decision that matters later, give it a
row in [design.md](design.md) section 10 as well.

## Emulation

- **The DMA flip-flop** is tracked by a heuristic ([design.md](design.md)
  section 4). A program that reads a single byte of a channel's address
  or count, or relies on the flip-flop across channels, gets the bytes
  swapped until the next mask or mode write. We have seen none so far.
  A game that does it, or a way to see VDMAD's flip-flop, would settle
  it.
- **Recording, ADPCM, DSP E2h, MPU-401 interrupts** are not emulated
  ([design.md](design.md) section 1). This becomes work when someone
  finds a game that needs one of them ([compat.md](compat.md)).

## Interrupt and timing

- **Why VPICD's delivery waits about one block period.** With
  `IrqMode` 1 the game's handler starts 11.6 ms after the request on
  average (Duke Nukem 3D at 22 kHz, 85 interrupts per second, on a real
  PC, profiling counters). With `Simulate_Int` alone it is 0.05 ms. We
  suspect the DOS VM's next time slice. The sound is not affected. A
  measurement of where the time goes (VPICD's procedures, the scheduler)
  would settle it.
- **VMM time-outs held up.** The 1 ms time-out came up to 208 ms late in
  one long Duke Nukem 3D session on a real PC (10 to 53 ms in others).
  A `Set_Async_Time_Out` beside it would tell blocked event dispatch from
  a blocked IRQ 0 (CLI or SMI). That measurement would settle it.
- **A DOS file write during a transfer** stalled SBTEST's main loop for
  about 3 s in the VM while its interrupt handler and the transfer kept
  time. Real-mode `SBTEST /A8` with redirected output then counts 21 to
  31 interrupts instead of 12. The DOS/4GW build and `/A16` do not show
  it. We do not know whether the 1 ms timer period, the trap load or the
  VM's disk slows Windows' file path. The same run on a real PC would
  tell, followed by a profile if it shows there.
- **Mode 2, the experiment (`IrqMode=2`), is not as solid as mode 1.**
  It is no longer used unless asked for (design.md section 10). On the
  real PC Doom still crackles lightly in it, and Doom II under FastDoom
  crashed with loud, high-pitched noise (no log: the PC had to be
  restarted). Duke Nukem 3D's DOS box ended with "illegal operation" in
  mode 2 in 1 of 9 VM runs on IRQ 5 and 4 of 6 on IRQ 7. Since a DOS/4GW game's interrupt waits for
  protected mode (design.md section 5), 0 of 3 runs on IRQ 7 crashed,
  against 1 of 3 without it: too few runs to call it solved. Once, Doom
  stopped with a general protection fault in DMX's start-up on IRQ 7 with
  `IrqMode=2` and a build that held interrupts back without
  `PEF_Wait_In_PM` (not seen in 3 later runs, nor without the change).
  `PEF_Wait_In_PM` = 80h is not from a source we have, but the counters
  confirm it in the VM and on the real PC, the event checks the mode
  itself anyway, and `PmWait=0` switches it off. Mode 2 also ignores the
  game's mask for the IRQ and never shows it in service in the virtual
  PIC, so Doom and Comanche 3 ignore its interrupts on IRQ 7 (design.md
  section 5). Only VPICD keeps that state, for the IRQ's owner. A way to show the
  interrupt in service while another driver owns the IRQ is not known.
  Whether Comanche 3 plays in mode 2 on another IRQ is untested.
- **The light crackle left in Doom in mode 2.** Since the interrupt
  waits for protected mode, the real PC shows 0 deliveries in V86 mode
  and 18 acknowledgements 12 ms or more late in a session of Comanche 3
  and Doom (185 before, design.md section 9). Which of those 18 Doom
  hears, and why they are late, is open. A long DOS call (a level load)
  still holds the interrupt back, where VPICD would switch to protected
  mode at once.
- **A DOS box killed while it plays, then a new one.** In the VM, 2 of 12
  runs (Duke Nukem 3D killed after 90 s, then SBTEST in a new box) hung:
  SBTEST wrote no result and Windows did not shut down. One of the two
  was in mode 1, so it is not mode 2's doing. The logs of both were
  overwritten. A run that keeps its logs would show where it stops.

## Helper

- **SBTEST32 /A16 can hang while the helper records a WAV file.** In the
  VM, `HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV' tools/qemu/vmtest.sh
  helper` hung in 1 of 4 runs. The last program of the suite, SBTEST32
  /A16 (DOS/4GW, 16-bit stereo 44.1 kHz on DMA 5), had started its
  transfer (the VxD's log) and did not return. The run timed out with an
  empty MIX.WAV. The other three runs passed in 63 to 97 s, and the suite
  without the helper passes. It may be related to the stall of a DOS
  program while files are written (the entry above). We have not seen it
  on a real PC, where the helper runs without `/WAV`. The cause would
  settle it, and the VxD's `Verbose=2` log of a hanging run is the place
  to look.
- **System VM starvation.** Under a full-screen game the helper's loop
  runs within 10 ms in 97 to 99 % of its rounds, with a few pauses of 80
  to 250 ms (on a real PC). If that ever turns out to be too little, the
  VxD could boost the System VM when the ring fills
  (`Adjust_Exec_Priority`, or a Win32 event set through VWIN32). It
  takes a game that drops sound because of it, and then that change.
- **Sound skipped after long pauses.** A pause of the helper longer than
  its waveOut queue now costs that much sound, skipped or drained 2 %
  faster, instead of a lasting delay (design.md section 4). In the VM
  Duke Nukem 3D's level loads hold the helper off for up to 1.4 s. The
  boost above would shorten such gaps. The helper's `/LOG` shows how often
  it caught up and by how much, and a real PC's numbers would tell
  whether it matters there.
- **Frame pacing in mode 1 on a real PC.** On a real PC (Core i3, a PCI
  sound card, `Irq=7`) Duke Nukem 3D stuttered visibly in mode 1 and ran
  more evenly in mode 2 as it was in 0.5.0. Our suspects: VPICD's delivery waits about one
  block for the DOS VM's next time slice (above), the helper's 5 ms loop
  and Nuked OPL3 taking time slices from the game (Windows' default
  `MinTimeSlice` is 20 ms), and the game's PIF (idle sensitivity). Frame
  intervals from the capture card and the helper's loop gaps in both
  modes, then with a smaller `MinTimeSlice` and a low idle sensitivity,
  would tell which.

## Installer

- **An installation over an earlier one** sets the `[W98SB]` keys back to
  their defaults and adds another `SET BLASTER` line to `C:\AUTOEXEC.BAT`.
  setupx applies `UnSet` after `CmdAdd`, so the INF cannot remove the
  earlier line first ([build.md](build.md) "The installer and the kit").
  setupx has no "add only if missing" for INI entries either (measured
  in the VM: a plain add and flag 2 overwrite an existing value, flag 3
  adds a second line, the old entry `"Key=*"` with flag 2 keeps an
  existing value but adds no missing one). The plan for a next version:
  the INF writes no `[W98SB]` keys at all (the driver has the same
  defaults built in), and W98SB puts `BLASTER` into the environment the
  DOS boxes inherit, built from its own settings, so the INF no longer
  touches `C:\AUTOEXEC.BAT` and `BLASTER` always matches `[W98SB]`.
- **W98SB loaded by its Device Manager entry.** Today the entry only
  switches the static VxD off at the next start. Loaded by the entry, the
  way a sound card's VxD is loaded (`DevLoader`), W98SB could be switched
  on and off without a restart and keep its settings there. That needs
  three things: the settings from the registry (`Get_Profile_*` works
  only during initialisation), another moment than `Init_Complete` to
  take over VDMAD's DMA ports (a VxD loaded later probably never gets
  it), and undoing every hook, trap and time-out when Windows unloads it.
- **More than one hardware profile.** The VxD checks the profile named by
  `IDConfigDB`'s `CurrentConfig`, and the removal deletes Device
  Manager's setting in profile `0001` only. Untested with several
  profiles.
- **The restart prompt.** The INF's `Reboot` line does not make setupx
  ask for a restart, neither from right-click > Install's command line
  (flag 132) nor in the removal (flag 4). For now the install document
  tells the user to restart. This is settled when someone finds a way to
  make setupx ask and it passes `tools/qemu/insttest.sh`.

## Compatibility

- **FastDoom 0.8 crashes with FM music** (Adlib or Sound Blaster), a
  stack fault in its timer interrupt ([compat.md](compat.md), below the
  games table). To try: a newer FastDoom in the VM, then whether the
  VxD can answer OPL status reads more cheaply. Each read now traps.
- **Windows 95 and Windows 98 first edition** are untested. Only Windows
  98 SE has run W98SB. The SBTEST suite and a game on each would settle
  it.
- **Other sound cards.** On real hardware only one PCI sound card has
  played W98SB's sound. In the VM there is no sound driver, or Windows'
  own SB16 driver. Drivers that play from a large DMA buffer need a
  longer queue (`/Q`). Reports from other PCs would settle it, each
  written into [compat.md](compat.md).
- **Several DOS boxes playing at once** share the one emulated card. It
  belongs to the box that last touched its ports ([design.md](design.md)
  section 2). Changing that is not planned. It would take a card per DOS
  VM.
