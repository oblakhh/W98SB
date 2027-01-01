# Open points

Here is what we know to be wrong or untested in W98SB. If you'd like to
help, start here: each entry says what happens and what would settle it.
A point belongs on this list when it is a defect you can meet, a risk
for the PC or the sound, or a check on hardware or a Windows we don't
have. Limits we chose or that have an easy way around are in the root
`README.md` under "Known limits" and in [design.md](design.md) section 1
instead.

When you settle a point, move its fact into the reference document the
entry names, with how it was measured, and delete the entry here, all in
the same commit. If it led to a decision that matters later, give it a
row in [design.md](design.md) section 10 as well.

## Emulation

- **2-bit and auto-init ADPCM in a game.** Duke Nukem II's effects sound
  right on a real PC, and what its intro plays is the 4-bit and 2.6-bit
  kinds. No game's 2-bit effect has been heard, and no program is known
  that uses the auto-init ADPCM commands (7Dh, 7Fh, 1Fh). The core's
  host test covers both. A game that plays them would settle it.

## Interrupt and timing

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
- **The timer fix's sum on a CPU without a known counter rate.** There
  the chip itself times the port accesses, and its own start counts as
  one tick ([design.md](design.md) section 15, "Keeping Windows' clocks
  right"). On the two real PCs where the start is measured it is 1.5
  ticks, so half a tick for each start may be missing, about a third of a
  second in an hour of Epic Pinball. No such PC has been measured. A
  quarter of an hour of the game's demo there, against a good clock,
  would tell.

## Helper

- **Other sound cards.** The cards that have played W98SB's sound from
  hardware buffers so far are an Audigy 2 ZS with Creative's VxD driver
  (64 of them, [design.md](design.md) section 11) and an Audigy with
  Creative's WDM driver, the latter in short rounds of two games. Three
  things may differ on the direct path elsewhere. A driver may give no hardware buffer with
  `DSBCAPS_CTRLFREQUENCY` (the helper then makes a new buffer for each
  sample rate). A card may not play frames written between the play
  and the write cursor, and then the time-outs that come 5 to 10 ms
  late crackle until `/DL 10` is set. A driver may copy the buffer to
  the card in `Unlock`, and then nothing the VxD writes is heard. On
  the compatible path the queue grows by itself where a driver needs more
  ([design.md](design.md) section 4), which two WDM drivers have shown on
  a real PC (WDMHDA and Creative's for the Audigy). Whether that goes for
  WDM drivers in general is open. Reports from other PCs would settle it,
  each with the exported log and what was heard, written into
  [compat.md](compat.md).
- **A DirectSound buffer that gets lost.** At `DSERR_BUFFERLOST` the
  helper tells the VxD to let go, and between the loss and the helper's
  next round (5 ms, longer when Windows holds the helper off) the VxD
  still writes. The pages are locked, so they are not given to anyone
  else, but what the driver does with them is its own business. No
  buffer was lost in any test. A Windows program that takes the sound
  card for itself during a game (`DSSCL_WRITEPRIMARY`, where the driver
  allows it) would show what happens.
- **A helper that ends during a game, with other drivers.** With an
  Audigy and Creative's WDM driver ten such ends did no harm
  ([design.md](design.md) section 11, "When the helper ends during a
  game"). Whether DirectSound frees the buffer before or after the VxD
  lets go is not known, and another driver may reuse the memory sooner.
  A few ends during a game on a PC with another card would tell.

## FM for Windows programs

The check box "Emulate OPL3 chip for Windows games" ([design.md](design.md)
section 16) is off after the installation.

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

## Installer

- **An unusual `AUTOEXEC.BAT`.** The installer and an update give a real
  PC one right `SET BLASTER` line. Not tried: a file that sets `BLASTER`
  in a batch file it calls, one that ends in a jump or a program that
  does not return, so that W98SB's line never runs, a boot drive other
  than `C:`, and a read-only or hidden file (the helper keeps the
  attributes, by the code).
