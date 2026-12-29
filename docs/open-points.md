# Open points

Things we know about but haven't solved yet. If you'd like to help,
start here: each entry says what happens and what would settle it.
Limits we chose on purpose, such as no recording, no ADPCM and one
emulated card for all DOS boxes, are in the root `README.md` under
"Known limits" and in [design.md](design.md) section 1 instead.

When you settle a point, move its fact into the reference document the
entry names, with how it was measured, and delete the entry here, all in
the same commit. If it led to a decision that matters later, give it a
row in [design.md](design.md) section 10 as well.

## Emulation

- **The DMA flip-flop** is tracked by a heuristic ([design.md](design.md)
  section 4). A program that reads a single byte of a channel's address
  or count, or relies on the flip-flop across channels, gets the bytes
  swapped until the next mask or mode write. No such program is known.
  A game that does it, or a way to see VDMAD's flip-flop, would settle
  it.
- **Details read from games' drivers, each without a game that shows
  it.** Writes to mixer registers 80h and 81h are ignored. DSP command
  E2h takes its byte and writes nothing through DMA. A read of 2xCh
  never shows the DSP busy. Port 2A2h is not emulated. A single block
  ends a few instructions after its command only when it is shorter
  than 1 ms, and one driver's test block is 16 bytes at 2.5 ms. A game
  that needs one of them would say which to build.

## Interrupt and timing

- **A game's picture hangs briefly when the output runs dry.** With
  Epic Pinball on the compatible path and the choice Aggressive the
  table's scroll has short hangs on a real PC, and none with Balanced.
  In the helper's log the card running dry and helper rounds of more
  than 10 ms go together with the game's long intervals between port
  accesses ([design.md](design.md) section 14, "Is the program held
  up?"). What the helper or the sound card's driver does in those long
  rounds is not known. A profile of such a round would tell whether the
  work can be spread.
- **King's Quest VI's demo sometimes plays no speech.** About one start
  in ten, in the VM and on a real PC: the driver's one-byte test block
  plays and nothing after it, while the intro goes on with its texts. A
  port log (`Verbose=2`) of a silent run next to one of a good run
  would show where they part.
- **Several owed interrupts in a row.** A poll that finds two block
  ends delivers two interrupts, the second right after the first
  handler's IRET, and a program that reads the DMA address in its
  handler (the Apogee Sound System) reads the same position twice. A
  card would have raised one. Programs that count blocks want each.
  To find out: which games meet it, and whether one interrupt per poll
  would serve both kinds.
- **CPUs without an invariant time stamp counter** get VTD's clock for
  the card ([design.md](design.md) section 15), which loses time while
  a game keeps interrupts off for longer than its timer period. No such
  PC has run W98SB. A session there with the helper's `clock:` lines
  would tell, and `Clock=2` forces the counter for a comparison.
- **Suspend and resume.** The time stamp counter may stop or start from
  zero when a PC goes to sleep (APM). The card's clock then stands still
  or leaps once, and a transfer that was running would be cut. Not
  tested: a game played through a suspend would show it.
- **Other Windows versions.** Only Windows 98 SE has run W98SB. Windows
  95, Windows 98 first edition and Windows Me are untested: the SBTEST
  suite and a game on each would settle that. The timer fix is
  installed only where the VxD finds Windows 98's timer device as it
  knows it (VMM 4.10 and three marks of VTD, [design.md](design.md)
  section 15). Windows 98 first edition has the same version number and
  may pass that check with a VTD that differs. A look at each
  version's VTD would say whether the fix is right there or can be
  offered there.
- **The time of day in whole steps.** The helper sets Windows' time of
  day right by the timer fix's sum once a second has come together.
  After two and a half minutes of Epic Pinball on a real PC the clock
  is within a second. Whether `SetSystemTime` rounds each step (to the
  BIOS tick of 55 ms, or to the real-time clock's second) and so
  drifts one way over hours of play is not measured. An hour of Epic
  Pinball against a watch would tell.
- **A DOS program stalls in the VM while files are written.** A DOS
  file write during a transfer stalls SBTEST's main loop for about 3 s
  while its interrupt handler and the transfer keep time: real-mode
  `SBTEST /A8` with redirected output counts 21 to 31 interrupts
  instead of 12. The DOS/4GW build and `/A16` do not show it. And with
  the helper recording (`HELPER='/NODEV /WAV C:\SB\RES\MIX.WAV'
  tools/qemu/vmtest.sh helper`) `SBTEST32 /A16` starts its transfer and
  does not return in 1 of 4 runs. Neither is tried on a real PC, where
  nothing writes files while a game plays. `SBTEST /A8` with redirected
  output on a real PC would tell whether the VM or Windows' file path
  is the cause of the first, and the VxD's `Verbose=2` log of a hanging
  run is the place to look for the second.

## Helper

- **Other sound cards.** One card has played W98SB's sound on real
  hardware, an Audigy 2 ZS with 64 DirectSound hardware buffers
  ([design.md](design.md) section 11). Three things may differ on the
  direct path elsewhere. A driver may give no hardware buffer with
  `DSBCAPS_CTRLFREQUENCY` (the helper then makes a new buffer for each
  sample rate). A card may not play frames written between the play
  and the write cursor, and then the time-outs that come 5 to 10 ms
  late crackle until `/DL 10` is set. A driver may copy the buffer to
  the card in `Unlock`, and then nothing the VxD writes is heard. On
  the compatible path, drivers that play from a large DMA buffer need
  a longer queue (`/Q`). Reports from other PCs would settle it, each
  with the exported log and what was heard, written into
  [compat.md](compat.md).
- **The DirectSound buffer's memory once the helper or the buffer is
  gone.** When the helper is ended from outside, Windows closes its
  handle and the VxD lets go at that `DIOC_CLOSEHANDLE` without writing
  again. Whether DirectSound frees the buffer before or after that is
  not known, and until then the VxD's time-out may write. At
  `DSERR_BUFFERLOST` the helper tells the VxD to let go, and between
  the loss and the helper's next round (5 ms, longer when Windows holds
  the helper off) the VxD still writes. The pages are locked, so they
  are not given to anyone else, but what the driver does with them is
  its own business. The VM has only software buffers and loses none. A
  helper ended during a game on a real PC with a hardware buffer,
  several times, would show whether Windows stays up.
- **The start of a sound on the direct path.** DirectSound is closed
  30 s after the last digital sound. The next sound opens it again, and
  what the game plays until the buffer is attached goes through the
  helper's mix, where it comes about 15 ms later than the VxD's sound
  (75 ms through waveOut) and lies over what follows it. The same
  happens for one round of the helper's loop when a game changes its
  sample rate. How long the opening takes on a real PC and whether the
  doubled start is heard is not measured. If it is, the helper could
  keep the buffer (stopped) for longer.
- **Games without the volume boost.** The boost is off unless the user
  chooses it ([design.md](design.md) section 13). Every game played on
  a real PC so far was heard with 12 dB, so how each sounds without it
  is not written down yet: whether its own volume settings are enough,
  and where its effects stand next to General MIDI music (Duke Nukem
  3D's are far quieter). The page's steps of 6 and 12 dB, with the
  boost on FM and digital sound alike, are a first guess as well: Sam &
  Max Hit the Road's FM music is overdriven with 12 dB. Sessions with
  Off and +6 dB, written into [compat.md](compat.md), would settle
  both, and whether FM needs a smaller boost of its own.
- **The presets' values.** Balanced is measured on a real PC. Of
  Aggressive only the waveOut half is. Its 10 ms for FM through
  DirectSound and all of Relaxed are estimates ([design.md](design.md)
  section 13). FM through DirectSound with Balanced has 9 gaps in a
  Doom session, all where Windows holds the helper off for 40 ms and
  more (section 12), and whether a heavier game makes gaps that are
  heard in the music is not known. Sessions with each preset and the
  helper's log (the gaps it counts) would settle them.
- **FM music through a restart of the helper, by ear.** A new helper
  starts with the FM chip's registers as the game last wrote them
  ([design.md](design.md) section 12), without the key-on bits. The
  test program's notes come back right in the VM. No game has been
  heard through a restart on a real PC: whether the missing held notes
  are noticed, and whether a game's rhythm section (BDh) or 4-operator
  voices come back as they were. A game with FM music and a change on
  the Settings page while it plays would tell.

## FM for Windows programs

The check box "Emulate OPL3 chip for Windows games" ([design.md](design.md)
section 16) is off after the installation. This is what is not tried
yet:

- **One game on one PC.** Warpath 1.0 plays its FM effects on the test
  PC (Audigy 2 ZS, FM through a DirectSound hardware buffer) with
  "FM Synth" on and "WAV File" off. Both on at once is not tried.
- **A PC with a real OPL chip, and Windows' own FM MIDI drivers.** With
  the switch on, every access to 388h-38Bh from the System VM's ring 3
  goes to the emulated chip. A 16-bit FM MIDI driver that writes those
  ports then plays through the helper, and a real chip stays silent. A
  driver that writes them from ring 0 (a VxD or a WDM driver) is not
  trapped and still reaches the real chip, so Windows' MIDI music and a
  Windows program's own FM could end up in two different places. None
  of this is tried: no machine with an OPL chip or with such a driver
  has run the switch. A sound card with Windows' "FM Synthesis" MIDI
  device, a MIDI file and the switch on and off would show what each
  driver does.
- **Programs that test the chip first.** The System VM's status
  register and timers pass our own test program's chip test
  (`WINFM.EXE`), and no program from outside has used them. The FM
  package for Windows 3.x (`FM31.DRV` in place of
  `sound.drv`, with `PLAYER.EXE` for ROL songs) does the timer test,
  but it cannot show it: with `sound.drv=fm31.drv` in `SYSTEM.INI`
  `[boot]` Windows 98 SE stops at its start with "Windows protection
  error" in the VM, with the switch on, with it off and without
  W98SB.VXD. A Windows program that tests the chip and runs on
  Windows 98 is still to be found.
- **Other programs.** The AdLib Waveform Driver for Windows 3.1 plays
  digital sound through the chip with one register write per sample
  and brings a VxD of its own. Activision's Atari 2600 Action Pack is
  reported to write the FM ports for its "FM sound" setting. Neither
  is tried.
- **The Sound Blaster's own FM ports.** A Windows program that writes
  the chip at 2x8h or 2x0h instead of 388h is passed through, because
  those ports belong to the real card's Windows driver. No such
  program is known.
- **A Windows program and a DOS game at once.** They share the voices,
  and a DOS game that switches the chip to OPL3 mode leaves a Windows
  program's OPL2 voices without output ([design.md](design.md) section
  16). Whether the System VM should get a synthesizer of its own
  depends on whether anyone plays both at once.

## Installer

- **`BLASTER` follows a change of `[W98SB]` one restart late.** The
  helper writes its `SET BLASTER` line in `C:\AUTOEXEC.BAT` anew when
  Windows has started with the new settings, and the line counts at
  the start after that ([design.md](design.md) section 6). Until then
  the Settings page says that `BLASTER` is not the card's. W98SB could
  put `BLASTER` into the environment the DOS boxes inherit by itself,
  built from the VxD's settings. How a VxD or a Windows program changes
  that environment on Windows 98 is to be found out first.
- **The installer's `BLASTER` handling on a real PC.** The INF's
  `RunOnce` value and the helper's edit of `AUTOEXEC.BAT` are tested in
  the VM (`tools/qemu/insttest.sh`) and on the host (`test_blaster`).
  Not tried: an update on a real PC from 0.7.0 with its hand-edited
  `SET BLASTER` line, a real sound card's installer and its line, an
  `AUTOEXEC.BAT` that sets `BLASTER` in a batch file it calls or ends
  in a jump or a program that does not return, so that W98SB's line
  never runs, a boot drive other than `C:`, and a read-only or hidden
  `AUTOEXEC.BAT` (the helper keeps the attributes, by the code).
- **A user who wants no `SET BLASTER` line of W98SB's** has no switch
  for it: the helper puts the line back at its next start. Nobody has
  asked for one.
- **The helper's start line after an installation over an earlier
  one.** The INF writes the Run value anew, so options added there are
  gone. `AddReg`'s flag 2 would keep it, but then an update could not
  take an old option out either (0.6.0's `/Q 60`). Options that matter
  could move to the registry key, as the volume boost did.
- **More than one hardware profile.** The VxD checks the profile named by
  `IDConfigDB`'s `CurrentConfig`, and the removal deletes Device
  Manager's setting in profile `0001` only. Not tested with several
  profiles.
- **The restart prompt.** The INF's `Reboot` line does not make setupx
  ask for a restart, neither from right-click > Install's command line
  (flag 132) nor in the removal (flag 4). So the install document tells
  the user to restart. This is settled when someone finds a way to make
  setupx ask and it passes `tools/qemu/insttest.sh`.

## Ideas

Not problems, but things that could be built:

- **The timer fix by itself.** Games that set the timer anew in every
  frame stutter in any Windows 98 DOS box, also for people who run
  another Sound Blaster emulation or none. The fix could be a small VxD
  of its own.
- **More settings on the page.** The MIDI delay (`/M`) is an option in
  the Run value only. It could move to the registry key and onto the
  Settings page.
- **The VxD's time for all of the helper.** `/NODEV`'s queue and the
  waveOut path's pacing go by `timeGetTime`, which loses time in the
  VM. MIDI already asks the VxD for the time, and these two could do
  the same.
