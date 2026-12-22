# How W98SB works

How W98SB works inside, for anyone who wants to understand or change it.
It goes from the big picture (a driver that pretends to be the card, a
helper that plays the sound) down to the Windows 98 services it relies
on, the timing and the measurements behind the design. Code comments
point here by section number and heading, so sections keep their numbers
and names, and new sections are appended. If you just want to use W98SB,
the root `README.md` is the better start. What is still unsolved is in
[open-points.md](open-points.md).

Contents: 1 Goal and scope, 2 Architecture, 3 Services used, 4 Data path
and timing model, 5 The interrupt, 6 Configuration, 7 Helper protocol,
8 Measured costs and timings, 9 Findings that shaped the design,
10 Decisions.

## 1. Goal and scope

You start a DOS game in a **Windows 98 SE DOS prompt**, and it finds a
Sound Blaster 16. That holds for V86 programs and for DPMI clients such
as DOS/4GW, which there run on Windows' own DPMI host. The game gets

- a Sound Blaster 16: DSP 4.05 with 8- and 16-bit, single-cycle and
  auto-initialise DMA playback, the SB16 mixer including the interrupt status
  register 82h,
- OPL3 FM at 388h-38Bh (and the card's own 220h-223h, 228h-229h),
- an MPU-401 in UART mode at 330h-331h,

while the real sound card stays with its normal Windows driver. Nothing
in the DOS box reaches the real card. The emulation hands sample data,
FM register writes and MIDI bytes to a Windows program, and that program
plays them through the Windows sound system like any other application.

Not in scope:

- recording (the DSP's input commands are accepted and deliver silence),
- ADPCM playback (timed silence with the block-end interrupt),
- the ASP/CSP,
- the game port at 201h (DOS programs reach a joystick through Windows'
  own joystick support, [compat.md](compat.md) "Joysticks"),
- pure DOS.

**Why a VxD.** Only a VxD can own the ports, the DMA channels and the IRQ
virtualisation of every DOS VM. Sound Blaster emulators for pure DOS need
a memory manager that Windows 98 cannot start on, so sound in a DOS box
needs a driver inside Windows.

## 2. Architecture

```
 DOS VM (V86 or DPMI client)              System VM (Windows)
 ---------------------------              -----------------------------
 game: in/out 22xh, 388h, 330h            W98SBH.EXE (Win32 helper)
       DMA ports, PIC ports                 reads the record ring
          |            ^                    resamples and mixes PCM
          | I/O trap   | virtual IRQ        Nuked-OPL3 -> FM samples
          v            |                    MIDI bytes -> midiOut
 ====================== ring 0 ==========   waveOut -> the sound card's driver
 W98SB.VXD                                        ^
   win98/core/sbcore.c  DSP, mixer,               | shared memory
     OPL timers, MPU    (portable C)              | (ring-3 readable,
   win98/vxd/main.c     I/O traps (VMM),          |  same address in
     DMA channels (VDMAD, their address and       |  every process)
     count ports ours), interrupt (VPICD or ------+
     Simulate_Int), 1 ms time-out (VMM, VTD)
```

There are three parts, each with its own toolchain:

| Part | Where | Built with | Runs in |
| --- | --- | --- | --- |
| `W98SB.VXD` | `win98/vxd/`, `win98/core/` | Open Watcom `wcc386`/`wlink`, `tools/lefix.py` | ring 0, static VxD |
| `W98SBH.EXE` | `win98/helper/` | MinGW (`i686-w64-mingw32-gcc`), no CRT | System VM, Win32 |
| tests | `win98/tests/`, `tests/vm/`, `tools/qemu/` | gcc, Open Watcom (DOS programs) | the host, the test VM |

The VxD is **static**: Windows loads it at the start, from the registry
value `StaticVxD` under `HKLM\System\CurrentControlSet\Services\VxD\W98SB`
(what the installer writes), or from a `device=` line in SYSTEM.INI's
`[386Enh]`. It traps the ports and claims the DMA channels during
initialisation, before a DOS VM exists. That is the simple way, not the
only one: Windows 95 and later also accept `Install_IO_Handler` after
initialisation. The IRQ is claimed later, when a DOS program first uses
the card (section 5). W98SB has no registered device ID, so VMM loads it
once for each of the two, the registry value and the `device=` line. The
copy whose DDB `Get_DDB` does not return by name fails its `Device_Init`
before it claims anything, and VMM removes it.

Device Manager lists W98SB as a root device the installer writes into
the registry (`Enum\Root\W98SB\0000`, class `MEDIA`). The device loads
nothing (`DevLoader=*CONFIGMG`) and claims no resources. The VxD stays
static and asks the registry at `Device_Init`: when the VxD's key names
the device (`Enum`) and the device is gone (Device Manager's Remove) or
disabled in the current hardware profile (`CSConfigFlags` bit 0 or 1
under `Config\<CurrentConfig>\Enum\`, `CurrentConfig` from
`IDConfigDB`), it fails its `Device_Init` and stays off. Windows asks
for the restart after either change. A VxD loaded by the device itself,
the way a sound card's driver is, would switch on and off without one,
but it costs more (open-points.md).

The Sound Blaster itself (`sbcore.c`) is portable C with a fixed
interface to its environment (`sbcore.h`: `sbh_dma_read`, `sbh_irq`,
`sbh_out`, `sbh_wake`). The VxD is one environment, and
`win98/tests/test_sbcore.c` on the host is another (`make test`). That
way the DSP's protocol and the timing rules are checked without a VM.

There is one emulated card. It belongs to the DOS VM that last touched
its ports (the *owner*). When another VM touches them, the running
transfer stops and ownership moves. When the owner ends
(`VM_Not_Executeable`), the state is released. I/O from the System VM
goes to the real ports.

## 3. Services used

Here is every service W98SB calls, with its number and where the number
and the calling convention come from. The sources:

- **RBIL**: Ralf Brown's Interrupt List r61, `INTERRUP.F`, INT 20h tables
  01265 (VMM), 01267 (VPICD), 01268 (VDMAD), 01269 (VTD).
- **vmd**: vmdisp9x's `vmm.h` and `vpicd.h` (by its header derived from the
  Windows 98 DDK's): service numbers, control messages, DDB layout, page
  flags.
- **ddk31**: the Windows 3.1 DDK's "Virtual Devices" help (vdag31qh.hlp),
  mirrored at fragglet.github.io/dos-help-files. Registers in and out, and
  what each service does.
- **ddk95**: the Windows 95 DDK's HTML documentation mirrored at
  techshelps.github.io/MSDN/WIN95DDK.
- **doslib**: joncampbell123/doslib `windows/w9xvmm/dev_vxd_dev_vmm.vxddef`
  (transcribed from the 3.1 DDK's VMM.INC, with line references): the I/O
  type values, PEF_* bits, boost values, VMStat_* bits.
- **VM**: seen working in the VM.

A service is called with `int 20h; dw service; dw device`. A number in
parentheses after vmd is the service's decimal number in that header.

### VMM (device 0001h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `Get_Cur_VM_Handle` | 0001h | -> EBX | RBIL, vmd | |
| `Get_Sys_VM_Handle` | 0003h | -> EBX | RBIL, vmd, VM | I/O from the System VM is passed through |
| `Call_When_VM_Returns` | 000Dh | EAX time-out in ms, EDX ref, ESI callback, in the current VM (EBX, EBP client registers). Callback: EBX VM, EDX ref, EBP client registers, carry set on the time-out. It hooks the VM where it is now | ddk95, VM (section 9) | Simulate_Int mode: the handler's IRET |
| `Call_Priority_VM_Event` | 0014h | EAX boost, EBX VM, ECX flags, EDX ref, ESI callback, EDI time-out -> ESI handle. Callback: EBX VM, EDX ref, EBP client registers | RBIL, vmd (20), ddk31, doslib (flags), VM | the interrupt in Simulate_Int mode |
| `Cancel_Priority_VM_Event` | 0015h | ESI handle | RBIL, vmd, ddk31 | owner released |
| `Adjust_Exec_Priority` | 001Eh | EAX boost (signed), EBX VM | VM (section 9) | Simulate_Int mode: the boost given back at the handler's IRET |
| `Set_Global_Time_Out` | 003Ch | EAX ms, EDX ref, ESI callback -> ESI handle | RBIL, vmd, ddk31, VM | the 1 ms tick while a transfer runs |
| `Cancel_Time_Out` | 003Eh | ESI handle | RBIL, vmd | |
| `Get_System_Time` | 003Fh | -> EAX ms | RBIL, vmd | log, statistics |
| `Simulate_Int` | 0046h | EAX vector, current VM | RBIL, vmd (70), ddk31, VM | Simulate_Int mode |
| `_LinPageLock` / `_LinPageUnLock` | 0063h / 0064h | C: page, pages, flags -> nonzero | RBIL, vmd (99, 100), VM | the DMA buffer's pages stay present |
| `Simulate_IO` | 0094h | jump with the I/O callback's registers | RBIL, vmd (148), ddk31 | word and string I/O broken into bytes |
| `Install_IO_Handler` | 0096h | ESI callback, EDX port. Carry: taken. Callback: EAX data, EBX VM, ECX type, EDX port, EBP client registers -> EAX. Windows 95: also after initialisation (ddk95) | RBIL, vmd (150), ddk31, ddk95, doslib (types), VM | the port traps |
| `Remove_IO_Handler` | 0116h | EDX port. Carry: none installed | RBIL, vmd (278), ddk95 (S31F8), VM | VDMAD's handlers of our channels' address and count ports |
| `Get_Profile_Decimal_Int` / `Hex_Int` | 00ABh / 00AFh | EAX default, ESI section, EDI key -> EAX | RBIL, vmd (171, 175), ddk31, VM | SYSTEM.INI `[W98SB]` |
| `Get_DDB` | 0146h | EAX device ID (0: by name), EDI the 8-character name padded with blanks -> ECX the first DDB of that name, 0: none | VM (section 9) | a second copy of W98SB unloads |
| `_RegOpenKey` / `_RegCloseKey` / `_RegQueryValueEx` | 0148h / 0149h / 0151h | C: Win32's arguments -> 0 or an error code. During initialisation only `HKEY_LOCAL_MACHINE` and `HKEY_DYN_DATA` are there | ddk95, VM (section 9) | the Device Manager entry: gone or disabled |
| `_PageReserve` | 011Dh | C: `PR_SHARED`, pages, flags -> address | RBIL, vmd (285, flags), VM | the shared memory |
| `_PageCommit` | 011Eh | C: page, pages, `PD_FIXEDZERO`, 0, `PC_FIXED\|PC_WRITEABLE\|PC_USER` | RBIL, vmd (286, flags, its `vxd_halloc.c` uses the same pair), VM | the shared memory |

Constants:

- I/O types `Byte_Input` 0, `Byte_Output` 4 (doslib).
- `PEF_Wait_For_STI` 1, `PEF_Wait_Not_Crit` 2, `PEF_Dont_Unboost` 4,
  `PEF_Always_Sched` 8, `PEF_Time_Out` 10h (doslib: bits 0 to 4).
  `PEF_Wait_In_PM` 80h is from no source we have. The counters confirm
  it in the VM and on a real PC (section 9), and the event checks the
  VM's mode itself.
- `Time_Critical_Boost` 00400000h (doslib: bit 22).
- Control messages `Device_Init` 1, `Init_Complete` 2, `System_Exit` 5,
  `VM_Not_Executeable` 0Bh, `W32_DeviceIoControl` 23h (vmd).
- The VM control block's `CB_VM_Status` at offset 0 with `VMStat_PM_Exec`
  20h and `VMStat_PM_App` 40h (doslib: bits 5 and 6), and
  `CB_High_Linear` at offset 4 (vmd `VMCB_t`).

### VPICD (device 0003h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `VPICD_Virtualize_IRQ` | 0001h | EDI descriptor -> EAX handle, carry: refused | RBIL, vmd, ddk31, VM | shared virtual IRQ |
| `VPICD_Set_Int_Request` | 0002h | EAX handle, EBX VM | RBIL, vmd, ddk31, VM | block end |
| `VPICD_Clear_Int_Request` | 0003h | EAX handle, EBX VM | RBIL, vmd, ddk31, VM | acknowledge, and at the start of the simulated interrupt |
| `VPICD_Get_Complete_Status` | 0005h | EAX handle, EBX VM -> ECX | RBIL, vmd, ddk31 | log only |
| `VPICD_Get_IRQ_Complete_Status` | 000Bh | EAX IRQ, EBX VM -> ECX. 02h: in service in the VM's virtual PIC, 10h: masked there | VM | the interrupt counters in Simulate_Int mode |
| `VPICD_Convert_IRQ_To_Int` | 000Dh | EAX IRQ, EBX VM -> EAX vector | RBIL, vmd, ddk31, VM (IRQ 5 -> 0Dh) | Simulate_Int mode |

`VPICD_IRQ_Descriptor` (IRQ, options, five procedure addresses, IRET
time-out, reference): vmd `vpicd.h`, ddk31. `VPICD_OPT_CAN_SHARE` is 2.
Procedures are entered with EAX = IRQ handle, EBX = VM (ddk31
`VID_Hw_Int_Proc` etc.). The hardware interrupt procedure returns carry set
for "not mine".

### VDMAD (device 0004h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `VDMAD_Virtualize_Channel` | 0001h | EAX channel, ESI callback (EAX handle, EBX VM) -> EAX handle, carry: owned | RBIL, ddk31, ddk95, VM | DMA 1 and 5 |
| `VDMAD_Get_Virt_State` | 0004h | EAX handle, EBX VM -> ESI high linear address, ECX bytes, DL mode + masked/requested, DH extended mode | RBIL, ddk31, VM | the channel's mode, mask and page |
| `VDMAD_Set_Virt_State` | 0005h | the same registers in | RBIL, ddk31, VM | not used (section 9) |

`DMA_masked` 1, `DMA_requested` 2 in DL: ddk31 names them without values.
The values are from the VM: a freshly created VM's channel reads mode 41h,
an unmasked single-mode read 48h, the same channel masked again 49h.

### VTD (device 0005h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `VTD_Begin_Min_Int_Period` / `End` | 0003h / 0004h | EAX ms. Carry: refused | RBIL, ddk31 | 1 ms timer interrupts while a transfer runs |
| `VTD_Get_Real_Time` | 0007h | -> EDX:EAX, 1/1193182 s | RBIL ("840 ns units"), ddk31, VM | the clock of everything |

## 4. Data path and timing model

**The rule**: the emulated card's time is `VTD_Get_Real_Time`. How far a
transfer has got, what the DMA count reads and when the block-end
interrupt comes depend on that clock only. The helper is a listener. It
may lag, stop or be absent, and the game notices nothing (you just hear
nothing).

- `sb_poll(now)` advances a running transfer. The frames due are the
  elapsed ticks x rate / 1193182 (64-bit, with the remainder carried).
  They are taken from the DMA buffer in chunks of up to 1024 bytes, and
  each chunk is appended to the ring as a PCM record. At the end of a
  DSP block the interrupt is requested. Auto-initialise transfers go on,
  single-cycle ones stop. When one late poll finds several block ends,
  each is delivered as its own interrupt, the next one when the program
  has acknowledged the one before. So the game's handler runs once per
  block, as on the card. Duke Nukem 3D at 44 kHz, 16-bit stereo, uses
  blocks of 1024 bytes, which is 5.8 ms.
- `sb_poll` is called from **every trapped port access** of the owner,
  so status reads and acknowledges see the present. It is also called
  from a **1 ms global time-out** that re-arms itself while a transfer
  is active and for 2 s after. `VTD_Begin_Min_Int_Period(1)` is in
  effect for that time only, because a 1 ms timer costs performance.
- A poll that comes late catches up: all blocks that ended meanwhile are
  consumed (up to 8 interrupts are owed). If it is more than 250 ms
  late, the excess is dropped.
- A DMA channel that is masked, not programmed for memory-to-device, or
  at terminal count without auto-initialise delivers nothing. The DSP
  then waits (`stat_dma_stall`), as with an unanswered DREQ.

**The DMA buffer** is read at the *high linear address* VDMAD reports
(`CB_High_Linear` + the VM's address). That address is valid in every
context, so the time-out can read the buffer while another VM runs. Its
pages are locked (`_LinPageLock`) from the VM's own context (the DSP
command or the VM's DMA programming), because a page fault is not
allowed at event time. A buffer that is not locked is left alone.

**The DMA controller as the VM sees it** (section 9):
VDMAD virtualises the 8237 for every VM, but what it hands a VM that
*reads* a virtualised channel is useless for an emulated device: the
count comes from the physical 8237, and the address is the one the VM
wrote. Games read both while a transfer runs. The Apogee Sound System of
Duke Nukem 3D, for one, computes the page it mixes into from the address
register in its interrupt handler. So W98SB **takes two ports of each
emulated channel from VDMAD**, the ones that hold the current address
and the current count (02h/03h for DMA 1, C4h/C6h for DMA 5). At
`Init_Complete`, after VDMAD has installed its handlers,
`Remove_IO_Handler` and `Install_IO_Handler` put ours there.

- Writes: the VM's base address and count are kept (low byte, then high
  byte by our own copy of the flip-flop). They become the transfer's
  region when the VM unmasks the channel or the DSP starts.
- Reads: the current address and count of our position, computed at the
  moment of the low byte's read. The high byte comes from the same
  value. A transfer moves on between the two port reads, and a mixed
  value is a wild pointer in the Apogee Sound System.
- Everything else of the controller stays VDMAD's: mode, mask, the
  flip-flop clear and the page register. `VDMAD_Virtualize_Channel` keeps
  VDMAD from starting a physical transfer and gives the notification when
  the VM writes mode or mask. `VDMAD_Get_Virt_State` then yields mode,
  mask and the page (the upper bits of its address).
- The flip-flop: its clear port is VDMAD's and not visible to us. Ours
  toggles with every access to the two ports and is reset only at a
  VDMAD notification (a programming sequence starts with mask or mode).
  Programs access these registers in low/high pairs. Resetting it by
  time is wrong: with a reset after 2 ms without an access, a VM switch
  between the low and the high byte returned the low byte twice and
  crashed Duke Nukem 3D.

**The ring** (`win98/include/w98sb.h`) is 256 KB of shared memory with
one writer, the VxD. A record has 8 bytes of header (type, flags,
length, time stamp in ticks) and a payload: PCM (rate, then raw samples
as the game wrote them, with 8/16-bit, mono/stereo and signedness in the
flags), STOP, OPL register write (array, register, value), MIDI byte,
RESET, direct DAC sample. `wr` counts the bytes ever written. The helper
keeps its own read position and, when the writer has lapped it, skips
ahead to the newest data. Neither side locks or waits.

**The helper** turns records into sound:

- PCM is converted to 44.1 kHz 16-bit stereo (linear interpolation) into
  a FIFO, where it waits about 30 ms (`/P ms`) before the mix. The FIFO
  covers late input: the VxD writes PCM on its 1 ms time-out, which on a
  real PC came up to 53 ms late in game sessions. A later one makes a
  short gap instead of delaying all the sound for the rest of the session.
- OPL writes drive a software OPL3 (Nuked OPL3 in its faster version
  Nuked-OPL3-fast, LGPL 2.1 or later, compiled into the helper) 20 ms
  after their time stamps.
- MIDI bytes wait in a queue and are assembled into messages for
  `midiOut` (Windows' default MIDI output) 40 ms after their time stamps
  (`/M ms`).
- The VxD's clock is related to `timeGetTime()` by the largest "time
  stamp minus time read" seen in the last two 2-second windows. A byte
  cannot be read before it is written, so the bound approaches the true
  offset from below and follows a slow drift.
- The mix is scaled by the SB mixer's master, voice and FM volumes (the
  mixer registers are in the shared memory) and raised by a make-up gain
  (`/V dB`, default 12) with a soft limiter above -2.5 dBFS.
- It goes to `waveOut` in blocks of 10 ms with a target queue of 60 ms
  (`/Q ms`). A driver that plays from a large DMA buffer needs about
  200 ms: Windows' ISA SB16 driver in the VM plays in bursts below that.
- The sound devices are open only while a DOS program uses the card.
  waveOut opens with the first PCM record or OPL write and closes when
  nothing has played for 3 s (`/IDLE ms`) and the queue has run out.
  midiOut opens with the first MIDI byte and closes after 30 s without
  one. A stream that stays open keeps the card's DMA running: when
  Windows hung once, the card looped its last buffer as noise all night.
  Opening takes a few tens of ms. The sound that arrives meanwhile waits
  in the ring, and the delay control below takes the excess out again.
- Why waveOut and not DirectSound: waveOut has no focus rules (a
  full-screen DOS box has the focus, not the helper) and works on every
  driver.
- **The delay** from the game to the speaker: the game's own DMA buffer
  (its business), then for digital sound the FIFO (30 ms, `/P`), for FM
  the 20 ms after the time stamp, for MIDI `/M` (40 ms) and the MIDI
  synthesizer. Digital sound and FM then go through the waveOut queue
  (`/Q`, 60 ms) and the sound card driver's own buffer.
- **Keeping the delay there** (`win98/helper/latency.h`). When the
  helper does not get to run for longer than the waveOut queue lasts (the
  System VM runs in the background of a full-screen DOS VM, in time slices
  of tens of ms, and a time-critical DOS VM can hold it off longer), the
  sound card runs dry. That time is lost for the output, while the game
  goes on. Afterwards the FIFO holds the backlog, and the FM render cursor
  lags its time stamps by the same amount. Input and output then run at
  the same rate, so up to 0.5.0 that delay stayed: up to 400 ms (the FIFO's
  old limit) for digital sound, and for FM up to its queue of about 20 s
  (section 9). Now each path measures its delay once per 250 ms of output
  and takes the excess out: digital sound by the FIFO's lowest level after
  a block against its target, FM by the least an arriving register write
  lands ahead of the render cursor against the 20 ms. Jitter only lowers
  these (a block just taken, a write read late), so the lowest value is
  the delay for sure. When the card ran dry (all queued blocks played),
  the helper decides at once, before it fills the queue again: what the
  FIFO holds beyond that refill, and how far the newest register write
  will land ahead of the cursor after it, are the delays. So the refill
  already plays the present. Up to 10 ms over the target stay. Up to
  70 ms are drained 2 % faster: the FIFO is read 2 % faster with linear
  interpolation (a third of a semitone, for a few seconds, hardly
  noticeable in effects and speech), the FM cursor moves 5 ms ahead per
  250 ms without dropping samples (only the register writes in between
  come together). More than
  70 ms goes at once: the FIFO drops it, the FM cursor jumps. Digital sound
  and FM follow the same rule with the same numbers, so neither moves
  against the other. The helper's `/LOG` shows both delays.
- The two clocks drift (the PIT for the SB, the sound card's crystal for
  the output). A card slower than the PIT fills the FIFO slowly, and the
  2 % drain takes it out. A faster one empties it, which ends in a short
  gap and 30 ms of new buffer.

## 5. The interrupt

You cannot count on the SB's IRQ (default 5) being free: on a PCI
machine IRQs 5 and 7 are commonly taken by PCI devices. Luckily the
virtual interrupt of a DOS VM does not need the physical line at all.
The only question is how to tell VPICD. W98SB uses the first of these
two mechanisms. The second is an experiment, used only with `IrqMode=2`:

1. **Shared virtual IRQ** (`irq_mode` 1, the one in use):
   `VPICD_Virtualize_IRQ` with `VPICD_OPT_CAN_SHARE`. VPICD then keeps the
   VM's view of that IRQ consistent: the request waits while the VM has
   interrupts off, has the IRQ masked in its virtual PIC, or has a higher
   IRQ in service, and the VM's EOI ends it. The hardware interrupt
   procedure returns carry set, so the line's real interrupts go to its
   other owners. The request is dropped when VPICD starts the simulated
   interrupt (`VID_Virt_Int_Proc`): the virtual PIC is level-triggered and
   would interrupt again after the EOI, while an SB pulses its line once
   per block. There is no EOI procedure, because dropping the request
   there too loses the interrupt of a block that ends while the handler
   runs. While a request stays unacknowledged, each further block end
   repeats it. This works when the IRQ has no other owner, or when every
   other owner also allows sharing.
2. **Simulate_Int** (`irq_mode` 2, the experiment, `IrqMode=2` only):
   W98SB does not virtualize the IRQ, and the block end schedules a
   priority VM event
   (`Time_Critical_Boost`, `PEF_Wait_For_STI | PEF_Always_Sched`, as VPICD
   itself does, plus `PEF_Dont_Unboost`). The event delivers the
   interrupt the way VPICD does, without waiting in ring 0:
   `Call_When_VM_Returns` first, then `Simulate_Int` with the vector
   `VPICD_Convert_IRQ_To_Int` gives for the IRQ in that VM. The interrupt
   is then in service until the handler's IRET reaches the point where it
   was simulated (the callback). A block that ends meanwhile waits and is
   delivered after the IRET, as the PIC's in-service bit would hold it.
   The handler keeps the time-critical boost until that IRET, then the
   callback gives it back (`Adjust_Exec_Priority`). If the DOS box ends
   inside its handler, `VM_Not_Executeable` clears the state.
   `Simulate_Int` runs the V86 interrupt routine when the VM is in V86
   mode (Win95 DDK, `Simulate_Int`). A DOS/4GW program runs real-mode code
   now and then (DOS calls, real-mode callbacks), and under Windows' DPMI
   host nothing passes such an interrupt up to its protected-mode handler:
   the program misses the block and refills the wrong half of its buffer.
   VPICD switches such a VM to protected mode itself, which W98SB cannot
   do outside a nested execution block. So when the VM has a
   protected-mode program (`VMStat_PM_App`) but runs in V86 mode
   (`VMStat_PM_Exec` clear), the event holds the interrupt back and
   schedules itself again with `PEF_Wait_In_PM | PEF_Time_Out` (20 ms),
   and the 1 ms time-out also checks the mode and schedules it once the
   VM is back in protected mode. The event checks the mode itself every
   time, so a wrong flag value could only cost time, never a delivery in
   V86 mode. A real-mode program gets the interrupt at once, as before.
   `PmWait=` (hex, default 90) sets those flags, 0 leaves the waiting to
   the time-out. What is still not honoured: the VM's virtual mask for
   that IRQ (an interrupt the game masked is delivered anyway), and the
   VM's virtual PIC, which only VPICD keeps. It never shows the IRQ in
   service, so the game's EOI ends nothing, and a handler that reads the
   in-service register ignores the interrupt. DMX (Doom) does that on
   IRQ 7, where it must tell a
   spurious interrupt from a real one: on IRQ 7 in mode 2 Doom's handler
   returns without serving the card, the DMA loops over a block nobody
   refills, and you hear a growing click instead of the effects. VPICD
   sets the in-service bit only for the IRQ's owner, and in mode 2 another
   driver owns it, so W98SB cannot set it. The log says so when mode 2
   lands on IRQ 7 or 15.

**When the IRQ is claimed.** Not at `Device_Init`, but when a DOS program
first touches the card's ports. A sound card's own driver loads after the
static VxDs and virtualizes its IRQ, often without sharing. If W98SB had
claimed that IRQ first, VPICD would refuse the driver and the real card
would go silent, while the emulated SB passed every test. Claimed late,
W98SB shares the IRQ with a driver that shares, and otherwise leaves it
alone (`irq_mode` 3): it raises no interrupt, and the log says
`irq: IRQ 5 is taken by a driver that does not share it` and asks for
another IRQ. The real card always keeps its IRQ. Measured in the VM with
Windows' SB16 driver (a VxD, IRQ 5, not shared) and W98SB at 240h on IRQ
5: claimed at `Device_Init`, the SB16 driver failed. Claimed late, the
SB16 driver played, and so did W98SB with `IrqMode=2`. A real PC's PCI
sound card driver (IRQ 5) shares, and there W98SB gets mode 1 on the
card's IRQ with every game tried.

`IrqMode=` in SYSTEM.INI picks the mode. 0, the default, and 1 use mode 1
or, when the IRQ is taken, none. 2 uses mode 2. The installer does not
write the key (it removes it, so a new installation means 0). Mode 2 is
not the automatic fallback any more, because on a real PC it stays behind
mode 1 even with the fixes below: Doom and Comanche 3 ignore its
interrupts on IRQ 7, Doom still crackles lightly on IRQ 5 (18 late
acknowledgements in a session where mode 1 had none audible), and Doom II
under FastDoom crashed in it with loud, high-pitched noise. A clear "the
IRQ is taken" lets the user choose a free IRQ instead (section 10). Mode 2
as it was in 0.5.0 (`Simulate_Int` alone) crashed Duke Nukem 3D once on a
real PC and left
Doom and Comanche 3 silent. In the VM it crashed Duke within seconds,
every run, with DOS/4GW's "transfer stack overflow on interrupt 0Dh": the
handler was interrupted again and again. With the in-service state and
the boost, Duke's demo loop plays in mode 2 with as many blocks and as
much sound as in mode 1 (section 9). The VxD's log names
the mode in use (`irq: IRQ 5 by VPICD virtual IRQ (shared)`, or
`... by Simulate_Int (IrqMode=2, experimental)`). An SB IRQ that a real
device also raises works and leaves the device alone.

The interrupt status (mixer 82h) and the acknowledge ports (22Eh, 22Fh) are
the core's. Acknowledging drops the request (mode 1).

## 6. Configuration

The registry loads the driver (section 2), SYSTEM.INI holds its settings:

    [W98SB]
    Port=220      ; hex
    Irq=5
    Dma=1
    HDma=5
    Mpu=330       ; hex
    IrqMode=0     ; 0 and 1: VPICD shared virtual IRQ, none when taken. 2: Simulate_Int (experiment)
    Verbose=0     ; 1 transfers and DMA programming, 2 every port access and interrupt
    Prof=0        ; 1: a VPICD IRET procedure times the DOS program's handler

A missing key takes the default shown. The DOS program gets
`SET BLASTER=A220 I5 D1 H5 P330 T6`. The installer
(`install/W98SB.INF`, [build.md](build.md) "The installer and the kit")
writes `StaticVxD`, the keys from `Port` to `Mpu` with these values
(`IrqMode` it only removes),
the helper's Run entry and the `BLASTER` line. The settings stay in
SYSTEM.INI because `Get_Profile_*` is the simple way to read them at
`Device_Init`.

The log goes to a 16 KB ring in the shared memory, which the helper
saves. When port E9h reads back E9h, the log also goes to that port.
That is QEMU's debug console, and no PC answers there.

`EvFlags` and `EvBoost` (hex) override the priority event's flags and boost
in Simulate_Int mode, `PmWait` (hex) the flags of the event that waits for
protected mode (section 5). They exist for experiments only.

DOS/4GW programs on a machine with a lot of RAM need the PIF's DPMI memory
set to a fixed value (65535) instead of Auto. Otherwise they stop with
"DOS/16M error: [6] not enough memory to load program". That is a
property of the PIF, not of this driver ([compat.md](compat.md)).

## 7. Helper protocol

The helper opens the driver with `CreateFile("\\\\.\\W98SB")` (the
static VxD answers `W32_DeviceIoControl`). Then
`DeviceIoControl(W98SB_IOCTL_INFO)` returns `struct w98sb_info`: the
interface version and the linear address and size of `struct w98sb_shm`.
The interface version (`W98SB_VERSION`) changes only with the layout of
the shared memory, not with the release version of
`win98/include/version.h`. The memory is in the shared arena
(`_PageReserve(PR_SHARED)`, committed fixed with `PC_USER`). It has the
same address in every process, is readable and writable from ring 3, and
is not paged out, because the VxD writes it at event time.

`struct w98sb_shm` holds: magic and version, `wr` (ring bytes written),
`rd` and `helper` (the helper's position and heartbeat, for diagnosis
only), the log's write position, the emulated resources, statistics
(`stat_*`), the profiling counters, the 256 mixer registers, the log
ring, the ring, and at the end the interrupt counters (`struct
w98sb_diag`). Nothing the helper writes there is something the
emulation depends on.

The interrupt counters are always on and cost a time stamp per request,
delivery and acknowledgement. They sit behind the ring so that a helper
built without them reads everything else where it was. The helper's
`/LOG` prints them as one `vxd: interrupts` line, delays in ms in the
buckets <=1, <=3, <=6, <=12, <=24, <=48 and more:

- block end to the program's acknowledgement (DSP 0Eh/0Fh read), and the
  block ends that came before the previous interrupt was acknowledged,
- request to delivery (VPICD's virtual-interrupt procedure, or the
  priority event in Simulate_Int mode),
- delivery to the handler's IRET (Simulate_Int mode, and mode 1 with
  `Prof=1`),
- in Simulate_Int mode: requests that found the handler still running,
  deliveries while the VM had the IRQ masked in its virtual PIC, while an
  IRQ of higher priority was in service there (`VPICD_Get_IRQ_Complete_Status`,
  0003000Bh, bits 10h and 02h), or one of lower priority (the game's
  non-specific EOI would end that one), and while the VM ran in V86 mode
  (and of those, with a protected-mode program present: 0 since the
  interrupt waits for protected mode),
- in Simulate_Int mode, interrupts held back until a protected-mode
  program was back in protected mode, how long they waited, and how often
  an event that waited for protected mode still found the VM in V86 mode
  (its time-out ran out, or `PEF_Wait_In_PM` is not what we think),
- acknowledgements while a transfer ran but no interrupt was pending, as
  from a handler that ran for an interrupt the emulated card did not
  raise.

The 42 words before the mixer hold the profiling counters (`struct
w98sb_prof`). The VxD counts with the time stamp counter:

- the trapped accesses per class (DSP reset, read data, write/status,
  read status, 16-bit acknowledge, mixer, other SB ports, OPL, MPU, DMA)
  with their total and longest time, and the part spent catching up with
  the transfer,
- the 1 ms time-out,
- the delay from a block's interrupt request to the start of the VM's
  handler (VPICD's virtual-interrupt procedure, or the priority event in
  Simulate_Int mode),
- with `Prof=1`, the handler's run time up to its IRET.

Where CPUID 6 offers APERF/MPERF the VxD reads them (time in C0, the
average clock there), on Nehalem/Westmere models also the core C3/C6
residency MSRs, at most every 100 ms while sound runs. The counters do
nothing until the first `W98SBH /ZERO` (`zero_req`). The VxD notices it
at the DOS program's next trapped access, clears its totals and from
then on counts until Windows ends. `W98SBH /DUMP file` calibrates the
time stamp counter against `timeGetTime()` and writes the report.

The helper's command line is `W98SBH [/WAV file] [/LOG file] [/NODEV]
[/Q ms] [/P ms] [/M ms] [/V dB] [/IDLE ms]`: record the mix to a WAV file,
save the VxD's log and the statistics on exit, do not open a sound device
(the clock then plays the queue as a card would: a pause of the helper
longer than the queue loses that time, as with a card), how much sound
to keep queued in waveOut, how long digital sound waits before the mix
(5 to 300, default 30), the MIDI delay, the make-up gain, how long the
devices stay open without sound (0: always). `W98SBH /STOP`
ends the running instance, `/SAVELOG` makes it write its log at once
and play on (a second named event), `/ZERO` and `/DUMP file` reset and
report the profiling counters. Recording with `/WAV` is for tests, because the file
writes disturb the timing of the DOS box.

## 8. Measured costs and timings

Real-PC numbers: Core i3-540, Windows 98 SE. VM numbers: QEMU with KVM,
one vCPU. The CPU cost and the interrupt delivery are read from the
profiling counters (section 7).

- **CPU cost** on a real PC in a busy Duke Nukem 3D scene, the game set
  to 22 kHz (85 interrupts per second): about 1.2 % of the CPU. That is
  707 trapped port accesses per second at 3.9 microseconds each, the 1 ms
  time-out 408 times per second at 15.5 microseconds, and the game's
  interrupt handler at 29 microseconds per interrupt. The CPU stays in C0
  at its full clock.
- **Interrupt delivery** in the same scene: with `IrqMode` 1 the game's
  handler starts 11.6 ms after the request on average, which is one block
  period at 85 interrupts per second (11.8 ms). With `IrqMode` 2 it
  starts after 0.05 ms. Duke Nukem 3D sounds the same in both. Other
  games do not (section 5).
- **Block length** in Duke Nukem 3D at 44 kHz, 16-bit stereo: 1024 bytes,
  5.8 ms.
- **The 1 ms time-out** comes 10 to 53 ms late at worst in game sessions
  on a real PC, up to 208 ms in one long session.
- **The helper's loop** under a full-screen game on a real PC runs within
  10 ms in 97 to 99 % of its rounds, with a few pauses of 80 to 250 ms.
- **FM** in the VM, 30 s of output at 44.1 kHz, best of five runs:
  Nuked-OPL3-fast (`-O3`) takes 0.52 s for nine busy voices and 0.56 s for
  18, Nuked OPL3 1.8 (`-O2`, at 765ec962) 1.26 s and 1.54 s. The output is
  bit-identical, also for random register values with 4-operator pairs
  switched on and off. It differs only when a program also switches the
  OPL3 mode bit while such pairs are on (`win98/helper/nuked/README.md`).
  On the slow CPUs where it matters most it is not measured.
- **MIDI** with the 40 ms delay on a real PC: 94 to 97 % of the bytes
  leave within 5 ms of their due time. Sent as read, the music's rhythm
  follows the helper's scheduling pauses.
- **Level**: without the make-up gain games sit about 16 dB below
  Windows' own sounds.
- **The helper's delay** in the VM, Duke Nukem 3D's demo loop for 90 s
  with `/NODEV /Q 60` (the clock plays the queue as a card would): the
  helper does not get to run in time 59 to 71 times, 23 to 40 s in all
  (level loads, up to 1.4 s at once). The helper of 0.5.0 then kept
  digital sound at its old limit of 400 ms and FM up to 10 s behind. Now
  digital sound waits 34 to 36 ms on average (30 wanted), 90 % of the
  blocks within 40 ms, at most 345 ms just after such a pause, and FM is
  back within 250 ms of output. The VM's own sound card (Windows' SB16
  driver on QEMU's SB16) plays slower than real time, so its waveOut
  cannot measure a delay.

## 9. Findings that shaped the design

This is how Windows 98 SE behaves, as we saw it in the VM:

- VDMAD's count is the real byte count (programmed value + 1), its address
  the high linear address.
- A VM's read of a virtualised channel's count is answered from the
  physical 8237, its read of the address with the value it wrote. Neither
  follows `VDMAD_Set_Virt_State`, with or without translation. Writing the
  physical 8237's count register moves the count a VM reads, but nothing
  moves the address. That is why W98SB takes over the two ports
  (section 4).
- VDMAD keeps count - 1 in more than 16 bits and a VM's write replaces only
  the low 16: `VDMAD_Set_Virt_State` with count 0 makes the VM's next
  programming read as FFFFxxxxh.
- While the VM writes a channel's registers VDMAD's notification shows
  half-written states.
- `Install_IO_Handler` and `Remove_IO_Handler` work at `Init_Complete`.
- `PEF_Wait_Not_Crit` together with `Time_Critical_Boost` never fires.
- A request cleared in VPICD's EOI procedure loses the interrupt of a
  block that ended while the handler ran.
- Port traps, VDMAD channels 1 and 5 (3 and 7), a shared IRQ 5 (7) and
  shared memory in the shared arena are all granted at `Device_Init` with
  `Undefined_Init_Order` (VDMAD's own init order is later, its services
  work before).
- The helper's FM resync compared only the oldest queued register write
  with the render cursor. After pauses of the helper the cursor and the
  whole queue fell behind together, so FM played up to 10 s late in Duke
  Nukem 3D's demo loop in the VM (the queue holds 4096 writes, about
  20 s), without a resync.
- Mode 2 delivered into V86 mode whenever a DOS/4GW program was running
  real-mode code, and the program's protected-mode handler missed that
  block. On the real PC with Doom and then Comanche 3 on IRQ 5 (both
  crackling in mode 2, clean in mode 1): 175 of 2489 deliveries came in
  V86 mode, and about as many blocks were acknowledged a block or more
  late (99 after 12 to 24 ms, 63 after 24 to 48 ms, 23 later). Mode 1 on
  the same PC and games: 0 in V86 mode. Late acknowledgements alone are
  harmless, mode 1 had 1069 after more than 48 ms. In the VM, Doom's demo
  in mode 2 on IRQ 5 had 11 such deliveries in 90 s and did not crackle
  audibly. Since the interrupt waits for protected mode: 0 deliveries in
  V86 mode to a protected-mode program, 7 and 9 held back per 90 s of
  Doom (most for under 1 ms), 25 and 30 per Duke Nukem 3D run, and an
  event that waited for protected mode never found the VM in V86 mode
  (71 times), which supports 80h as `PEF_Wait_In_PM`. On the real PC
  (Comanche 3, then Doom, mode 2 on IRQ 5): 0 deliveries in V86 mode
  (175 before), 195 held back (192 for under 1 ms, none longer than
  6 ms), never still in V86 mode when the wait ended, acknowledgements
  12 ms or more late 18 (185 before). Comanche 3 played clean, Doom with
  a light crackle left.
- Duke Nukem 3D in mode 2 on IRQ 7 (`IrqMode=2`, the VM, 90 s of its demo
  loop): before the interrupt waited for protected mode, 1 of 3 runs
  ended with "illegal operation" (4 of 6 earlier), with 20 to 40
  deliveries in V86 mode per run. Since, 0 of 3 (the third run's logs
  were lost at its end, its screens show the demo and SBTEST through).
- An IRQ claimed at `Device_Init` is taken before the sound card's driver
  loads: Windows' SB16 driver on the same IRQ then fails (section 5).
- `StaticVxD` takes a full path (Windows' own entries do too, for example
  `C:\WINDOWS\SYSTEM\vfixd.vxd`). A `device=` line naming the same file
  beside it loaded W98SB twice: the second copy trapped no port and got no
  DMA channel, but it still allocated shared memory and claimed the IRQ
  at the first DOS access. Measured in the VM before the `Get_DDB` check.
- `Call_When_VM_Returns` hooks the VM where it is now ("call when the VM
  returns to where it is now", Win95 DDK). Called after `Simulate_Int`,
  it fires at the handler's entry, not at its IRET.
- A DOS box killed while a VxD runs its handler in a nested execution
  block (`Begin_Nest_Exec`, `Exec_Int`) never ends: no
  `VM_Not_Executeable`, and Windows' shutdown waits for it forever.
- Adlib Tracker II detects the OPL by starting timer 1 (80 us) and
  reading the status after 36 status reads and a wait for the VGA's
  retrace (`adt2opl3.pas` `detect_OPL3`, `txtscrio.pas` `WaitRetrace`).
  In a windowed DOS box the retrace wait takes about two reads of 3DAh,
  in QEMU with dumb and precise retrace alike (`FMTEST /R`). The timing
  then rests on 37 trapped reads, about 4 us each on the real PC.
- In mode 2 the VM's virtual PIC never shows the IRQ in service. SBTEST
  reads the in-service register in its handler: mode 1 on IRQ 7, 31 of 31
  interrupts in service (`SBTEST32`: 12 of 12), mode 2 on IRQ 7 and on IRQ
  5, 0 of all. Doom 1.9 (`-playdemo demo1`, 120 s in the VM): mode 1 on
  IRQ 7 and mode 2 on IRQ 5 play its effects (port accesses per interrupt
  1.7 and 2.7), mode 2 on IRQ 7 serves none of 10,611 interrupts (380
  port accesses in all) and records one block looping. On the real PC
  Doom and Comanche 3 played no effects in mode 2 on IRQ 7, with MIDI
  music working, and all games played in mode 1 on IRQ 7.
- Mode 2 without the boost until the IRET: Duke Nukem 3D got 3,000 to
  7,700 interrupts in 90 s instead of about 23,000, with gaps in the
  sound. With it, as many blocks as in mode 1. Measured in the VM with
  Duke's demo loop, the box killed after 90 s, then SBTEST in a new box
  (PASS every time).
- Device Manager writes `CSConfigFlags=1` under
  `Config\0001\Enum\ROOT\<device>\0000` for "Disable in this hardware
  profile" and deletes the `Enum` key and the driver key for Remove,
  then asks for a restart. A root device made from the registry alone,
  with `DevLoader=*CONFIGMG` and no `LogConfig`, runs without a problem
  code ("This device is working properly"). Measured in the VM.

## 10. Decisions

Why W98SB is shaped the way it is. A new decision is appended as a row.

| Decision | Reason |
| --- | --- |
| **A VxD of our own** for Windows 98 DOS prompts. | A VxD owns the ports, DMA and IRQ virtualisation of every DOS VM, so games run from the desktop with any sound card Windows has a driver for. Emulators for pure DOS need a memory manager Windows 98 cannot start on (section 1). |
| **A Device Manager entry with no resources, honoured at the next start** (Disable, Remove). | It shows the user what is installed and gives a familiar off switch. Resources would show the shared IRQ as a conflict. A VxD loaded by the entry itself would need its settings from the registry, another moment than `Init_Complete` for the DMA ports, and clean unloading (open-points.md). |
| **A static VxD**, loaded at Windows' start from the registry (`StaticVxD`). A `device=` line still works, and a second copy unloads itself. | The ports and the DMA channels are claimed during initialisation, before a DOS VM exists (section 2). The IRQ is claimed later (the row on the IRQ below). |
| **A Win32 helper plays the sound.** The VxD leaves the real card alone. | The output goes through Windows' own drivers like any program's. The emulation's timing depends on the PC's timer only, not on the helper (section 4). |
| **waveOut, not DirectSound.** | No focus rules (a full-screen DOS box has the focus, not the helper), and every driver offers it. |
| **Nuked OPL3 for FM**, as Nuked-OPL3-fast, compiled into the helper unmodified (LGPL 2.1 or later). | An exact OPL3 emulation, in 0.36 to 0.45 of the original's time with the same output (section 8). The helper's source is public, as the LGPL asks. |
| **The DMA channels' address and count ports are W98SB's**, taken from VDMAD at `Init_Complete`. | VDMAD answers a VM's reads from the physical 8237 or with the value written, and the Apogee Sound System computes its mixing page from the address register (sections 4 and 9). |
| **Mixer reset with voice and FM at full, a 12 dB make-up gain with a soft limiter** (`/V`). | A game that does not set the mixer at all (Comanche 3) was nearly silent, and games sat about 16 dB below Windows' own sounds (section 8). |
| **MIDI bytes are sent 40 ms after their time stamp** (`/M`). | Sent as read, the music's rhythm follows the helper's scheduling pauses. With the fixed delay 94 to 97 % of the bytes leave within 5 ms of their due time (section 8). |
| **MIT license** for the repository's own code and documents. | The project is meant to be used and changed freely. Nuked OPL3 keeps its LGPL. |
| **Mode 1 only by default, no automatic fallback** (`IrqMode=0`: VPICD's shared virtual IRQ, or no interrupt and a clear log message when the IRQ is taken). Mode 2 (`Simulate_Int`) only with `IrqMode=2`, as an experiment, documented here and not in the user documents. | Mode 1 is VPICD's own path and played every game tried on a real PC, also on a PCI sound card's shared IRQ. Mode 2 on a real PC: Doom and Comanche 3 ignore it on IRQ 7, Doom still crackles lightly on IRQ 5, FastDoom crashed in it with loud noise. A free IRQ is an easier fix for the user than a half-working emulation (section 5). |
| **The helper keeps its delay where it belongs**: digital sound 30 ms before the mix, FM 20 ms after its time stamp, an excess drained 2 % faster up to 70 ms and skipped beyond, the same rule for both. | A pause of the helper used to leave its backlog for the rest of the session: 200 to 500 ms between picture and sound in Duke Nukem 3D on a real PC with `IrqMode=2`. A skipped burst is better than sound that comes late, and the same rule keeps digital sound and FM together (section 4). |
| **The helper's queue defaults to 60 ms** (`/Q`). | No bursts with a PCI sound card's driver, and less delay than 100 ms. Drivers with a large DMA buffer need `/Q 200`. |
| **The helper closes its sound devices when idle** (`/IDLE`, 3 s, MIDI 30 s). | With the stream always open, a hung Windows left the card looping its last buffer as noise for hours (section 4). |
| **The IRQ is claimed when a DOS program first uses the card**, not at `Device_Init`. | Claimed early, it made a sound card driver on the same IRQ fail. Claimed late, the real card keeps its IRQ, and W98SB shares it or, when the driver does not share, leaves it and asks for another IRQ (section 5). |
| **Mode 2 delivers like VPICD, without waiting in ring 0** (`Call_When_VM_Returns`, then `Simulate_Int`, in service until the IRET, boosted until then). | `Simulate_Int` alone let DOS/4GW games' handlers be interrupted until DOS/4GW's stack overflowed. A nested execution block (`Exec_Int`) played correctly, but a DOS box killed during the handler never ended and Windows could not shut down (sections 5 and 9). |
| **In mode 2 a protected-mode program's interrupt waits until the VM is back in protected mode** (`PEF_Wait_In_PM` and the 1 ms time-out). | Delivered in V86 mode it runs the real-mode routine, the program misses the block and its sound crackles (Doom, Comanche 3). Switching the VM to protected mode as VPICD does needs a nested execution block, which section 9 rules out. |
| **An OPL timer also runs out after its share of status reads** (2.5 us each, `OPL_READ_TICKS`), not only after its real time. | Programs time the wait with status reads and the VGA's retrace, which VMs and windowed DOS boxes fake. Adlib Tracker II was reported not to find the OPL in VMware. On a real PC the real time still decides. |
| **No game port emulation.** | DOS games in a DOS box reach the joystick through Windows' own joystick support. |
