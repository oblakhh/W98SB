# tools/dos/ticktest/

`TICKTEST.EXE` is a 16-bit DOS program for the clock test
([docs/testing.md](../../../docs/testing.md) "The clock test"). It
treats the PC's timer the ways games do, one phase after the other, so
that you can see what each does to a VxD's time-outs and to Windows'
clock ([docs/design.md](../../../docs/design.md) section 15). It needs
no sound card.

First it prints what a read of four ports costs (the DMA count of
channel 1, the Sound Blaster's status at 22Eh, the VGA's status, the
interrupt mask), measured with the CPU's time stamp counter. Then come
the phases, about three seconds each (`/Sms` sets the length): the
timer at 18.2, 60, 189 and 1000 Hz with its own handler, interrupts off
for 5, 20 and 60 ms, a handler that stays 10 ms in each interrupt (plain,
with `STI`, with the end of interrupt sent first), a handler that waits
for the vertical retrace, and Epic Pinball's frame (the handler reads
the DMA count and sets the timer anew at the retrace). Six more phases
(`epic`, `epicnl`, `epicmiss`, `epicnm`, `epiceoi`, and `epicnc`, which
writes its counts without control words, alone with `/E`) run ep1.exe's
handler and main loop write for write and print how far apart the timer
interrupts came (`/Lus` adds work to each tick, `/Dms` sets the drawing
time). It prints the timer interrupts each phase got and names each
phase on QEMU's debug console (port E9h), beside the VxD's log. `/G`
sets VGA mode 13h first, which makes Windows give the DOS box the whole
screen. `/G12` takes mode 12h instead: 60 pictures a second where mode
13h has 70 in QEMU, as many as a flat screen shows on a real PC.

| File | What |
| --- | --- |
| `ticktest.c` | the program |
| `build.sh` | `wcl -bt=dos -ms` into `build/dos/ticktest/TICKTEST.EXE` (`make` runs it) |
