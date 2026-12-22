# Compatibility

Games we've tried, and what each one needed. If you are setting up a
game, look for it in the first table and read the notes below it. If you
got another game or sound card to play, we'd love to add it: one row per
game.

W98SB is tested on a real Windows 98 SE PC with a PCI sound card (a
Creative Audigy 2 ZS) and in QEMU. What was measured is in
[design.md](design.md) section 8.

## Games

Played by ear in Windows 98 SE DOS boxes on the real PC, the helper with
`/Q 60`, General MIDI through the sound card's synthesizer.

| Game | Sound | Settings that mattered |
| --- | --- | --- |
| Duke Nukem 3D 1.3D | effects, FM and General MIDI music | DOS/4GW: the DPMI memory (below). `SETUP.EXE`: Sound Blaster, the IRQ and DMA 1, 16-bit DMA 5, 16-bit stereo 44 kHz, music Sound Blaster (FM) or General MIDI at 330. The game's own effects volume decides how loud the effects are next to the music. |
| Comanche 3 | effects and music | It does not set the SB16 mixer at all and plays at the mixer's reset levels (voice and FM at full). |
| Doom | effects and music | DOS/4GW: the DPMI memory (below). |
| Doom II with FastDoom 0.8 | effects, General MIDI music | FastDoom reads only the `BLASTER` variable, nothing in its own setup (below). Adlib or Sound Blaster music crashes it (below). |
| Hexen | effects and music | DOS/4GW: the DPMI memory (below). |
| F-22 Lightning II | effects and music | |
| TFX | effects and music | |
| Wolfenstein 3D | effects and music | real mode |

The table is for mode 1, the interrupt path W98SB uses. In mode 2 (the
experiment, `IrqMode=2` only) on IRQ 7, Doom and Comanche 3 play no
sound effects: Doom only clicks, more and more, Comanche 3 stays silent,
MIDI music works. They
check the PIC for a spurious IRQ 7, and in mode 2 the PIC never shows the
interrupt as theirs ([design.md](design.md) section 5). Duke Nukem 3D
plays. In mode 1 on IRQ 7 every game in the table plays. Doom plays in
mode 2 on IRQ 5 in the test VM. On the real PC with the Audigy on IRQ 5,
Doom and Comanche 3 crackled in mode 2 (Comanche 3 recovered when its
effects were switched off and on again) and play cleanly in mode 1. Since
the interrupt waits for protected mode, Comanche 3 plays clean in mode 2
on the real PC and Doom with a light crackle, and Doom II under FastDoom
crashed with loud noise. That is why mode 2 is an experiment and not a
fallback ([design.md](design.md) sections 5 and 10).

FastDoom 0.8 with Adlib or Sound Blaster music stops about 1.5 s after
the music starts with "DOS/32A run-time (6001): exception 0Ch", a stack
fault on a small stack, in mode 1, on the real PC and in the VM, with
the helper of 0.5.0 and the current one. FastDoom builds the Apogee
Sound System's timer code without its own stack (`ns_task.c`: `NOINTS`,
no `USESTACK`), so the music, FM register writes included, runs in the
timer interrupt on DOS/32A's interrupt stack. Each register write is 2
port writes and 33 status reads, and each of them traps into the VxD,
which takes far longer than a real chip. We suspect the interrupt then
nests until the stack overflows (not proven). Duke Nukem 3D uses the
same code with its own 2 KB stack and plays. With the VxD of 0.5.0
FastDoom did not find the OPL (the timers ran only on real time, see
"Test programs") and played without FM music. A newer FastDoom, or
cheaper OPL port accesses, are the next things to try
([open-points.md](open-points.md)).

## Test programs

| Program | Where | Result |
| --- | --- | --- |
| `SBTEST`, `SBTEST32` (`SBHTEST.BAT`), all three modes | the real PC, and the VM in both interrupt modes | PASS (1, 12 and 45 interrupts) |
| `FMTEST` | the VM | OPL3 at 388h, 220h and 228h, MPU-401 at 330h |
| Duke Nukem 3D's demo loop | the VM, with and without Windows' SB16 driver | effects and FM music for 75 s |
| `FMTEST /R` (Adlib Tracker II's detection) | the VM | OPL3 at 388h and 220h |
| Adlib Tracker II 2.3.58 (G3, DOS) | the real PC, and the VM | the real PC: finds the OPL3 and plays FM music. The VM: finds the OPL3 and starts. Reported not to find it in VMware: see the note below |

Adlib Tracker II waits for the VGA's vertical retrace instead of a clock
while it checks the OPL's timer. A VM, and a windowed DOS box, fake the
retrace within a few reads, so on a fast host the timer had not run out
yet when Adlib Tracker II looked. The emulated OPL3 now also counts its
status reads toward the timers, but this is not yet confirmed in VMware.

## Notes for every game

- **DOS/4GW and much memory.** DOS/4GW programs (Duke Nukem 3D, Doom,
  Hexen, `SBTEST32`) in a DOS box on a PC with a lot of RAM stop with
  "DOS/16M error: [6] not enough memory to load program" while the DOS
  box's DPMI memory is "Auto". Set it to 65535 (the program's
  Properties > Memory > MS-DOS protected-mode (DPMI) memory) and the
  game starts.
  That is the PIF's setting, not W98SB's. It happens without W98SB too.
- **Joysticks** work. W98SB leaves the game port (201h) alone, and DOS
  games in DOS boxes reach the joystick through Windows' own joystick
  support and the game port's Windows driver. Tested with a Microsoft
  SideWinder on the sound card's game port.
- **General MIDI** goes to Windows' default MIDI output device (Control
  Panel > Multimedia > MIDI). If every instrument sounds wrong in every
  game, the synthesizer is in a bad state. Stop the helper, play a MIDI
  file in Media Player (which resets the synthesizer) and start the
  helper again.
- **The BLASTER variable.** Games find the card from their own setup,
  from `BLASTER`, or both. FastDoom reads only `BLASTER`. A DOS box
  inherits it from `C:\AUTOEXEC.BAT` (the installer adds the line), so
  you have it in every DOS box started from Windows.
