# Compatibility

Games we've tried, and what each one needed. If you are setting up a
game, look for it in the first table and read "Notes for every game".
"Hard cases" at the end is for the curious: why some games needed more
than a setting. If you got another game or sound card to play, we'd
love to add it: one row per game.

W98SB is tested on a real Windows 98 SE PC with a PCI sound card (a
Creative Audigy 2 ZS with Creative's driver) and in QEMU. What was
measured is in [design.md](design.md) section 8. On that card digital
sound and FM music play through DirectSound hardware buffers (design.md
sections 11 and 12). On a second real PC with onboard Intel HD Audio and
a WDM driver (WDMHDA 0.27) everything takes the compatible path. Epic
Pinball, Duke Nukem 3D and Doom play well there, with more delay than on
the Audigy 2 ZS. With an Audigy (SB0090) and Creative's WDM driver in the
same PC, W98SB finds DirectSound hardware buffers, and Epic Pinball and
Duke Nukem 3D play well through them. That PC has more than 2 GB of
memory and needs the line from the README's "White noise on some sounds".

## Games

Played by ear in Windows 98 SE DOS boxes on the real PC, the buffer
size Balanced, General MIDI through the sound card's synthesizer. The
volume boost is a matter of taste: games sound fine without it, and
most do at +12 dB too. A few overdrive there, Sam & Max for one.

| Game | Sound | What it needs, and its limits |
| --- | --- | --- |
| Duke Nukem 3D 1.3D | effects, FM and General MIDI music | DPMI memory 65535 ("DOS/4GW and much memory" below). `SETUP.EXE`: Sound Blaster, the IRQ and DMA 1, 16-bit DMA 5, 16-bit stereo 44 kHz, music Sound Blaster (FM) or General MIDI at 330. |
| Blood | effects and music | |
| Comanche 3 | effects and music | |
| Doom | effects and music | DPMI memory 65535 ("DOS/4GW and much memory" below). |
| Doom II with FastDoom 1.3.0 | effects, Adlib and General MIDI music | `BLASTER` has to be set ("The BLASTER variable" below). Adlib music is very quiet at music volume 8. At 15 it sounds right. |
| Doom II with FastDoom 0.8 | effects, General MIDI music | Crashes with Adlib or Sound Blaster music, and can fault when started after another game ("Hard cases"). Use 1.3.0. |
| Hexen | effects and music | DPMI memory 65535 ("DOS/4GW and much memory" below). |
| F-22 Lightning II | effects and music | |
| Terminal Velocity | effects and music | |
| Commander Keen 4 | effects and music | |
| Warcraft II (demo) | effects and music | The game itself runs too fast on a fast CPU. |
| Wolfenstein 3D | effects and music | |
| Epic Pinball 2.1 (shareware) | effects and music | The timer fix (on by default). Without it the game stutters. `SETUP.EXE`: Sound Blaster 16, "very high" or "ultra". On the compatible path choose Balanced: with Aggressive the table's scroll can hang briefly. |
| Jazz Jackrabbit 1.3 (shareware) | effects and music | A patch against "Runtime error 200" ("Hard cases"). |
| Tyrian 2.0 (shareware) | effects and music | A patch against "Runtime error 200" ("Hard cases"). |
| One Must Fall 2097 (shareware) | effects and music | The game itself runs too fast on a fast CPU. |
| Sam & Max Hit the Road (demo) | effects, AdLib and General MIDI music | AdLib music sounds overdriven with the volume boost at +12 dB (README, "Too quiet or too loud"). |
| Day of the Tentacle (the non-interactive demo) | digital sound and AdLib music | |
| King's Quest VI (the non-interactive demo) | speech and AdLib music | The demo's setup: `audioDrv = AUDBLAST.DRV`, `soundDrv = ADL.DRV`. |
| Adlib Tracker II 2.3.58 (G3, DOS) | FM music | Finds the OPL3 and plays, also notes played by hand. |
| Duke Nukem II (shareware) | effects (ADPCM) and AdLib music | Takes the card from `BLASTER`. |

## Windows programs that write to the FM chip

A few 16-bit Windows games write to the FM chip's ports themselves.
They play through W98SB when "Emulate OPL3 chip for Windows games" is
ticked on the Settings page. It is off after the installation. Played by
ear on the same PC.

| Program | Sound | What it needs, and its limits |
| --- | --- | --- |
| Warpath 1.0 (registered version, Windows 3.1) | FM sound effects | "FM Synth" ticked in the game's OPTIONS. Its WAV effects ("WAV File") go through Windows' own sound output, not through W98SB. |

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

## Hard cases

Games that needed more than a setting, and what we found. You don't
need any of this to play. The full detail is in
[design.md](design.md), in the sections named.

**Epic Pinball** sets the PC's timer anew with every picture it
draws. On a PC without Windows the timer chip starts the new period
at once. Windows 98 passes only part of the game's request on to the
chip, and the chip then finishes its running period first, which can
take 55 ms. So the game's clock stops several times a second: the
table stutters, and because the game mixes its sound in that same
timer, just behind the place the card is playing, the sound is torn.
This happens in any Windows 98 DOS box on a real PC, with or without
W98SB. The timer fix gives the game the chip's real behaviour and
keeps Windows' own clocks right (section 15). How the game mixes, and
what that asks of an emulated card, is in section 9.

**King's Quest VI and Day of the Tentacle** test the card before they
use it: they play a block of a single byte and wait a very short time
for its interrupt. King's Quest VI waits 2048 passes of a loop, which
on a fast CPU is too short even for a real card. W98SB ends such a
block a few instructions after the command that starts it, and both
games find the card (section 9).

**Jazz Jackrabbit and Tyrian** stop at their start with "Runtime error
200". Their Borland Pascal run-time library measures the CPU's speed
when the program starts and divides by zero on any fast CPU, in plain
DOS too. It has nothing to do with sound. With a program file patched
against the error both play flawlessly. Jazz Jackrabbit uses the same
sound system as Epic Pinball, Tyrian the Loudness sound system.

**Adlib Tracker II** checks the OPL's timer while it waits for the
VGA's vertical retrace instead of a clock. A VM, and a windowed DOS
box, fake the retrace within a few reads, so on a fast PC a timer that
goes by the clock alone has not run out when the tracker looks. The
emulated OPL3 therefore also counts its status reads toward the timers
(section 9).

**FastDoom 0.8** has two faults of its own that FastDoom 1.3.0 does
not have. With Adlib or Sound Blaster music it stops with a stack
fault about 1.5 s after the music starts: it runs its music inside the
timer interrupt without a stack of its own. And it can stop with a
page fault while it loads the first level when another game has played
through DirectSound before: it reads through a pointer that is 0, and
whether that goes well depends on what Windows has put in that memory.
If you stay with 0.8, choose General MIDI music, and set the DOS box's
DPMI memory to 8192 or tick "Always use compatible path".
