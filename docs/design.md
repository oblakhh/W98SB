# How W98SB works

How W98SB works inside, for anyone who wants to understand or change it.
It goes from the big picture (a driver that pretends to be the card, a
helper that plays the sound) down to the Windows 98 services it relies
on, the timing and the measurements behind the design. Code comments
point here by section number and heading, so sections keep their numbers
and names, and new sections are appended. If you just want to use W98SB,
the root `README.md` is the better start. What is still unsolved is in
[open-points.md](open-points.md).

## 1. Goal and scope

You start a DOS game in a **Windows 98 SE DOS prompt**, and it finds a
Sound Blaster 16. That holds for V86 programs and for DPMI clients such
as DOS/4GW, which there run on Windows' own DPMI host. The game gets

- a Sound Blaster 16: DSP 4.05 with 8- and 16-bit, single-cycle and
  auto-initialise DMA playback, ADPCM playback (section 17), the SB16
  mixer including the interrupt status register 82h,
- OPL3 FM at 388h-38Bh (and the card's own 220h-223h, 228h-229h),
- an MPU-401 in UART mode at 330h-331h,

while the real sound card stays with its normal Windows driver. Nothing
in the DOS box reaches the real card. The emulation hands sample data,
FM register writes and MIDI bytes to a Windows program, and that program
plays them through the Windows sound system like any other application.

Not in scope:

- recording (the DSP's input commands are accepted and deliver silence),
- the ASP/CSP,
- the game port at 201h (DOS programs reach a joystick through Windows'
  own joystick support, [compat.md](compat.md) "Joysticks"),
- pure DOS.

Small things a real card does and this one does not, none of them needed
by a game we know: the IRQ and DMA settings cannot be changed through
mixer registers 80h and 81h, DSP command E2h takes its byte and writes
nothing through DMA, and the DSP never reads as busy at 2xCh.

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
     count ports ours), interrupt (VPICD), -------+
     1 ms time-out (VMM, VTD)
```

One thing the picture leaves out: where the sound card's driver has
DirectSound hardware buffers, the digital sound takes a shorter way.
The VxD writes it straight into a buffer the helper lends it, and only
FM and MIDI go through the ring (section 11). The helper then plays FM
through a DirectSound buffer of its own instead of waveOut (section
12).

There are four parts, each with its own toolchain:

| Part | Where | Built with | Runs in |
| --- | --- | --- | --- |
| `W98SB.VXD` | `win98/vxd/`, `win98/core/` | Open Watcom `wcc386`/`wlink`, `tools/lefix.py` | ring 0, static VxD |
| `W98SBH.EXE` | `win98/helper/` | MinGW (`i686-w64-mingw32-gcc`), no CRT | System VM, Win32 |
| `W98SBUI.DLL` | `win98/devmgr/` | Open Watcom `wcc`/`wrc`/`wlink`, 16-bit | Device Manager (section 13) |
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
but it costs more (section 10).

The Sound Blaster itself (`sbcore.c`) is portable C with a fixed
interface to its environment (`sbcore.h`: `sbh_dma_read`, `sbh_irq`,
`sbh_out`, `sbh_wake`). The VxD is one environment, and
`win98/tests/test_sbcore.c` on the host is another (`make test`). That
way the DSP's protocol and the timing rules are checked without a VM.

There is one emulated card. It belongs to the DOS VM that last touched
its ports (the *owner*). When another VM touches them, the running
transfer stops and ownership moves. When the owner ends
(`VM_Not_Executeable`), the state is released. I/O from the System VM
goes to the real ports. The one exception is a switch that is off by
default (the Settings page's "Emulate OPL3 chip for Windows games"):
with it the System VM's accesses to the FM chip's ports 388h-38Bh reach
the emulated chip (section 16).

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
  (transcribed from the 3.1 DDK's VMM.INC, with line references):
  service numbers and the I/O type values.
- **VM**: seen working in the VM.
- **wine**: Wine's `include/prsht.h` (the property sheet's message and
  notification numbers) and `dlls/krnl386.exe16/krnl386.exe16.spec` (the
  16-bit KERNEL's registry functions and their arguments).
- **win98**: read from Windows 98 SE's own files in the test VM: the
  registry's `EnumPropPages` values, the export tables of `KRNL386.EXE`
  and `COMMCTRL.DLL`, and how `SERIALUI.DLL` (the serial ports' page)
  calls them.

A service is called with `int 20h; dw service; dw device`. A number in
parentheses after vmd is the service's decimal number in that header.

### VMM (device 0001h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `Get_VMM_Version` | 0000h | -> AH major, AL minor version (040Ah: Windows 98) | doslib, VM | the timer fix looks for the VTD it knows |
| `Get_Cur_VM_Handle` | 0001h | -> EBX | RBIL, vmd | |
| `Get_Sys_VM_Handle` | 0003h | -> EBX | RBIL, vmd, VM | I/O from the System VM is passed through, or answered by the emulated FM chip (section 16) |
| `Set_Global_Time_Out` | 003Ch | EAX ms, EDX ref, ESI callback -> ESI handle | RBIL, vmd, ddk31, VM | the 1 ms tick while a transfer runs |
| `Cancel_Time_Out` | 003Eh | ESI handle | RBIL, vmd | |
| `Get_System_Time` | 003Fh | -> EAX ms | RBIL, vmd | log, statistics |
| `_LinPageLock` / `_LinPageUnLock` | 0063h / 0064h | C: page, pages, flags -> nonzero. Also takes the pages of a DirectSound buffer above 2 GB, a software buffer in the VM and a hardware buffer on a real PC, and unlocks them from a time-out | RBIL, vmd (99, 100), VM, a real PC | the DMA buffer's pages stay present, and those of the direct path's buffer (section 11) |
| `Hook_V86_Fault` | 007Fh | EAX fault number, ESI handler -> ESI the previous handler, carry: not installed. The handler: EBX VM, EBP client registers, interrupts disabled. It returns near when it handled the fault and jumps to the previous handler with every register as it came otherwise | doslib (the 128th service), ddk95, VM | fault 1, the debug exception: the instructions counted after a short block's command (section 4) |
| `Hook_Device_Service` | 0090h | EAX device ID << 16 \| service, ESI hook procedure -> carry: not hooked. The procedure is entered as the service is and reaches the handler before it through a variable. See "Hook procedures" below | doslib, ddk95 ("Hook_Device_Service", "Hook procedures"), win98 (VTD hooks two services this way), VM | the timer fix (section 15): `VTD_Get_Real_Time`, `Update_System_Clock`, `VTD_Adjust_VM_Count` |
| `Update_System_Clock` | 00C0h | ECX milliseconds that have passed. VTD calls it at its interrupt and from `VTD_Update_System_Clock`. Not called by W98SB, hooked | doslib, win98 (VTD at 1027Ch), VM | the timer fix: Windows' millisecond clocks |
| `Hook_PM_Fault` | 0080h | as `Hook_V86_Fault`, for the faults of a VM's protected-mode program | doslib, ddk95, VM | the timer fix: fault 0Dh, with `Hook_V86_Fault` |
| `_SelectorMapFlat` | 006Eh | C: VM, selector, 0 -> the selector's base address, -1: none | doslib, VM | the timer fix: where a protected-mode program's instruction is |
| `Simulate_IO` | 0094h | jump with the I/O callback's registers | RBIL, vmd (148), ddk31 | word and string I/O broken into bytes |
| `Install_IO_Handler` | 0096h | ESI callback, EDX port. Carry: taken. Callback: EAX data, EBX VM, ECX type, EDX port, EBP client registers -> EAX. Windows 95: also after initialisation (ddk95). The port is trapped in every VM, the System VM included: a 16-bit Windows program's access comes to the callback with the System VM's handle (VM: section 16) | RBIL, vmd (150), ddk31, ddk95, doslib (types), VM | the port traps |
| `Remove_IO_Handler` | 0116h | EDX port. Carry: none installed | RBIL, vmd (278), ddk95 (S31F8), VM | VDMAD's handlers of our channels' address and count ports |
| `Get_Profile_Decimal_Int` / `Hex_Int` | 00ABh / 00AFh | EAX default, ESI section, EDI key -> EAX | RBIL, vmd (171, 175), ddk31, VM | SYSTEM.INI `[W98SB]` |
| `Get_DDB` | 0146h | EAX device ID (0: by name), EDI the 8-character name padded with blanks -> ECX the first DDB of that name, 0: none | VM (section 9) | a second copy of W98SB unloads |
| `_RegOpenKey` / `_RegCloseKey` / `_RegQueryValueEx` | 0148h / 0149h / 0151h | C: Win32's arguments -> 0 or an error code. During initialisation only `HKEY_LOCAL_MACHINE` and `HKEY_DYN_DATA` are there | ddk95, VM (section 9) | the Device Manager entry: gone or disabled |
| `_PageReserve` | 011Dh | C: `PR_SHARED`, pages, flags -> address | RBIL, vmd (285, flags), VM | the shared memory |
| `_PageCommit` | 011Eh | C: page, pages, `PD_FIXEDZERO`, 0, `PC_FIXED\|PC_WRITEABLE\|PC_USER` | RBIL, vmd (286, flags, its `vxd_halloc.c` uses the same pair), VM | the shared memory |

Constants:

- I/O types `Byte_Input` 0, `Byte_Output` 4 (doslib).
- Control messages `Device_Init` 1, `Init_Complete` 2, `System_Exit` 5,
  `VM_Not_Executeable` 0Bh, `VM_Suspend` 0Dh, `Set_Device_Focus` 0Fh
  (EBX the VM, EDX a device ID or 0 for every device),
  `W32_DeviceIoControl` 23h (vmd).
  `W32_DeviceIoControl` comes with ESI pointing at the call's
  parameters (ddk95 `DIOCPARAMETERS`: the control code at offset 0Ch,
  the buffers after it, the caller's process at 2Ch). Code 0 is the open,
  code FFFFFFFFh (`DIOC_CLOSEHANDLE`) the close. Windows also sends the
  close when the program that held the handle is ended from outside,
  with the same process value as its earlier calls (VM: section 11).
- The VM control block's `CB_High_Linear` at offset 4 and
  `CB_Client_Pointer` at offset 8 (vmd `VMCB_t`).
- Hook procedures. Windows 95 and later want a hook procedure to
  begin eight bytes before its entry: a short jump over them (EBh 06h)
  and an indirect jump (FFh 25h) through a variable, into which VMM
  itself writes the handler that was there before (ddk95 "Hook
  procedures": the `HOOK_PROC` attribute, and "never attempt to modify
  the value yourself"). The bytes are those of VTD's own hook on a
  DOSMGR service (win98: 60163h in the VM's VTD). The hook is called
  with the service's registers and keeps every register and flag the
  service keeps. Unhooking is for VxDs that unload, which W98SB does
  not.
- The client registers (`Client_Reg_Struc`): the eight PUSHAD registers,
  the error code, EIP, CS, then `Client_EFlags` at offset 2Ch (ddk31).
  The trap flag (100h) set there makes the VM raise fault 1 after each
  instruction, and bit 17 says V86 mode (VM).

### VPICD (device 0003h)

| Service | No. | Convention | Sources | Use |
| --- | --- | --- | --- | --- |
| `VPICD_Virtualize_IRQ` | 0001h | EDI descriptor -> EAX handle, carry: refused | RBIL, vmd, ddk31, VM | shared virtual IRQ |
| `VPICD_Set_Int_Request` | 0002h | EAX handle, EBX VM | RBIL, vmd, ddk31, VM | block end |
| `VPICD_Clear_Int_Request` | 0003h | EAX handle, EBX VM | RBIL, vmd, ddk31, VM | acknowledge, and at the start of the simulated interrupt |
| `VPICD_Get_Complete_Status` | 0005h | EAX handle, EBX VM -> ECX | RBIL, vmd, ddk31 | log only |
| `VPICD_Get_IRQ_Complete_Status` | 000Bh | EAX IRQ, EBX VM -> ECX. 02h: in service in the VM's virtual PIC, 10h: masked there | VM | a counter: the game's handler started while IRQ 0 was in service |

The hardware interrupt procedure is entered with
interrupts off and may call only services that are callable at interrupt
time (ddk31 `VID_Hw_Int_Proc`).

`VPICD_IRQ_Descriptor` (IRQ, options, five procedure addresses, IRET
time-out, reference): vmd `vpicd.h`, ddk31. `VID_IRET_Proc` is entered
when the simulated interrupt's handler returns, with carry set when the
time-out (ms) ran out first (ddk31, ddk95 "Using the VID_IRET_Proc
Callback", VM: it comes with `VPICD_OPT_CAN_SHARE`, for V86 and for
protected-mode handlers). `VPICD_OPT_CAN_SHARE` is 2.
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
| `VTD_Begin_Min_Int_Period` / `End` | 0003h / 0004h | EAX ms. Carry: refused. It holds only while no DOS program has programmed the timer (section 15) | RBIL, ddk31, VM | 1 ms timer interrupts while a transfer runs |
| `VTD_Get_Real_Time` | 0007h | -> EDX:EAX, 1/1193182 s. It loses time and steps back while a DOS program handles the timer (section 15) | RBIL ("840 ns units"), ddk31, VM | the measure for the time stamp counter's rate, and the clock without one |

`VTD_Get_Real_Time` is also hooked (the timer fix), and so is
`VTD_Adjust_VM_Count` (0009h: RBIL has the number and the name, no
document we have describes it). What it is comes from the VM's VTD
(win98): the ninth entry of its service table is a bare return, and
VTD's handler of port 40h calls it with the count a VM has just written
in EAX (0 for 65536) and the VM in EBX, and goes on with what comes back
in EAX. VTD's device ID 0005h, version 4.0 and 18 services are read
from its DDB there. The keyboard's device ID 000Dh is from RBIL's list
of VxD IDs.

The CPU's time stamp counter (`RDTSC`, EDX:EAX, CPUID leaf 1 EDX bit 4,
CPUID itself by the ID bit of EFLAGS) is from Intel's instruction
reference, and `LSL` (a selector's limit, the zero flag set when it has
one) too. The timer chip's counter latch command (00h to port 43h, two
reads of port 40h) and control word (34h: counter 0, both bytes, mode
2) are from the 8254's data sheet.

### Device Manager's pages (16-bit setupx and COMMCTRL)

What `W98SBUI.DLL` relies on (section 13). All of it is 16-bit code with
the Pascal calling convention and far pointers.

| What | Fact | Source |
| --- | --- | --- |
| who gives the pages | Device Manager builds a default property sheet and then asks the providers for more pages. A provider exports a function, usually called `EnumPropPages`, which gets the address of the device's `DEVICE_INFO`, the address of a callback and a 32-bit value. It makes each page with `CreatePropertySheetPage` and hands it to the callback with that value. It returns TRUE for the sheet to be shown. | ddk95 ("Custom Property Page Providers", "User Requests for Properties") |
| how a provider is named | the string value `EnumPropPages` = `file,function` in the device's driver key (`Services\Class\<class>\<nnnn>`) or in the class key. A path in front of the file works. | win98 (the keys of Windows' own devices, for example `sysclass.dll,PCIEnumPropPages`), VM (`C:\W98SB\W98SBUI.DLL,EnumPropPages`) |
| 16-bit | `SYSDM.CPL` (Device Manager), `SETUPX.DLL` and every provider Windows 98 SE names (`SYSCLASS.DLL`, `SERIALUI.DLL`, `NETDI.DLL`, `IOSCLASS.DLL`, `MSPCIC.DLL`) are NE files. No 32-bit provider is named anywhere in the registry. | win98 |
| `EnumPropPages` | far Pascal, 12 bytes of arguments: the `DEVICE_INFO` pointer, the callback, the value. The callback takes the page (4 bytes) and the value (4 bytes) and returns a BOOL in AX. | win98 (`SERIALUI.DLL` ordinal 2 ends with `retf 12` and calls the callback that way) |
| `CreatePropertySheetPage` | `COMMCTRL.160`, one far pointer to a `PROPSHEETPAGE`, returns the page in DX:AX. `COMMCTRL.159` is `PropertySheet`, `.161` `DestroyPropertySheetPage`. | win98 |
| `PROPSHEETPAGE` | 38 bytes: `dwSize` (4), `dwFlags` (4), `hInstance` (2), the template (4), the icon (4), the title (4), the dialog procedure (4), `lParam` (4), the callback (4), the reference count's address (4). With flags 0 the dialog's caption is the tab's name. | win98 (`SERIALUI.DLL` fills it: size 26h, the instance at offset 8, the procedure at 22), wine (the members' order) |
| notifications | `WM_NOTIFY` is 4Eh, and the notification's code is the word at offset 8 of the header `lParam` points to. `PSN_APPLY` is -202 (FF36h). The page answers through `DWL_MSGRESULT` (offset 0). `PSM_CHANGED` is `WM_USER`+104, sent to the page's parent. Device Manager's sheet has OK and Cancel and no Apply button. | wine (the numbers), win98 (the offset: `SERIALUI.DLL` compares the word at 8 with FF36h), VM |
| the registry | the 16-bit KERNEL has `RegOpenKey` (217), `RegCreateKey` (218), `RegCloseKey` (220), `RegQueryValueEx` (225) and `RegSetValueEx` (226), with the Win32 functions' arguments, 32-bit key handles and `HKEY_LOCAL_MACHINE` = 80000002h. | win98 (the ordinals, and `SERIALUI.DLL` imports them), wine (the arguments) |

## 4. Data path and timing model

**The rule**: the emulated card's time is the card's clock, the CPU's
time stamp counter in the unit of `VTD_Get_Real_Time` (section 15). How
far a transfer has got, what the DMA count reads and when the block-end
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
- A single-cycle block shorter than 1 ms ends 32 instructions after
  the DSP command that starts it. Drivers test the card with a block of
  one byte and wait for its interrupt in a short counted loop that
  touches no port (section 9): no time-out is fine enough for that, and
  an interrupt within the command comes before the driver has cleared
  its flag. So the VxD sets the trap flag in the VM's flags, counts the
  debug exceptions (`Hook_V86_Fault`), clears the flag at the 32nd and
  ends the block there. If the trap flag gets lost on the way, the block
  ends by the clock as any other. A copy of the flags the program saved
  inside those 32 instructions can bring the trap flag back later, so
  for 2 s the VxD clears it again. This is for V86 mode. A
  protected-mode program's short block ends within the command. Two
  cases are not covered, and no program is known for either. A
  protected-mode program whose test clears its flag after the command
  misses the interrupt. And a program that restores flags saved inside
  the 32 instructions more than 2 s later runs on with the trap flag
  set, very slowly.
- A poll that comes late catches up: all blocks that ended meanwhile are
  consumed (up to 8 interrupts are owed). How much of the lost time the
  card makes up for depends on the DMA buffer. With a buffer that plays
  in a loop (auto-initialise) it is half a lap of that buffer, at
  least 25 ms and at most 250 ms (`SB_HOLE_MIN_MS`, `SB_HOLE_MAX_MS`).
  Without one it is 250 ms. For the time beyond, the card stood still:
  neither the time-out nor a port access came, so nothing ran, the
  program neither, and a card that made up for all of it at once could
  be ahead of a program that fills the buffer behind the play position
  (section 9, Epic Pinball). Half a lap, because such a program has
  one lap as its reserve and has used a part of it since it last ran.
  A long buffer gets all the time back, which a program needs that
  keeps its own clock (section 9, King's Quest VI). The helper's log
  counts those polls and their time (`the card stood still ...`).
- **What a program reads as the DMA position is what has been taken.**
  Every trapped port access, the DMA address and count ports included,
  first polls, which takes the sound up to that moment out of the DMA
  buffer. The address and count it then returns are the channel's own
  position after that. So a program never sees a position ahead of what
  the card has read. Nothing in an auto-init transfer waits for the
  interrupt or its acknowledgement.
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
  between the low and the high byte returns the low byte twice, and
  Duke Nukem 3D crashes. A program that reads a single byte of an
  address or count would get the bytes swapped until its next mask or
  mode write. No such program is known.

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
  real PC comes up to 53 ms late in game sessions. A later one makes a
  short gap instead of delaying all the sound for the rest of the session.
- OPL writes drive a software OPL3 (Nuked OPL3 in its faster version
  Nuked-OPL3-fast, LGPL 2.1 or later, compiled into the helper) 20 ms
  after their time stamps.
- MIDI bytes wait in a queue and are assembled into messages for
  `midiOut` (Windows' default MIDI output) 40 ms after their time stamps
  (`/M ms`).
- "Now" for the MIDI delay is the VxD's clock, which the helper asks for
  (`W98SB_IOCTL_DS_TIME`). Should that fail, the VxD's clock is related
  to `timeGetTime()` by the largest "time stamp minus time read" seen in
  the last two 2-second windows. A byte cannot be read before it is
  written, so the bound approaches the true offset from below and
  follows a slow drift.
- The mix is scaled by the SB mixer's master, voice and FM volumes (the
  mixer registers are in the shared memory) and, when the user chooses
  it, raised by the volume boost (section 13, or `/V dB`), with a soft
  limiter above -2.5 dBFS.
- It goes to `waveOut` in blocks of 10 ms with a target queue of 60 ms
  (`/Q ms`). A driver that plays from a large DMA buffer needs about
  200 ms: Windows' ISA SB16 driver in the VM plays in bursts below that.
- The sound devices are open only while a DOS program uses the card.
  waveOut opens with the first PCM record or OPL write and closes when
  nothing has played for 3 s (`/IDLE ms`) and the queue has run out.
  midiOut opens with the first MIDI byte and closes after 30 s without
  one. A stream that stays open keeps the card's DMA running, and a
  Windows that hangs then leaves the card looping its last buffer as
  noise.
  Opening takes a few tens of ms with most drivers, but up to a second on
  a real PC with the WDM driver WDMHDA. When it takes longer than 50 ms,
  the sound that arrived meanwhile is skipped at once, so a game starts
  with a short silence there and is on time from then on. The same
  happens when a round of the helper comes 100 ms later than its queue
  lasts, even if the driver has not marked all blocks as played yet. The
  log says how long the longest opening took. Nothing opens before a DOS
  program uses the card, except with `/IDLE 0`. Opening with each new DOS box would spare the
  silence, but Windows makes a DOS box for every console program, too,
  and the sound card would be held and its driver kept busy for programs
  that play nothing.
- Why waveOut: it has no focus rules (a full-screen DOS box has the
  focus, not the helper) and works on every driver. Where the driver
  has DirectSound hardware buffers, the digital sound leaves this path
  and the VxD writes it into such a buffer (section 11), and the
  helper's mix goes into a second one instead of waveOut's queue
  (section 12).
- **The delay** from the game to the speaker: the game's own DMA buffer
  (its business), then for digital sound the FIFO (30 ms, `/P`), for FM
  the 20 ms after the time stamp, for MIDI `/M` (40 ms) and the MIDI
  synthesizer. Digital sound and FM then go through the waveOut queue
  (`/Q`, 60 ms) and the sound card driver's own buffer. On the direct
  path digital sound has none of these: it plays about 15 ms after the
  card would have played it (section 11). FM in a DirectSound buffer
  plays about 33 ms after its register writes (section 12).
- **Keeping the delay there** (`win98/helper/latency.h`). When the
  helper does not get to run for longer than the waveOut queue lasts (the
  System VM runs in the background of a full-screen DOS VM, in time slices
  of tens of ms, and a time-critical DOS VM can hold it off longer), the
  sound card runs dry. That time is lost for the output, while the game
  goes on. Afterwards the FIFO holds the backlog, and the FM render cursor
  lags its time stamps by the same amount. Input and output then run at
  the same rate, so by itself that delay stays for the rest of the
  session. So each path measures its delay once per 250 ms of output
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
  come together). More than 70 ms goes at once: the FIFO drops it, the
  FM cursor jumps. Digital sound and FM follow the same rule with the
  same numbers, so neither moves against the other. The helper's `/LOG`
  shows both delays.
- **The queue grows by itself** (`win98/helper/waveq.h`). How much a
  driver needs queued differs, and the helper cannot ask. With WDMHDA
  Windows takes blocks early and hands them back late, so
  the card can run out of sound although the helper always comes in time
  and never finds the whole queue played. A gap shows in the time: a
  card that plays without a break finishes 10 ms of blocks in 10 ms. So
  the helper compares the blocks finished with a clock (the CPU's
  counter where the VxD trusts it, else `timeGetTime`). The lag between
  them swings, but its smallest value per 250 ms stays the same, and a
  gap raises it for good. A growth of 7 ms or more that two windows show
  is a gap. After two windows with gaps within 4 s the queue grows by
  20 ms, up to 200 ms, and the digital sound's reserve before the mix by
  10 ms, because such drivers also take sound in lots. Gaps of a round
  that came later than the queue lasts do not count: a longer queue is
  not the cure for a rare hold-off. When the DOS box that uses the card
  closes (the VxD counts these in `vm_ends`), the queue and the reserve
  go back to their first length, because the next game may do with less:
  with the same driver Doom stays at 80 ms where Duke Nukem 3D goes to
  140 ms. From then until the next game's first sound the helper does not
  look for gaps: it still plays silence for a few seconds, whose gaps
  nobody hears and which would make the queue grow again. Games started
  one after the other from one DOS prompt share the grown queue. `/Q`
  keeps it fixed. A single gap of one block after 20 calm seconds looks like the drift of the two clocks and is not
  counted. The helper's log has the gaps and the growth in the line
  `helper: waveOut's gaps by the clock`, and the page shows the grown
  figure. In the test VM, 50 s of Duke Nukem 3D with Balanced: through a
  WDM driver on QEMU's HD Audio the recording has 644 short silences
  with the queue kept at 60 ms and 4 to 7 with the growing one, which
  ends at 120 ms. Windows' own SB16 driver, which plays in bursts, is
  silent for 18 of 52 s with 60 ms, for 1.5 s with the growing queue
  (200 ms at the end) and for 1.2 s with `/Q 200`. On a real PC with
  Intel HD Audio and a WDM driver, 380 s of Duke Nukem 3D have gaps in 4
  windows once the queue has grown to 120 ms, and 545 s of Doom in 2 with
  80 ms. Creative's WDM driver for the Audigy, on the compatible path in
  the same PC, needs less: 109 s of Epic Pinball and Duke Nukem 3D have
  gaps in 4 windows, and the queue grows once, to 80 ms.
- The two clocks drift (the emulated card's clock for the SB, the sound
  card's crystal for the output). A sound card slower than the emulated
  card's clock fills the FIFO slowly, and the 2 % drain takes it out. A
  faster one empties it, which ends in a short gap and 30 ms of new
  buffer.

## 5. The interrupt

You cannot count on the SB's IRQ (default 5) being free: on a PCI
machine IRQs 5 and 7 are commonly taken by PCI devices. Luckily the
virtual interrupt of a DOS VM does not need the physical line at all.
W98SB asks VPICD for a **shared virtual IRQ**: `VPICD_Virtualize_IRQ`
with `VPICD_OPT_CAN_SHARE`. VPICD then keeps the VM's view of that IRQ
consistent: the request waits while the VM has interrupts off, has the
IRQ masked in its virtual PIC, or has a higher IRQ in service, and the
VM's EOI ends it. The hardware interrupt procedure returns carry set,
so the line's real interrupts go to its other owners. The request is
dropped when VPICD starts the simulated interrupt (`VID_Virt_Int_Proc`):
the virtual PIC is level-triggered and would interrupt again after the
EOI, while an SB pulses its line once per block. There is no EOI
procedure, because dropping the request there too loses the interrupt
of a block that ends while the handler runs. While a request stays
unacknowledged, each further block end repeats it. This works when the
IRQ has no other owner, or when every other owner also allows sharing.
An SB IRQ that a real device also raises works and leaves the device
alone.

**A request waits for the handler's IRET** (`VID_IRET_Proc`, always
registered, with a time-out of 100 ms). VPICD looks at a request when
it is set and at the VM's EOI. One that is set while the handler still
runs, it takes and then leaves lying until the next call. So once a
single interrupt comes a block late, the acknowledgement in the handler
sets the request for the block that ended meanwhile right there, and
the game gets it only with the request of the block after that. Every
interrupt is then one block late for the rest of the transfer, which a
game that refills its buffer in the handler cannot take. So the VxD
notes when VPICD starts the handler (`VID_Virt_Int_Proc`) and when the
handler returns. A block end or an acknowledgement that asks for an
interrupt in between is remembered and requested in the IRET procedure,
where VPICD acts on it at once. This is the documented way for a
handler that goes on after its EOI (ddk95, "Using the VID_IRET_Proc
Callback").

Counted in the VM at both procedures: `VID_IRET_Proc` comes for every
simulated interrupt on a shared IRQ and never by its time-out, for a
V86 handler (1705 of Epic Pinball's) and for protected-mode handlers
(14,639 of Duke Nukem 3D's, 3471 of FastDoom's). With the hold, Duke
Nukem 3D's demo loop acknowledges 13,573 of its 14,800 blocks of 5.8 ms
within 1 ms, against 2 without it, and FastDoom 1.3.0's 3232 of 3500,
against none. Epic Pinball in play (about 1700 blocks of 64 ms) has 8
acknowledgements more than 48 ms after the block end, against 951 to
1360.

**A watchdog** makes a request again that VPICD has had for 20 ms
without starting the handler, outside a handler of ours. The log counts
it (`vxd: interrupt requests held until the handler's IRET ..., made
again by the 20 ms watchdog ...`): 18 to 32 times in those runs. The
20 ms are long on purpose: a repeat after 3 ms asks a second time for
nearly every interrupt, and on a real PC Epic Pinball then plays in
jerks.

Two other ways do not work. Keeping the request up until the
acknowledgement, a level as a card's line is, makes VPICD start the
handler again at its EOI when the acknowledgement comes after it, as
Epic Pinball's does. Requesting a little before the block end gives a
game that reads the DMA address in its handler (the Apogee Sound
System) a position before the boundary.

**When the IRQ is claimed.** Not at `Device_Init`, but when a DOS
program first touches the card's ports. A sound card's own driver loads
after the static VxDs and virtualizes its IRQ, often without sharing.
If W98SB had claimed that IRQ first, VPICD would refuse the driver and
the real card would go silent, while the emulated SB passed every test.
Claimed late, W98SB shares the IRQ with a driver that shares, and
otherwise leaves it alone: it raises no interrupt, and the log says
`irq: IRQ 5 is taken by a driver that does not share it` and asks for
another IRQ. The real card always keeps its IRQ. Measured in the VM
with Windows' SB16 driver (a VxD, IRQ 5, not shared) and W98SB at 240h
on IRQ 5: with the IRQ claimed at `Device_Init` the SB16 driver fails.
Claimed late, the SB16 driver plays and W98SB logs that the IRQ is
taken. A real PC's PCI sound card driver (IRQ 5) shares, and there
W98SB shares the card's IRQ with every game tried. The VxD's log names
what it got (`irq: IRQ 5 by VPICD virtual IRQ (shared)`).

**Delivering the interrupt without VPICD** would work beside a driver
that does not share: a priority VM event that calls `Simulate_Int`
needs no claim on the IRQ. It was tried and is not in the code, for
these reasons:

- The VM's virtual PIC is VPICD's, and it shows an IRQ in service only
  for the IRQ's owner. A handler that reads the in-service register to
  tell a spurious interrupt from a real one ignores an interrupt
  delivered this way: Doom and Comanche 3 play no effects on IRQ 7. The
  VM's mask for the IRQ is not honoured either.
- `Simulate_Int` in V86 mode runs the real-mode routine. A DOS/4GW
  program that happens to run real-mode code misses that block in its
  protected-mode handler, and its sound crackles.
- Plain `Simulate_Int`, with nothing that holds the next interrupt back
  until the handler's IRET, lets a DOS/4GW handler be interrupted again
  and again: Duke Nukem 3D stops within seconds with DOS/4GW's
  "transfer stack overflow on interrupt 0Dh".
- Running the handler in a nested execution block (`Begin_Nest_Exec`,
  `Exec_Int`) plays correctly, but a DOS box killed while its handler
  runs there never ends: no `VM_Not_Executeable` comes, and Windows'
  shutdown waits for it forever.

Two facts about VMM's services were found on the way.
`Call_When_VM_Returns` hooks the VM where it is now, so called after
`Simulate_Int` it fires at the handler's entry, not at its IRET. And a
priority VM event with `PEF_Wait_Not_Crit` together with
`Time_Critical_Boost` never fires.

The interrupt status (mixer 82h) and the acknowledge ports (22Eh, 22Fh)
are the core's. Acknowledging drops the request.

## 6. Configuration

The registry loads the driver (section 2), SYSTEM.INI holds its settings:

    [W98SB]
    Port=220      ; hex
    Irq=5
    Dma=1
    HDma=5
    Mpu=330       ; hex
    Verbose=0     ; 1 transfers and DMA programming, 2 every port access and interrupt
    Prof=0        ; 1: a VPICD IRET procedure times the DOS program's handler
    Clock=1       ; 1: the card's time is the CPU's time stamp counter where the CPU says it keeps one rate, else VTD_Get_Real_Time. 0: VTD's always. 2: the counter on any CPU that has one (section 15)
    WinFM=0       ; 1: Windows programs get the emulated FM chip at 388h-38Bh whatever the Settings page says (section 16, for tests)

A missing key takes the default shown. The installer
(`install/W98SB.INF`, [build.md](build.md) "The installer and the kit")
writes `StaticVxD`,
the helper's Run entry, the settings in the registry (the delay preset,
the compatible path, the timer fix, the OPL3 chip for Windows games and
the volume boost, sections 13, 15 and 16). The helper, which the
installer runs, writes the keys from `Port` to `Mpu` with these values
where they are missing (not `WinFM`, which is set by hand) and the line
for `BLASTER` in `C:\AUTOEXEC.BAT`.

**SYSTEM.INI.** setupx adds a section before the file's last line when
that line has no line end, and the line changes its section
([build.md](build.md) "The INF"). So `W98SBH /BLASTER` writes
`[W98SB]` (`sysini_edit` in `win98/helper/sysini.h`, tested on the host
by `test_sysini`): a new section goes to the file's end, after a line end
if one is missing, and an existing one keeps its values and gets the
missing keys. It also undoes what the installers of 0.5.0 to 0.8.0 did:
a single line in `[W98SB]` that is not W98SB's goes back to the end of
the section before, wherever it stands in `[W98SB]` (an update from
0.5.0 wrote W98SB's lines anew, below it). Two or more such lines come
from somebody's own editing and stay. `W98SBH /NOBLASTER`
puts such a line back too, then takes W98SB's keys out, and the section
when nothing else is in it. The rest of the file stays byte for byte. The
file is replaced the way `AUTOEXEC.BAT` is (below), with `SYSTEM.$W9`
beside it and one copy as `SYSTEM.OLD` in the helper's folder.

**BLASTER follows the settings.** The DOS program gets
`BLASTER=A220 I5 D1 H5 P330 T6`, and what it says has to be what the
VxD emulates. An INF can neither compute the line from `[W98SB]` nor
keep one `SET BLASTER` line in `AUTOEXEC.BAT` up to date (build.md). So
the helper writes the line, straight into `C:\AUTOEXEC.BAT` (on the
boot drive, `BootDir` in the registry's `Setup` key), in two places
with one function (`blaster_edit` in `win98/helper/blaster.h`, tested
on the host by `test_blaster`):

- `W98SBH /BLASTER` first writes the section (above), then makes the
  line from `[W98SB]` in `SYSTEM.INI`, with
  the VxD's defaults for missing keys, and ends. The installer runs it
  through a `RunOnce` value: when the installation is done, or at the
  next start of Windows when a running helper of another build is
  replaced ([build.md](build.md) "The INF"). `W98SBH /NOBLASTER` takes
  the line out, and the removal runs that the same way.
- A helper that starts makes the line from the settings the VxD
  reports. So a change of `Irq` in `SYSTEM.INI` reaches `AUTOEXEC.BAT`
  at Windows' next start without a new installation.

W98SB's line is one of exactly the form `SET BLASTER=A220 I5 D1 H5 P330
T6`: the six fields in this order, any values, any case of letters. The
installers of 0.5.0 to 0.7.0 appended such a line at every
installation. The file ends up with one, where the last of them was.
Every other `SET BLASTER` line (other fields, as a sound card's own
installer writes it, a `REM` line, a line behind `IF`) is somebody
else's and stays. DOS keeps the last `SET`, so when such a line follows
W98SB's last one, or the file has none of W98SB's, the line goes to the
file's end. A line of W98SB's form from another installer cannot be told
from W98SB's own.

The rest of the file stays byte for byte: the line ends as they are (a
new line gets the file's kind, CR LF in a new file), a last line without
a line end gets one before an appended line, an end-of-file mark (1Ah)
stays last. The file is written only when its text would differ. The new
text goes to `AUTOEXEC.$W9` beside it, which then takes the file's name
and attributes, and before the first change the file is copied to
`AUTOEXEC.OLD` in the helper's folder, once (the removal deletes that
copy). A missing `AUTOEXEC.BAT` is created, a file above 64 KB is left
alone. The helper does this while Windows runs, never from a batch file
that `AUTOEXEC.BAT` calls, so DOS is not reading the file that is
replaced.

`AUTOEXEC.BAT` has run long before, so a new `BLASTER` counts from
Windows' next start on. For the time between, and for a `BLASTER` set by
something else, the helper compares the variable in its own environment
with the card: a Win32 program started by Windows has the environment
`AUTOEXEC.BAT` left, the one the DOS boxes get (seen in the VM). When
port, IRQ, DMA channels or MPU port differ it writes `Running, but
BLASTER is not A220 I7 D1 H5 P330: restart Windows` as the status string
`Driver`, which the Settings page shows, and its log has both (`helper:
BLASTER for DOS programs ...`). So a wrong `BLASTER` is never silent,
and it is right one restart after the card's settings changed.

The emulated card's settings stay in SYSTEM.INI because
`Get_Profile_*` is the simple way to read them at `Device_Init`. The
timer fix's switch is in the registry, where the Settings page can
write it (section 15, "The switch").

The log goes to a 16 KB ring in the shared memory, which the helper
saves. When port E9h reads back E9h, the log also goes to that port.
That is QEMU's debug console, and no PC answers there.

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

The VxD and the helper come from the same kit and are replaced
together. A helper that finds another interface version says so in its
log (`W98SB.VXD is of another version than W98SBH.EXE`) and ends, and
the Settings page then says `Not loaded (W98SBH.EXE is of another
version)`. The version is 5 since the shared memory ends with the count
of closed DOS boxes (`vm_ends`, section 4). The helper takes the fields
at the memory's end only when the size the VxD names reaches that far,
and that size is the whole structure's, so a longer structure needs a
new version.

Four more control codes carry the direct path (section 11):
`W98SB_IOCTL_DS_ATTACH` (in `struct w98sb_ds_attach`: the buffer's
address, its bytes, the rate, the lead in ms and the volume boost, out a
`W98SB_DS_ERR_*` code), `W98SB_IOCTL_DS_DETACH`, `W98SB_IOCTL_DS_TIME`
(out the VxD's clock) and `W98SB_IOCTL_DS_PAIR` (in `struct
w98sb_ds_pair`: that time and the two cursors).
`W98SB_IOCTL_TIMERFIX` (in a `u32`) passes the timer fix's switch on
(section 15), and `W98SB_IOCTL_WINFM` the switch for Windows programs at
the FM chip (section 16). The helper sends both when it starts.

`struct w98sb_shm` (`win98/include/w98sb.h` has the layout) begins with
magic and version, `wr` (ring bytes written), `rd` and `helper` (the
helper's position and heartbeat, for diagnosis only), the log's write
position, the emulated resources, statistics (`stat_*`), the profiling
counters, the 256 mixer registers, the log ring and the ring. Counters
and state follow them, and new ones are appended, so the layout before
them stays. Nothing the helper writes there is something the emulation
depends on.

The interrupt counters are always on and cost a time stamp per request,
delivery and acknowledgement. The helper's `/LOG` prints them as one
`vxd: interrupts` line, delays in ms in the buckets <=1, <=3, <=6,
<=12, <=24, <=48 and more:

- block end to the program's acknowledgement (DSP 0Eh/0Fh read), and the
  block ends that came before the previous interrupt was acknowledged,
- request to delivery (VPICD's virtual-interrupt procedure),
- delivery to the handler's IRET,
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
  handler (VPICD's virtual-interrupt procedure),
- with `Prof=1`, the handler's run time up to its IRET.

Where CPUID 6 offers APERF/MPERF the VxD reads them (time in C0, the
average clock there), on Nehalem/Westmere models also the core C3/C6
residency MSRs, at most every 100 ms while sound runs. The counters do
nothing until the first `W98SBH /ZERO` (`zero_req`). The VxD notices it
at the DOS program's next trapped access, clears its totals and from
then on counts until Windows ends. `W98SBH /DUMP file` calibrates the
time stamp counter against `timeGetTime()` and writes the report.

The helper's command line is `W98SBH [/LOG file] [/Q ms] [/P ms] [/M ms]
[/V dB] [/IDLE ms] [/NODS] [/DL ms] [/DLMAX ms] [/FL ms] [/CP ms]
[/WAV file] [/NODEV] [/DSSW]`. [settings.md](settings.md) says
what each option does, with its default and its range. What matters
here:

- `/Q`, `/P`, `/DL`, `/DLMAX` and `/FL` go before the preset from the
  registry (section 13).
- `/WAV` records the helper's mix. With the direct path at work that is
  FM only, because the digital sound never passes the helper: `/NODEV`
  or `/NODS` puts it back into the file. The file writes disturb the
  timing of the DOS box, so it is for tests.
- With `/NODEV` no sound device is opened, and the clock plays the queue
  as a card would: a pause of the helper longer than the queue loses
  that time, as with a card.
- `/CP` sets how often the helper passes a cursor pair to the VxD
  (section 14, "Is the program held up?"), and `/DSSW` takes DirectSound
  software buffers (a test option, section 11).

Some options are commands that a second instance carries out and then
ends: `W98SBH /STOP` sets the running helper's stop event, `/SAVELOG` a
second named event at which it writes its log and plays on, `/EXPORT`
writes the status and the log to the desktop (section 13), and `/ZERO`
and `/DUMP file` reset and report the profiling counters. `/BLASTER` and
`/NOBLASTER` edit `AUTOEXEC.BAT` (section 6). `/RESTART` stops the
running helper and takes its place (section 13).

## 8. Measured costs and timings

Real-PC numbers are from a Core i5-3470 (3.2 GHz) with a Sound Blaster
Audigy 2 ZS and Creative's VxD driver under Windows 98 SE. VM numbers
are from QEMU with KVM, one vCPU. The CPU cost and the interrupt
delivery are read from the profiling counters (section 7), the rest
from the helper's log.

- **CPU cost** on a real PC in a busy Duke Nukem 3D scene, the game set
  to 22 kHz (85 interrupts per second): about 1.2 % of the CPU. That is
  707 trapped port accesses per second at 3.9 microseconds each, the 1 ms
  time-out 408 times per second at 15.5 microseconds, and the game's
  interrupt handler at 29 microseconds per interrupt. The CPU stays in C0
  at its full clock.
- **Interrupt delivery** in the VM: Duke Nukem 3D's handler starts
  within 1 ms of the request in 13,994 of 14,640 cases (section 5). A
  real PC's figure is not measured.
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
- **Level**: without the volume boost games sit about 16 dB below
  Windows' own sounds.
- **The direct path on a real PC** (section 11: Duke Nukem 3D, Doom and
  Comanche 3): digital sound plays 15 ms after the emulated card took
  it, with 9 gaps (the longest 40 ms) in 15.5 million frames.
- **The helper's delay control** in the VM, Duke Nukem 3D's demo loop
  for 90 s with `/NODEV /Q 60` (the clock plays the queue as a card
  would): the helper does not get to run in time 59 to 71 times, 23 to
  40 s in all (level loads, up to 1.4 s at once). Digital sound still
  waits 34 to 36 ms on average (30 wanted), 90 % of the blocks within
  40 ms, and FM is back within 250 ms of output.
- **DirectSound's software buffers in the VM** (`/DSSW` beside Windows'
  SB16 driver) are no measure of the direct path. DirectSound's
  software mixer takes the buffer further ahead than the default lead
  of 5 ms, and the reported play cursor is more than 5 ms from the
  extrapolated one in 7 to 21 % of the pairs. With a lead of 200 ms
  SBTEST's tones are in QEMU's recording at the level of the waveOut
  path (RMS 2408 and 6384 against 2435 and 6405).

## 9. Findings that shaped the design

This is how Windows 98 SE behaves, as we saw it in the VM, and what
games' drivers do to the card:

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
- A request cleared in VPICD's EOI procedure loses the interrupt of a
  block that ended while the handler ran.
- Port traps, VDMAD channels 1 and 5 (3 and 7), a shared IRQ 5 (7) and
  shared memory in the shared arena are all granted at `Device_Init` with
  `Undefined_Init_Order` (VDMAD's own init order is later, its services
  work before).
- `StaticVxD` takes a full path (Windows' own entries do too, for example
  `C:\WINDOWS\SYSTEM\vfixd.vxd`). A `device=` line naming the same file
  beside it loads W98SB twice. Without the `Get_DDB` check the second
  copy traps no port and gets no DMA channel, but it still allocates
  shared memory and claims the IRQ at the first DOS access (the VM).
- Adlib Tracker II detects the OPL by starting timer 1 (80 us) and
  reading the status after 36 status reads and a wait for the VGA's
  retrace (`adt2opl3.pas` `detect_OPL3`, `txtscrio.pas` `WaitRetrace`).
  In a windowed DOS box the retrace wait takes about two reads of 3DAh,
  in QEMU with dumb and precise retrace alike (`FMTEST /R`). The timing
  then rests on 37 trapped reads, about 4 us each on the real PC.
- Device Manager writes `CSConfigFlags=1` under
  `Config\0001\Enum\ROOT\<device>\0000` for "Disable in this hardware
  profile" and deletes the `Enum` key and the driver key for Remove,
  then asks for a restart. A root device made from the registry alone,
  with `DevLoader=*CONFIGMG` and no `LogConfig`, runs without a problem
  code ("This device is working properly"). Measured in the VM.
- Creative's CT-VOICE driver (built into the Day of the Tentacle demo)
  and Sierra's `AUDBLAST.DRV` (the King's Quest VI demo) test the
  interrupt with one byte at 6410 Hz: DMA count 0, DSP 40h 64h, 14h 00h
  00h, the IRQ unmasked and their own handler on its vector (read from
  the drivers' code and the port log, `Verbose=2`). Then they wait in a
  counted loop that touches no port: CT-VOICE compares a flag 8192
  times, Sierra's driver clears its flag after the command and compares
  it 2048 times. On a card the interrupt comes 156 us later. A CPU that
  runs the loop in less than that never sees it, on a real card as
  well. A block end at the next time-out is too late: both drivers have
  given up and masked the IRQ. Sierra's interpreter then says "Unable
  to initialize your audio hardware", and the Day of the Tentacle demo
  ends at its first digital sound, which unmasks the IRQ with the old
  request still pending. A block end within the command is too early
  for Sierra's driver, which clears its flag after the command. With
  the end 32 instructions after the command (section 4) both demos
  play, in the VM and on a real PC.
- **Epic Pinball mixes by the DMA count, in its timer interrupt.** Read
  from the game's code (the MASI sound driver `MDRV004R.MUS`, by
  disassembly): the sound interrupt's handler only acknowledges the
  card and sends a non-specific EOI. The mixer is called from the
  timer interrupt, which the game runs at 60 Hz in its menus and three
  times a frame in play. It reads the DMA count of its channel twice
  with interrupts off, until two readings differ by at most 64, and
  mixes everything up to that position: into the bytes the card has
  just played, one lap of the buffer (2048 bytes, 46 to 102 ms
  depending on the quality setting) before they play again. The game's
  time is the timer and the vertical retrace, never the sound. Two
  things follow for an emulated card. The count must be the card's true
  position at each read, which it is (section 4). And the card must not
  run ahead of the mixer: when nothing runs for longer than a lap, the
  program's timer neither, a card that then makes up for all of the
  lost time plays the old lap again, on any output path and with any
  buffer behind it. On a real PC the time-out comes more than 50 ms
  late about 300 times in a session of this game and 180 times in one
  of One Must Fall 2097. With a card that makes up for all of it, One
  Must Fall, which uses the same driver at 10,050 Hz (a lap of 102 ms),
  sounds fine, and Epic Pinball at 16,050 and 22,050 Hz (64 and 46 ms)
  sounds torn. So a late poll moves the card on by half a lap of the
  looping buffer at most (section 4). The host test has a model of this
  mixer (22,050 Hz stereo, holes of 60 to 250 ms about once a second):
  with half a lap every byte comes back in order, and making up for all
  of a hole delivers bytes a lap old (`win98/tests/test_sbcore.c`).
  `tools/qemu/wavlap.py` finds such repeats in a recording.
- **King's Quest VI's driver keeps its own time.** Read from
  `AUDBLAST.DRV` of the demo by disassembly. Its play routine (0A97h)
  programs DMA channel 1 once, mode 59h with a buffer of two blocks,
  and starts the DSP with 48h (0BF2h) and 1Ch, or plays single blocks
  with 14h. Its interrupt handler (0B24h) flips the half, keeps its
  books, reads 2xEh and sends a non-specific EOI. Between two
  interrupts it touches no port, for half a second at 11,111 Hz with
  blocks of 6145 bytes, so only the time-out moves the emulated card.
  By another reading of the same file, not checked again, the buffer is
  refilled from the interpreter's 60 Hz tick with a DOS file read, and
  the scripts go by that tick's count, not by the card: a card that
  falls behind real time gets its speech cut short by the next line.
  So this card has to get lost time back, which the lap rule gives it
  (a lap of 1.1 s: up to 250 ms a hole). The host test's model of it
  stays within 2 bytes of the clock through holes of 60 to 250 ms.

## 10. Decisions

Why W98SB is shaped the way it is. A new decision is appended as a row.

| Decision | Reason |
| --- | --- |
| **A VxD of our own** for Windows 98 DOS prompts. | A VxD owns the ports, DMA and IRQ virtualisation of every DOS VM, so games run from the desktop with any sound card Windows has a driver for. Emulators for pure DOS need a memory manager Windows 98 cannot start on (section 1). |
| **A Device Manager entry with no resources, honoured at the next start** (Disable, Remove). | It shows the user what is installed and gives a familiar off switch. Resources would show the shared IRQ as a conflict. A VxD loaded by the entry itself would need its settings from the registry, another moment than `Init_Complete` for the DMA ports, and clean unloading. |
| **A static VxD**, loaded at Windows' start from the registry (`StaticVxD`). A `device=` line still works, and a second copy unloads itself. | The ports and the DMA channels are claimed during initialisation, before a DOS VM exists (section 2). The IRQ is claimed later (the row on the IRQ below). |
| **A Win32 helper plays the sound.** The VxD leaves the real card alone. | The output goes through Windows' own drivers like any program's. The emulation's timing depends on the card's clock only, not on the helper (section 4). |
| **waveOut for the helper's mix.** | No focus rules (a full-screen DOS box has the focus, not the helper), and every driver offers it. Digital sound leaves it where the direct path works (the rows at the end). |
| **Nuked OPL3 for FM**, as Nuked-OPL3-fast, compiled into the helper unmodified (LGPL 2.1 or later). | An exact OPL3 emulation, in 0.36 to 0.45 of the original's time with the same output (section 8). The helper's source is public, as the LGPL asks. |
| **The DMA channels' address and count ports are W98SB's**, taken from VDMAD at `Init_Complete`. | VDMAD answers a VM's reads from the physical 8237 or with the value written, and the Apogee Sound System computes its mixing page from the address register (sections 4 and 9). |
| **Mixer reset with voice and FM at full, and a volume boost with a soft limiter as a choice that is off by default** (the Settings page, `/V`). | A game that does not set the mixer at all (Comanche 3) is nearly silent without the first. Games sit about 16 dB below Windows' own sounds (section 8), which a boost makes up for, but a boost on a game that plays at full level is bent by the limiter and sounds overdriven (Sam & Max Hit the Road's FM music with 12 dB). Without it every game sounds as it sends its sound, and its own volume settings do the rest. |
| **MIDI bytes are sent 40 ms after their time stamp** (`/M`). | Sent as read, the music's rhythm follows the helper's scheduling pauses. With the fixed delay 94 to 97 % of the bytes leave within 5 ms of their due time (section 8). |
| **MIT license** for the repository's own code and documents. | The project is meant to be used and changed freely. Nuked OPL3 and SoX's ADPCM codec keep their LGPL. |
| **VPICD's shared virtual IRQ, and nothing else**: when the IRQ is taken by a driver that does not share it, the game gets no interrupt and the log says so. | It is VPICD's own path and plays every game tried on a real PC, also on a PCI sound card's shared IRQ. Delivering the interrupt without VPICD beside such a driver was tried and is not in the code: games that read the in-service register ignore it, and DOS/4GW games crackle or crash (section 5). A free IRQ is an easier fix for the user than a half-working emulation. |
| **The helper keeps its delay where it belongs**: digital sound 30 ms before the mix, FM 20 ms after its time stamp, an excess drained 2 % faster up to 70 ms and skipped beyond, the same rule for both. | Without it a pause of the helper leaves its backlog for the rest of the session: 200 to 500 ms between picture and sound in Duke Nukem 3D on a real PC. A skipped burst is better than sound that comes late, and the same rule keeps digital sound and FM together (section 4). |
| **The helper's queue defaults to 60 ms** (`/Q`). | No bursts with a PCI sound card's driver, and less delay than 100 ms. A driver that needs more gets it: the queue grows by itself up to 200 ms (section 4). |
| **The helper closes its sound devices when idle** (`/IDLE`, 3 s, MIDI 30 s). | With the stream always open, a hung Windows leaves the card looping its last buffer as noise for hours (section 4). |
| **The IRQ is claimed when a DOS program first uses the card**, not at `Device_Init`. | Claimed early, it makes a sound card driver on the same IRQ fail. Claimed late, the real card keeps its IRQ, and W98SB shares it or, when the driver does not share, leaves it and asks for another IRQ (section 5). |
| **An OPL timer also runs out after its share of status reads** (2.5 us each, `OPL_READ_TICKS`), not only after its real time. | Programs time the wait with status reads and the VGA's retrace, which VMs and windowed DOS boxes fake. The report that Adlib Tracker II did not find the OPL came from a user's VMware. On a real PC the real time still decides. |
| **No game port emulation.** | DOS games in a DOS box reach the joystick through Windows' own joystick support. |
| **Digital sound is written into a DirectSound hardware buffer by the VxD** where the driver offers one, and goes through the ring and waveOut everywhere else, by itself. | Windows holds a Win32 thread off for a second or two when a DOS game starts or loads, so the helper needs 90 ms of reserve and queue. A VxD's time-out comes at most 54 ms late in the same moments, and almost always within 5 ms. That leaves about 15 ms of delay (section 11). |
| **The direct path's buffer is always 16-bit stereo at the game's sample rate, and the VxD applies the mixer's volumes, the volume boost and the limiter itself.** | The sound has the helper's level, sample for sample. 8-bit sound keeps its resolution under a low volume, the left and right volumes work for mono sound, and a new sample rate is one `SetFrequency` instead of a new buffer. A buffer's own volume could only attenuate. |
| **The direct path follows the emulated card's clock and holds its lead by leaving out or repeating single frames.** | The emulated card has a clock of its own (section 4), the buffer plays on the sound card's clock. One frame per 10 ms at most covers any crystal, needs nothing from the helper and is not heard as a pitch change. |
| **The direct path's lead is 5 ms beyond DirectSound's write cursor** (`/DL`). | On a real PC 84 % of the time-outs come within 5 ms in games and nearly all others within 10 ms. Those write between the play and the write cursor, where the card measured still plays them. Only a time-out more than 15 ms late costs sound, a few ms, once, and the delay stays. A longer lead would delay every sound to save those. |
| **Sound that reached the ring before the VxD took over plays through the helper's mix**, late and over what follows. | The other choice is to drop it, and then every first sound after a pause loses its start. A doubled start for a few ms is the smaller fault. |
| **The helper's mix goes into a DirectSound buffer too** where the driver has hardware buffers, 20 ms beyond the write cursor (`/FL`), with the FM render cursor tied to the VxD's clock. | Through waveOut, FM plays 20 ms after its time stamps and then waits in the 60 ms queue. A program played by hand (Adlib Tracker II) wants the note at once. The helper's loop comes within 20 ms almost always, so 20 ms of lead and 3 ms of reserve leave about 33 ms. A later round is a gap of silence (section 12). |
| **The direct path's lead grows by itself**, up to the preset's limit (`/DLMAX`), and comes down a millisecond per 30 calm seconds. Sound that still comes too late at the limit goes back to waveOut for a minute. | Some games let the VxD take their sound only every 5 to 20 ms (their own timer rate, interrupts held off). A fixed 5 ms then gives a gap at every piece, and a lead long enough for them would cost every other game its short delay (section 14). |
| **An interrupt request made while the game's handler runs waits for the handler's IRET** (`VID_IRET_Proc`), and a watchdog repeats one that lies for 20 ms. | VPICD takes a request set while the handler runs and then lets it lie, and every later interrupt of the transfer comes a block late (section 5). A blind repeat every 3 ms asks twice for nearly every interrupt. |
| **A late poll makes up for half a lap of the looping DMA buffer** (25 to 250 ms), and for 250 ms without one. | When nothing ran, the program did not either. A program that mixes behind the play position it reads (Epic Pinball, a lap of 46 ms) must not be overtaken, and one that keeps its own clock with a long buffer (King's Quest VI, 1.1 s) must get the time back. A fixed short limit serves the first and starves the second (section 9). |
| **The settings page is a 16-bit DLL on the Device Manager entry**, not a program of our own. | Windows 98's Device Manager takes pages from 16-bit DLLs only, and that is where a user of that time looks for a sound card's settings (Windows' own SB16 driver has a "Settings" page there too). Open Watcom builds it from the same tool chain (section 13). |
| **The delay is one of three presets in the registry** (`Software\W98SB`, `Preset`), and the command line's options go before it. `Compatible` beside it is `/NODS` as a setting. | The four delays belong together, and which of them matter depends on the sound card's driver, which the user cannot see. Balanced, the installer's choice, is exactly what was measured clean on a real PC (section 13). |
| **A new preset restarts the helper, and the status travels through the registry on a posted message.** | The helper reads its settings in one place, at its start, and the emulated card does not depend on it (section 4). Nothing waits for the other side: a hung helper cannot hang Device Manager, and the page cannot hold up the sound. |
| **A single block shorter than 1 ms ends 32 instructions after its command**, counted with the trap flag (V86 mode). | Drivers test the interrupt with a block of one byte and wait for it in a counted loop without a port access. A fast CPU leaves that loop before any timer, and Sierra's driver clears its flag after the command, so "at once" is too early for it (section 9). |
| **The timer fix restarts the timer chip exactly where the program sent a control word**, on by default, with a switch on the Settings page (section 15). | It is what the chip does without Windows, so no rule of ours decides which program gets it, and on a real PC it cures Epic Pinball and leaves the games that worked without it as they were. Restarting only where it shortens the program's wait leaves a race at the period's end (intervals of 27 and 60 ms on a real PC) and guesses at the program's intent. Restarting at every count is wrong for a program that writes counts without control words. |
| **No repair after the fact, and no second tick from the real-time clock.** | Polling from IRQ 8 (1024 Hz) and setting a timer chip anew when it is found at a long count cures Epic Pinball as well (measured on a real PC), but it takes IRQ 8 from DOS programs, writes the real-time clock's index port behind ring-0 code's back, and acts a poll late. The fix at the program's own write needs none of it. |
| **Windows' clocks are corrected by what W98SB's own timer starts did, summed up start by start, and by nothing else.** | The sum is what the starts themselves do to VTD's clock (section 15, "How well the clock is kept", says how exact it is). Correcting by the difference between VTD's clock and the time stamp counter would turn any error in the counter's measured rate into an error of Windows' clock, and on a real PC VTD keeps time by itself. |
| **The time stamp counter is the card's clock only where the CPU says it keeps one rate** (`Clock=2` forces it). | A counter that follows the CPU's speed is a worse clock than VTD's. Checking such a counter against the real-time clock's seconds means writing that clock's index port while a DOS program may be between its own two port accesses. |
| **Windows programs reach the emulated FM chip only through a switch that is off** (the Settings page's "Emulate OPL3 chip for Windows games"), only at 388h-38Bh, with index registers and timers of their own and the one synthesizer shared with the DOS boxes. | Windows' own FM drivers and a real OPL chip live at the same ports, so passing them through stays the default. The Sound Blaster's ports stay with the real card's Windows driver. Separate index registers and timers keep a Windows program and a DOS game out of each other's half-done writes and chip tests, and sharing the voices is what one chip does (section 16). |
| **ADPCM is decoded by SoX's codec** (LGPL 2.1 or later, compiled into the VxD), **behind an interface that knows nothing of it** (`win98/core/adpcm.h`). | SoX's codec covers the three kinds and its license is plain in its files. The interface keeps the decoding rules and the LGPL code out of the core (section 17). The VxD's source is public, as the LGPL asks. |

## 11. The direct path

Digital sound through the helper is about 90 ms late: 30 ms wait in the
helper and 60 ms in waveOut's queue (section 4). Both are there because
Windows holds a Win32 thread off for up to a second or two when a DOS
game starts or loads a level. A VxD is not held off like that. So where
the sound card's driver has DirectSound hardware buffers, the VxD writes
the game's samples into such a buffer itself, and they play about 15 ms
after the emulated card took them from the game's DMA buffer. FM and
MIDI stay on the helper's path, and so does digital sound wherever the
direct path cannot work. The code is `win98/core/direct.c` (the writing,
portable C with a host test), `win98/vxd/main.c` "the direct path" (the
checks and the control codes) and `win98/helper/w98sbh.c` "the direct
path" (DirectSound).

**What the helper does.** It starts when digital sound arrives through
the ring, which means a transfer runs and nobody plays it directly.

1. It loads `DSOUND.DLL` by name (so the helper also starts without
   DirectX), calls `DirectSoundCreate` for the default device, makes a
   hidden window and sets `DSSCL_PRIORITY`. `GetCaps` has to show a real
   DirectSound driver (not `DSCAPS_EMULDRIVER`) with hardware streaming
   buffers.
2. It creates a secondary buffer with `DSBCAPS_LOCHARDWARE |
   DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLFREQUENCY`: 16-bit stereo, the
   transfer's sample rate, 16384 frames (0.34 s at 48 kHz, 4 s at
   4 kHz). If the driver refuses the frequency control it asks again
   without it.
3. It locks the whole buffer, writes two magic words at its start and
   its end, unlocks it and gives the VxD the address `Lock` returned
   (`W98SB_IOCTL_DS_ATTACH`). Then it plays the buffer in a loop. The
   digital sound that came through the ring until then is not the
   VxD's to play any more, so the helper plays it out through its mix,
   at once and without the 30 ms wait.
4. Every round of its loop (5 ms) it asks the VxD for the time
   (`W98SB_IOCTL_DS_TIME`), calls `GetCurrentPosition` and passes the
   play and the write cursor on (`W98SB_IOCTL_DS_PAIR`). It also
   handles the window's messages.
5. DirectSound stays open while digital sound plays and for ten times
   `/IDLE` after (30 s), like midiOut. A game with pauses between its
   sounds then finds the buffer ready.

**What the VxD does.** The core offers every chunk of a transfer's
samples to the environment first (`sbh_pcm`). With a buffer attached, a
cursor pair seen and the transfer at the buffer's rate, the chunk is
written into the buffer. Otherwise it becomes a PCM record.
So the helper never gets the sound it gave away, and every reason not
to write directly ends in the path through the ring.

Three counters of frames say where things are in the buffer, each taken
modulo its length:

- `est`, the play cursor. It moves on with the emulated card's clock at the
  buffer's rate. Each pair pulls it a quarter of the way to the reported
  cursor, which also follows the card's clock. A pair that is more than
  20 ms away is not believed until five in a row say so (a driver whose
  cursor leaps), and then the whole buffer is cleared, because nothing
  in it is where the counters say. A pair that took the helper more
  than 2 ms between asking the time and passing it on is left out:
  nobody knows when in between the cursors were read.
- `wpos`, the end of the sound written.
- `clr`: silence is written from here up to 10 ms behind the play
  cursor, on every poll.

A stream starts with its end 5 ms (`/DL`) beyond the write cursor, which
DirectSound keeps a constant 10 ms ahead of the play cursor on the card
measured. From then on the samples arrive at the pace of the emulated
card's clock, so `wpos - est` stays what it was. A poll that comes late brings
its samples late. Those whose place the play cursor has passed are left
out (a gap), the rest lands where it belongs, and the delay does not
grow. Because everything behind the play cursor is silence, sound that
never came is a hole and not the sound of a loop ago. Samples that land
between the play and the write cursor are written and counted: whether
a card still plays those is the driver's business.

The 1 ms time-out looks at the lead right after its own poll, when it
is free of the time-out's lateness. A lead that is a quarter off gets
one frame left out or repeated, at most once per 10 ms: that is how the
emulated card's clock and the sound card's stay together. If the lead is
less than half (the DMA channel gave nothing for a while) or 10 ms too
long, the stream starts anew at the next chunk. A stream whose sound
has played out (a pause, the end of a single-cycle block) starts anew
too.

**The level.** The buffer is always 16-bit stereo. The VxD converts the
game's format (8 or 16 bits, mono or stereo, signed or not), multiplies
by the SB16 mixer's voice and master volume for each side and by the
gain the helper passes at the attach (the volume boost), and bends the
result above -2.5 dBFS with the helper's soft limiter. That is the
helper's arithmetic, so a game is as loud on both paths. The one
difference: the helper limits the sum of digital sound and FM, here
each is limited alone and the sound card adds them, also when FM plays
through its own DirectSound buffer (section 12).

**Another sample rate.** The buffer has one rate. When a game starts a
transfer at another one, the VxD sends those chunks to the ring. The
helper sees digital sound arrive, calls `SetFrequency` on the buffer
(or makes a new one where the driver cannot) and attaches again. The
first few ms of a sound at a new rate, about one round of the helper's
loop, therefore take the way through the ring: they play through the
helper's mix (section 12, or waveOut), later than the VxD's sound and
over what follows them, but nothing is left out. The same goes for the start of the first sound after DirectSound
was closed, for as long as opening it takes. Games that mix their sound
play one rate from start to end. A game that plays each sample at its
own rate has this at each change. The helper accepts 4000 to 65536 Hz,
which is what a buffer of 16384 frames holds for the 250 ms the VxD
asks for. The emulated card plays 4000 to 48000 Hz.

**When it falls back.** All of these end with digital sound on the ring
and waveOut, without anyone restarting anything:

| What happens | What follows | The log says |
| --- | --- | --- |
| `/NODS` or `/NODEV` | never tried, no DirectSound at all | `/NODS`, `/NODEV` |
| no `DSOUND.DLL`, `DirectSoundCreate` or `SetCooperativeLevel` fails | off until the helper starts again | the call and its result code |
| the driver is emulated or has no hardware buffers, or the buffer cannot be made in hardware | off until the helper starts again | `the sound card's driver has no DirectSound hardware buffers` |
| the VxD refuses the buffer (not above 2 GB, the magic words not there, the pages do not lock) | off until the helper starts again | which check failed |
| the VxD takes no pair: five were left out as slow (each took the helper more than 2 ms) and 200 ms have passed since the attach | the buffer is taken back, tried again after 5 s. One slow pair alone is a hold-off of the helper and changes nothing | `the driver got no usable cursor pair from DirectSound` |
| the mix has no DirectSound buffer (section 12) and waveOut does not open while DirectSound is open | the helper closes DirectSound and asks again. If waveOut opens now, the driver cannot do both, FM needs waveOut, and the direct path is off until the helper starts again. If not, another program holds waveOut, and DirectSound comes back with the next sound | `waveOut does not open while DirectSound is open`, or the count `waveOut busy while DirectSound was open` |
| the buffer is lost (`DSERR_BUFFERLOST`) | the VxD lets go without touching the buffer again (its memory may be gone), the helper releases it and tries again after 5 s | `the DirectSound buffer was lost` |
| no pair for 3 s (the helper hangs) | the VxD lets go without touching the buffer again. The helper stops the buffer and attaches again when it is back | `direct: stopped (no cursor pair for 3 s)` |
| the helper ends or is ended | it detaches first. If it cannot, Windows closes its handle and the VxD lets go at that `DIOC_CLOSEHANDLE` | `direct: stopped (the helper's handle was closed)` |
| Windows ends | the VxD lets go at `System_Exit` | |

The helper's log names the path in use: `helper: digital sound goes
straight into a DirectSound hardware buffer, written by the VxD` or
`helper: digital sound goes through waveOut:` with the reason.

**What keeps the VxD in bounds.** It writes memory that belongs to the
sound card's driver, so it is careful about it.

- It takes an address above 2 GB only (the same in every context) and
  a length that is a power of two between 4096 and 262144 frames.
- It locks the pages first (`_LinPageLock`), because the time-out may
  not fault. No lock, no direct path. An address with nothing behind
  it fails here, before anything is read (the VM: the helper's log then
  says `the buffer's pages cannot be locked`).
- Then it reads the helper's magic words at both ends and starts only
  when they are there. An address that means something else in ring 0
  fails there.
- Two functions write (`put` and `silence` in `direct.c`), and both take
  every frame's offset modulo the buffer's length.
- It stops before the memory goes: at the helper's detach, which comes
  before every `Release`, at the handle's close, after 3 s without a
  pair and at `System_Exit`. Only the helper's own detach of a buffer
  it still holds clears the buffer. In every other case the memory may
  be gone already, and nothing more is written, not even silence.
- What the VxD logs and decides comes from its own state. The copy of
  the counters in the shared memory is for the helper to read, and a
  program can write there.

**What is left:** when DirectSound or the driver frees or moves the
buffer without telling the helper, the VxD writes for up to 3 s into
memory that may be something else by then. The pages are locked, so
this takes a driver that reuses them itself. And the VxD writes without
holding `Lock`: a driver that copies the buffer to the card in `Unlock`
does not play what the VxD wrote. The card measured plays it.

**When the helper ends during a game.** On a real PC (an Audigy SB0090
with Creative's WDM driver) the helper was ended ten times with
`TerminateProcess` while the VxD was writing: six times in Epic Pinball,
one of them with `WM_CLOSE` first, and four times in Duke Nukem 3D with
FM music in the second hardware buffer. Each time Windows' close of the
handle reached the VxD, within about 0.15 s of the helper's last cursor
pair (the log's count of pairs against its count of frames). Windows and
the game played on, and the emulated card took the game's sound at its
full rate, for 2 to 6 s without any helper and once for a minute with a
helper that had no sound device (`/NODEV`). The next helper got a
hardware buffer for the digital sound each time, at the same address, so
the old one had been given back by then. Three orderly restarts
(`/RESTART`) during the games were as clean. Not shown is whether
DirectSound frees the buffer before or after that close. If it is
before, the VxD wrote into freed memory for about a tenth of a second,
which did no harm that could be seen.

**An old answer of DDHELP.** DirectDraw and DirectSound let `DDHELP.EXE`
do some of their work, for example `waveOutOpen`. They send one request
at a time under the mutex `__DDHelpMutex__` and wait for the event
`__DDHelpAckEvent__`. A program that uses DirectDraw and is ended from
outside can leave that event set. The next request then takes the old
answer for its own. In `DirectSoundCreate` that is fatal: DirectSound
frees four bytes of its heap, which all programs share, while DDHELP
still writes a wave handle there, and the heap's list of free blocks
leads astray. The call then faults in `KERNEL32.DLL`, or it fails with
`DSERR_ALLOCATED` until Windows starts again. It happened to the helper
on a real PC after graphics tests that end such programs on purpose. In
the VM, with DirectX 9.0c and nothing of W98SB, setting the event once
gives the same fault at the next `DirectSoundCreate`, and without it 200
of 200 calls are fine. So before it loads DirectSound, opens it or lets
it go, the helper takes the mutex and the event (`dd_answer_clear`).
While it holds the mutex no sender waits for an answer, so an event that
is set is an old one. When the mutex comes from a program that has just
been ended, `DDHELP` may still be at its request, and the helper gives
the answer 200 ms to arrive. With that, 200 calls with the event set on purpose and 120 after
ended DirectDraw programs are fine in the VM. Microsoft does not document
the two names. Where they are missing, the helper does nothing. It also goes on without
clearing when the mutex is not free within 200 ms. And it cannot help
when another program took the old answer first and the heap is damaged
already. Its log counts the old answers it took away.

**The counters.** The helper's `/LOG` prints the direct path's state
after the volume boost's line, as `direct:` lines:

- the state, why it last stopped, the rate, the lead and the write
  cursor's distance in frames, the frames taken, and the chunks that
  went to the ring because of their rate,
- the gaps (polls whose sound came after the play cursor had passed),
  the frames lost (those, and what did not fit a full buffer) and the
  longest gap, the frames written between the cursors, the streams
  started and started anew, the frames left out and repeated for the
  drift (counted when it is done), and the samples the limiter bent,
- the lead after a time-out's poll: least, most and average,
- the time between two time-outs of a running stream (up to 1.5, 2, 3,
  5, 10, 20, 50 ms and more) and the longest. The time-out rests while
  nothing plays, and that pause is not counted,
- the pairs taken and left out as slow, the longest time without one
  (how long Windows held the helper off), how far the reported cursor
  was from the extrapolated one, and how often the cursor was set anew.

**Measured on a real PC** (the Core i5-3470 with an Audigy 2 ZS,
Creative's VxD driver and DirectX 9.0c), in two ways. A test VxD writes
a tone into a hardware buffer (22050 Hz, 16-bit stereo) from a 1 ms
time-out for 120 s in which Doom is started, played and quit. And
W98SB itself plays a session of Duke Nukem 3D, Doom and Comanche 3,
with the figures from the helper's log:

- A buffer with `DSBCAPS_GLOBALFOCUS` and `DSSCL_PRIORITY` on a hidden
  window plays on behind windowed and full-screen DOS games and is
  never lost. The driver offers 64 hardware buffers at 100 to
  100000 Hz, and waveOut opens and plays beside DirectSound.
- `Lock` gives the same address above 2 GB every time, its pages lock,
  and the card plays what ring 0 writes there without `Lock` and
  `Unlock`.
- The write cursor is 10 ms ahead of the play cursor, always. With 5 ms
  of lead the delay is 15 ms.
- The reported play cursor is 0 to 4 frames from the extrapolated one
  in the tone's 10460 pairs, also after 1.1 s without a pair. In the
  games 10 of 124778 pairs are more than 5 ms off, and the longest time
  without a pair is 1045 ms.
- The time-out's lateness. With the tone, 89 % of 93185 time-outs come
  within 1.5 ms, 97 % within 5 ms, 2717 after 5 to 10 ms and 3 later,
  the latest after 54 ms. In the games 16 % come 5 to 10 ms after the
  one before, and 16 of 247359 later.
- The card plays frames written between the play and the write cursor.
  The late time-outs put 2.26 of the games' 15.5 million frames there,
  and the session sounds clean and as loud as through the helper.
- Gaps: 9 in the games (4158 frames, the longest 40 ms). The tone has 3
  with 5 ms of lead (the longest 49 ms) and 2 with 20 ms, all of them
  while Doom quits.
- The games' three sample rates (11025, 22000 and 22050 Hz) are two
  `SetFrequency` calls on one hardware buffer, and the drift costs 47
  frames left out and 380 repeated.

**In the test VM** (Windows' SB16 driver) there are no hardware buffers,
`waveOutOpen` fails while DirectSound is open, and the play cursor of a
software buffer leaps by up to 300 ms. So the VM tests the fallbacks,
and with the test option `/DSSW` the code of the direct path: it takes
a software buffer for digital sound and for the mix and never opens
waveOut ([testing.md](testing.md) "The direct path in the test VM").

## 12. FM without the queue

FM is made in the helper (Nuked OPL3), so the VxD cannot write it the
way it writes digital sound. But the queue that makes it late is
waveOut's, and with DirectSound open for the direct path the helper
does not need waveOut. On the waveOut path a register write is
heard about 90 ms later: 20 ms after its time stamp it enters the
render, then come the 60 ms queue and the driver's own buffer. In a
DirectSound buffer it is about 33 ms. That matters most where someone
plays notes by hand, as in Adlib Tracker II. Nothing in the VxD is
different for it. The code is `win98/helper/dsmix.h` (the plan for each
round, with a host test) and `win98/helper/w98sbh.c` "the mix in
DirectSound".

**What goes there** is the helper's whole mix: FM, and the digital
sound that still comes through the ring (the start of a sound before
the VxD takes over, section 11). So while it works, waveOut stays
closed, and a driver that cannot open waveOut beside DirectSound does
not matter. MIDI goes to midiOut.

**The buffer** is a second secondary buffer: 44.1 kHz, 16-bit stereo,
65536 frames (1.5 s), `DSBCAPS_LOCHARDWARE | DSBCAPS_GLOBALFOCUS`,
playing in a loop. The helper makes it when something starts to play,
where it would otherwise open waveOut. When nothing has played for
`/IDLE` (3 s) it stops the buffer, so a hung Windows has nothing to
loop, and DirectSound itself closes after ten times that.

**Each round** of the helper's loop (5 ms) does this, with `Lock` and
`Unlock` around each write:

1. It asks the VxD for the time (`W98SB_IOCTL_DS_TIME`) and DirectSound
   for the cursors.
2. `dsmix_round` says what to do. The mix is rendered from its end up
   to `/FL` ms (default 20) beyond the write cursor. Where the play
   cursor has passed the mix's end, that is a gap: the FM render cursor
   moves on by as much without making sound, so the music stays in
   time. From the old silence mark up to 10 ms behind the play cursor
   silence is written. So everything outside the little stretch around
   the cursors is silence, and a round that comes late lets the card
   play silence and not the sound of 1.5 s ago.
3. The mix's end is the present. So the FM render cursor, which counts
   in the VxD's ticks, belongs at the time from step 1. A quarter of
   the difference is taken each round, which follows the drift between
   the sound card's clock and the emulated card's in both directions. A
   difference of more than 100 ms is taken at once. If the helper was
   interrupted between the time and the cursors (the millisecond clock
   moved by more than 1), the round skips this step.

A round more than 0.74 s after the last one (half the buffer) cannot
tell how far the play cursor went. It clears the whole buffer and
starts anew. Only a pause of more than 1.5 s lets the card play old
sound: the 30 ms around the cursors, once per 1.5 s, until the helper
is back.

**The lead and the reserve.** Two numbers make the delay, and both
cover the same thing, the time from one round to the next.

- The lead (`/FL`, 20 ms): the mix has to reach as far as the card
  plays until the next round. On a real PC the helper's loop comes
  within 10 ms in about 96 % of its rounds and within 20 ms in nearly
  all others (section 8). A round up to 10 ms later than the lead
  writes between the play and the write cursor, which the card
  measured still plays (section 11). Later than that is a gap: the
  rare pauses of 40 to 250 ms, and the second or so when a game starts.
- The reserve after a register write's time stamp. On the waveOut path
  it is 20 ms (`OPL_LAT`), because there the render cursor only follows
  the time stamps from behind, in steps of 10 ms blocks, and the
  delay control corrects it once per 250 ms and only when it is late.
  A write that lands behind the cursor is played at the next block's
  start, and the rhythm gets the helper's rounds in it. Here the cursor
  is set by the VxD's clock every round, so every write of the last
  round is still ahead of it, and 3 ms (`OPL_LAT_DS`) cover the moment
  between reading the ring and asking the time.

The delay is then 3 ms of reserve, 20 ms of lead and the 10 ms
DirectSound keeps between its cursors: 33 ms.

**The delay control** (`latency.h`, section 4) keeps its half for
digital sound from the ring. Its half for FM is not used on this path:
the clock sets the cursor, and a gap moves it on by exactly its length.

**The level** is the helper's, the same render with the SB16
mixer's volumes, the volume boost and the limiter. When the VxD plays
digital sound in its own buffer, the card adds the two, each limited on
its own.

**When it falls back.** The mix then goes through waveOut, as in
section 4, without a restart:

| What happens | What follows | The log says |
| --- | --- | --- |
| `/NODS`, `/NODEV`, or DirectSound does not open or has no hardware buffers (section 11) | waveOut | the reason of section 11 |
| no hardware buffer for the mix | waveOut until the helper starts again. The direct path for digital sound stays | `DirectSound gives no hardware buffer for the mix` |
| the buffer is lost, or `Lock` or `Play` fails | waveOut, and DirectSound again after 5 s, when waveOut has closed for a pause | `the mix's DirectSound buffer was lost` |
| the direct path fails for good (section 11) | DirectSound is closed, both go through waveOut | the reason of section 11 |

`/WAV` records the mix on either path. With `/NODEV` there is no
DirectSound, and the clock plays the queue (section 7).

**The log.** `helper: FM and the helper's mix go through a DirectSound
hardware buffer` or `... through waveOut:` with the reason, then one
line of counters: how often the buffer was started, the rounds and the
time between them (up to 10, 20, 40, 80, 160 ms and more), the gaps
with their sum and the longest, the frames written between the cursors,
how often the buffer was cleared or lost, and how far the FM cursor was
from the VxD's clock before each correction (within 1, 3, 10, 100 ms
and more) and how often it was set anew.

**Measured.** In the VM on software buffers (`/DSSW /DL 200 /FL 200`,
Windows' SB16 driver, Duke Nukem 3D with FM music for 180 s) the music
is in QEMU's recording from start to end, with 3 gaps where Windows
held the helper off. On a real PC (the Audigy 2 ZS, a Doom session of
8592 rounds) the driver gives the second hardware buffer, 97.5 % of the
rounds come within 10 ms of the one before and 2.3 % within 20 ms,
there are 9 gaps (0.7 s in all, the longest 277 ms, where Windows held
the helper off), and the FM cursor is within 1 ms of the VxD's clock in
8576 rounds. Adlib Tracker II, played by hand there, cannot be told
from a real card by ear.

**What goes back to DirectSound is silence.** Before the helper
releases a buffer (the VxD's or the mix's, at the idle close, for a new
sample rate without `SetFrequency`, at a fallback and at its end) it
stops it and clears all of it, so that no sound and no magic word of
ours stays in memory Windows hands out again. A lost buffer does not
lock and is released as it is.

**A new helper takes the chip over.** A helper's synthesizer starts
empty, but a game that is playing wrote its instruments long ago and
writes only pitches and keys from then on. So the core keeps the last
value written to each of the chip's registers, both register sets, 512
bytes at the end of the shared memory (`opl_reg`, written in
`sbcore.c` where the write becomes a record, so it holds what reached
the synthesizer, from the DOS boxes and from the System VM alike,
section 16). It keeps them whether a helper runs or not. A helper that
starts notes the ring's write position first, then loads the registers
into its synthesizer (`win98/helper/oplload.h`) and then plays the ring
from that position. A write that falls between the two is in both and
simply comes again. The order a game wrote the registers in is lost, so
they are loaded in an order that suits any: OPL3 enable (105h) first,
because it decides what the second register set, the waveforms above 3
and the output bits of C0h mean, then the 4-operator pairs (104h), 01h
and 08h, then the operators and each channel's feedback, connection and
outputs, and last the pitches and BDh.

The key-on bits (B0h-B8h bit 5, and the five drums of BDh) are not
loaded. A set bit says that the game struck a note and has not released
it. It does not say that the note still sounds: most instruments die
away under a held key, and a game that has ended or is paused may have
left its bits set. Loaded, every such note would be struck anew, all at
the same instant, as a chord nobody played, and after a helper that
starts late it would hang for good. Left out, a note that was sounding
is missing until the game strikes the next one, and that one has its
instrument. The timers (02h-04h) are not the synthesizer's.

Tested on the host with Nuked OPL3 (`test_oplload`: a synthesizer
loaded this way plays the next note at the same level and pitch as the
one that heard every write, on both register sets, and held keys stay
silent) and in the VM (`tests/vm/fmkeep.bat`: FMTEST plays its two
notes, a helper is started with `/RESTART`, and `FMTEST /K` strikes
the two keys without writing the instruments: the new helper's
recording has both notes at their pitch, its log says `FM registers
taken over from the driver at the start: 18 set`, and the same keys on
an empty chip are silent). On a real PC the AdLib
music of the Sam & Max demo, in a windowed DOS box, goes on as it
should through a change on the Settings page.

## 13. The page in Device Manager

W98SB's entry in Device Manager has a page of its own, "Settings",
beside General and Driver. It shows whether the driver and the helper
run, which way digital sound and FM go and why, and the delays in use,
and it offers the delay as three presets, three check boxes, for the
compatible path, the timer fix and the OPL3 chip for Windows games, and
the volume boost as a list. This section says how the
page gets there, where the settings live and how a change reaches the
helper.

**A 16-bit DLL gives the page.** Windows 98's Device Manager is 16-bit
code and takes extra pages from 16-bit DLLs only (section 3 "Device
Manager's pages"). The INF names `C:\W98SB\W98SBUI.DLL,EnumPropPages`
in the value `EnumPropPages` of the entry's driver key. When you open
the entry's properties, Device Manager loads the DLL and calls
`EnumPropPages`, which makes one page from a dialog template and hands
it over. The DLL is named by this one entry, so it does not look at the
`DEVICE_INFO` it is given. `win98/devmgr/` holds it: `w98sbui.c`, the
dialog in `w98sbui.rc`, built by Open Watcom's 16-bit compiler
([build.md](build.md) "Flags and why"). Its declarations of the
property sheet interface are written from the facts in section 3.

**The presets.** One setting stands for the four delays, because a user
cannot know which of them the sound card's driver makes matter. The
values are in `win98/include/w98sbcfg.h`, which the helper and the page
both compile, and [settings.md](settings.md) lists them as options.
Balanced is what the installer writes, and what the helper takes
without a setting: 60 ms queued and 30 ms waiting on the waveOut path,
5 and 20 ms of lead in DirectSound. On a real PC (the Audigy 2 ZS) Doom
plays with it through waveOut without gaps of its own, and 5 and 20 ms
play cleanly through DirectSound's hardware buffers (sections 11 and
12). Aggressive is the next step down that still works there: 40 and
20 ms cost Doom two more short gaps in a session, while 20 and 5 ms are
clearly too tight. Its 10 ms for FM are not measured. Relaxed is for
drivers and PCs where Balanced crackles or plays in bursts. Its values
are one step up for each delay and are not measured on a real PC. A
driver with a large DMA buffer needs still more (`/Q 200`).

**The setting lives in the registry**, as the string `Preset` (`1`, `2`
or `3`) in `HKEY_LOCAL_MACHINE\Software\W98SB`. The helper reads it
once, when it starts, and without the value it takes Balanced. `/Q`,
`/P`, `/DL`, `/DLMAX` and `/FL` on its command line go before the
preset, each for its own delay, so a value between the presets stays
possible in the Run entry. The helper's log names what is in use
(`helper: delays: preset Balanced; waveOut: /Q 60 ms, ...`). The INF
writes `Preset` with its "keep what is there" flag (2), so an update
does not undo your choice.

**The compatible path as a choice.** The string `Compatible` beside it
is `/NODS` as a setting: with `1` the helper opens no DirectSound at
all, and digital sound and FM go through waveOut also where the driver
has hardware buffers. It is `0` after the installation. The page has it
as a check box, for comparing the two paths on one PC and for a card
where the direct path gives trouble. `/NODS` on the command line keeps
the compatible path whatever the value says.

**The timer fix's switch.** A second check box, "Fix the timer for DOS
games", is the string `TimerFix` (section 15, "The switch"): set unless
the value is `0`. Beside it the page shows the helper's word when the
fix is not as the box says, and nothing else: `(not on this Windows
version)`, `(after a restart of Windows)`, `(could not be installed)`
(the status string `Timer`). Turning it off takes effect when the
helper starts anew, and so does turning it on where the VxD has its
hooks installed.

**Emulate OPL3 chip for Windows games.** A third check box is the string
`WinFM` (section 16, "The switch"): set only when the value is `1`. It
takes effect when the helper starts anew, in both directions.

**The volume boost.** The string `VolumeBoost` is the gain on digital
sound and FM in dB: `6` or `12`, and anything else is none. The page
has it as a drop-down list (Off, +6 dB, +12 dB), the steps are in
`w98sbcfg.h`, and the INF writes `0` with flag 2. The helper multiplies
its mix by the gain before the soft limiter and passes the same gain to
the VxD for the direct path (section 11), so both paths are as loud.
MIDI is not touched. It is off unless chosen because the limiter bends
what a boost drives above -2.5 dBFS: a game that plays at full level
sounds overdriven with it, and one that is merely quiet has its own
volume settings. `/V dB` on the helper's command line goes before the
value and takes any step from -24 to 24. The helper then writes `Set on
command line: +9 dB` into the status string `Boost`, and the page shows
that beside the list and greys the list. The helper's log has the gain
in use (`helper: volume boost 12 dB, limited samples ...`).

**A change starts the helper anew.** When you choose another preset or
turn a check box and press OK (the sheet has no Apply button), the page
writes the five values and runs the helper's command line from the Run
key with `/RESTART` added. That instance sets the running helper's stop
event, waits until its event is gone (up to 5 s) and then starts as
usual, with the new settings. Windows does not restart. For a game that
is playing: the emulated card runs on in the driver (section 4), so the
game notices nothing, and you hear a pause while no helper plays.
Digital sound comes back with the new helper, through the ring or, a
moment later, through a new DirectSound buffer. In the test VM a helper
restarted in the middle of SBTEST's tones takes the sound over. FM
goes on with the game's next notes: the new helper's OPL3 starts with
the registers the game wrote before (section 12, "A new helper takes
the chip over"), and only a note that was sounding at that moment is
missing.

**The status comes through the registry, on request.** A 16-bit DLL
sees neither the helper's memory nor the driver's. So the running
helper has a hidden window of the class `W98SBHS`. The page looks for
it once a second (`FindWindow`: found means the helper runs, and the
helper only runs with the driver) and posts it a message. The helper
takes its messages in every round of its loop, and on that message it
writes its strings to `HKEY_LOCAL_MACHINE\Software\W98SB\Status`, only
those that have changed: `Driver` (`Running`, with a word about
`BLASTER` when that is not the card's, section 6), `Digital`, `FM` and
`Buffers` as the page shows them, `Path` (a letter each for digital
sound and FM: `D` DirectSound, `C` the compatible path, `?` not known
yet, and a `*` after them when an option on the command line overrides
the preset),
`Timer` (why the timer fix is not as its switch says), `Boost` (what
`/V` on the command line sets in place of the volume boost), `Detail` (the
exact reasons, for the export), `Log` (the path of its `/LOG` file) and
`Export` (the export's answer, below). It writes below `Software\W98SB`
only while that key is there, so a helper that still runs after the
removal does not bring it back. The helper also writes them when it
starts and when it ends, and when it finds no driver it writes why
(`Driver` = `Not loaded ...`) before it ends, so the page can say that
without the helper. The path a line names is the one in use, or the one
last taken when nothing plays. Nothing is ever posted *and waited for*:
a helper that hangs cannot hang Device Manager, and the page cannot
hold up the helper, whose loop is the sound.

**Few words on the page.** The texts themselves are in
`win98/devmgr/w98sbui.rc` and in the helper (`status_write`), and the
root `README.md` explains them to the user. A status line names the
path and, for the compatible path, one of four short reasons
(`compat_text`). The exact reason is in the log and in the export.
`Buffers` is one figure per kind of sound for the path it takes, the
time sound is buffered ahead: on the compatible path digital sound `/Q`
+ `/P` and FM `/Q` + 20 ms (the helper's `OPL_LAT`, FM's fixed reserve
there), on DirectSound digital sound the lead in use (`/DL`, or what
the automatic lead of section 14 has made of it) and FM `/FL` + 3 ms
(`OPL_LAT_DS`). While a path is not known, both are shown. The line
under the presets is the same figure for the preset that is selected,
computed by the page from the shared table and `Path`. It is greyed
while an option on the command line overrides the preset, because then
the row above has the figures in use. While the helper does not run,
the status lines show a dash and that line is empty: the last run's
values would read like the present.

**The status lines place themselves.** Each line is as high as its
text needs at the width the dialog gives it, and the next one follows
directly: the page measures the texts with `DrawText` whenever one has
changed and moves the controls. So there are no empty lines between
them, with any font.

**"Export log" is the helper's work.** A 16-bit program writes no long
file names with the old file functions, and the page may not wait. So
the button starts `W98SBH.EXE /EXPORT` from the DLL's own folder and
returns. That short-lived instance asks a running helper for a fresh
log (the `/SAVELOG` event, then 0.7 s), finds the desktop in
`HKEY_CURRENT_USER\...\Explorer\Shell Folders`, `Desktop`, and writes
`W98SB-log.txt` there: the date, the status strings, the
settings, the Run value and then the log file. Without a log file (no
`/LOG`, or the helper never ran) the status alone is written. The file
is written anew each time, because one known name is easier to find and
to send than a growing row of dated files, and its first line has the
date. What to tell the user goes into the status key's `Export` string.
The page has emptied that before and looks for it four times a second,
for ten seconds at most, and shows it in a message box: the full path,
and when the helper is not running or wrote no log, that too.

**Tested** by hand in the test VM (Windows 98 SE), with the keyboard
and screenshots ([testing.md](testing.md) "The page in Device Manager"
has the steps and what each state of the page shows there), and in
daily use on a real PC. Large fonts are not tested: the layout is in
dialog units and the lines are measured with the page's font, so it
should follow.

## 14. The automatic lead

On the direct path the VxD writes a game's sound a fixed lead beyond
DirectSound's write cursor, 5 ms by default (section 11). That is right
for a game whose sound the VxD takes every millisecond or two. It is too
little for a game that lets the VxD in only now and then. This section
says how the lead finds its own length and what happens when no lead is
long enough.

**Why a fixed lead fails.** The VxD takes sound from the game's DMA
buffer at its 1 ms time-out and at the game's own accesses to the
card's ports. A game that runs the PC's timer itself gets the time-out
at its own rate (section 15): Epic Pinball and One Must Fall 2097 every
16 ms in their menus and every 5 ms in play. A piece of sound is as
long as the time between two polls, and of a piece longer than the lead
a part comes after the play cursor has passed its place. On a real PC a
session of Epic Pinball has 3308 gaps with a fixed lead of 5 or 10 ms,
where Doom and Duke Nukem 3D have 9.

**A poll where the program sets its timer.** A poll more is worth more
than a longer lead. With the timer fix (section 15) VTD calls W98SB's
hook at every count a program writes to the timer, in the program's own
context, and the card catches up there as at one of its own ports. Epic
Pinball sets the timer when its wait for the retrace is over. Without
this poll its sound comes in one piece of 10 to 20 ms a frame (the
wait, and one timer period after it with no tick), with it in two.

**The control** is in `win98/core/direct.c`, beside the writer, and
`win98/tests/test_direct.c` runs it on the host. The helper gives the
lead to start with (`/DL`) and the limit (`/DLMAX`), both from the
preset: 5 ms and 20 for Aggressive, 5 and 40 for Balanced, 10 and 60
for Relaxed. 20 ms covers pieces up to the 16 ms of Epic Pinball's
menus, 40 ms the intervals between 20 and 50 ms that a session of it
shows a hundred times, and 60 ms is for a PC where Balanced is not
enough. More than that is the helper's queue anyway (90 ms with
Balanced), so beyond the limit the compatible path is the better place.

- **Pieces that begin behind the write cursor make it grow when they
  keep coming.** A poll's piece of sound begins where the last one
  ended, and it is as long as the time since. When that is more than
  the lead, the piece begins behind DirectSound's write cursor. No gap
  is counted there, but the card plays what is written between its
  cursors only more or less: Epic Pinball's music crackles on a real PC
  with a seventh of its frames written there. A piece that begins up to
  half the cursors' distance behind the write cursor is let pass: Doom
  and Duke Nukem 3D do that all the time on a real PC, where their own
  timers make pieces of 5 to 10 ms, and sound clean with a third of
  their frames between the cursors. Four pieces deeper than that within
  10 s (`DSD_AUTO_SHORT_MS`) make the lead grow by what the worst of
  them lacked and 2 ms more, so that the pieces begin beyond the write
  cursor. A piece that no lead within the limit would cover is a hole
  and is left to the next rule.
- **Gaps make it grow when they keep coming.** A piece that comes too
  late now and then is a hiccup, every game has them, and the lead
  stays. Four gaps within 2 s (`DSD_AUTO_GAPS`, `DSD_AUTO_WINDOW_MS`)
  say the sound comes in pieces: the lead grows by what the worst of
  them lacked and 2 ms more (`DSD_AUTO_MARGIN_MS`), up to the limit.
  The sound moves that much further ahead at once, which makes this gap
  that much longer and no other break.
- **Pieces much longer than the lead keep the lead they give**, once
  three of them have come within 2 s (`DSD_AUTO_JUMPS`). A stream's
  first piece lies from the write cursor on. When it is more than 10 ms
  longer than the lead, the time-out starts the stream anew, and with a
  game like this every piece is a first one, laid down by the cursor of
  its moment, with seams between. From the third such piece on the lead
  becomes what the piece gave (plus the margin), as long as that is
  within the limit, and the pieces lie end to end. One long piece, a
  stream that starts late, changes nothing.
- **It comes down slowly, and not below what the pieces need.** After
  30 s without a gap or a short piece (`DSD_AUTO_CALM_MS`) the lead
  goes down by 1 ms, and again every 30 s, until it is where it
  started, but only while the longest piece of those 30 s would still
  begin beyond the write cursor with the margin to spare. So a game
  keeps the lead its pace needs for as long as it plays that way. The
  drift correction (section 11) takes the surplus out, one frame per
  10 ms, so nothing is heard. Slowly, because a lead that comes down
  quickly finds the game's gaps again every few seconds.
- **A new buffer goes on from there, for the same program.** A game
  that changes its sample rate gets a new buffer. It takes up the lead
  the last one had reached, less the steps the time since would have
  taken off. When another DOS box takes the card, that is forgotten
  (`dsd_forget`): the next game starts with the lead it is given.
- **`/DL` alone on the command line** is the lead to start with, and
  `/DLMAX` the limit. `/DLMAX 0`, or a limit that is not above `/DL`,
  keeps the lead fixed.

**When the limit is not enough**, as the last resort. The helper looks
every 10 s while the VxD writes. Three such periods in a row with the
lead at its limit and 50 or more gaps in each, and it takes the buffer
back: the game's digital sound goes through the ring and the helper's
mix, where 90 ms are buffered. The log says `digital sound goes through
waveOut: sound arrived too late for DirectSound, also with the longest
lead`, the Settings page `Compatible path (sound arrived too late)`. A
minute later the next sound tries DirectSound again. A lead that is
fixed on the command line never falls back by this rule.

The rules are slow on purpose. Duke Nukem 3D plays cleanly at 5 ms with
a few dozen gaps an hour, and quicker rules (two gaps within 2 s, a
lead kept from one game for the next, a fall-back after 20 gaps in
10 s) leave it at 36 ms with one fall-back in a session on a real PC.
So hiccups are not counted as a pattern, the lead is not carried over
to another program, and the fall-back needs half a minute of steady
trouble.

**What the page shows.** While the VxD writes, the Buffers row's figure
for digital sound is the lead in use, so a raised lead can be seen
there (section 13).

**On the host** `win98/tests/test_direct.c` runs each of these rules
against a model of a sound card (`make test`): holes of 25 ms every
100 ms end in a lead of 27 ms with no further gap, 15 calm minutes
bring it back to 5 ms in 1 ms steps, Epic Pinball's frame (20 ms of
every 25 without a poll) gives a lead of 23 ms that stays, and a poll
every millisecond with a hiccup now and then keeps its 5 ms.

**On a real PC** (the Audigy 2 ZS, Balanced) Epic Pinball's demo ends
with a lead of 16 ms, 19,876 of 3.4 million frames between the cursors
and clean music. Duke Nukem 3D stays at 5 ms and Doom goes to 8 ms, and
both sound clean. The test VM's software buffer has a cursor that
leaps, so its figures say nothing about a real card.

**Is the program held up?** A game that misses its vertical retrace
loses a whole frame, which the eye sees as a hang, and what takes the
PC's time from it at the wrong moment may be W98SB's own work. Three
lines of the helper's log show it, on either path:

- `program: its port accesses while a transfer ran, the time between
  two` is counted in the VxD. A game reads the DMA count or the card's
  status many times a frame, so a time in which the game did not run is
  a long interval there.
- `program: the driver's time in one of them` and `in a time-out` is
  what the VxD itself took (where the time stamp counter's rate is
  known). A time-out runs with interrupts on, so its figure includes
  any other driver's interrupt handler that came in between, and the
  VxD's own work in a poll is bounded by half a lap of the game's DMA
  buffer. In a session of Duke Nukem 3D and Doom on a real PC 62 of
  168,000 time-outs take 0.2 to 1 ms and all but one port trap under
  20 us.
- `helper: a round's work while a stream runs took` is what one round
  of the helper's loop took, calls into the sound card's driver
  included.

`/CP ms` makes the helper report the DirectSound cursors to the VxD
less often than in every round (5 ms): the VxD extrapolates between two
reports. On a real PC reports every 50 ms change nothing for the game
and put more frames between the cursors (2.7 % against 0.6), so 5 ms
stays.

## 15. The card's clock and the timer fix

A DOS game sets the PC's timer to its own rate, and Windows 98 stands
between the game and the timer chip. This section says what Windows
does there, what clock the emulated card runs on, and how the timer
fix gives a game the timer it asked for and keeps Windows' clocks
right while it does.

**How it was measured.** `TICKTEST.EXE` ([testing.md](testing.md) "The
clock test") treats the timer the ways games do and prints how far
apart its timer interrupts come. Each finding below says where it is
from: the test VM (QEMU with KVM, Windows 98 SE, with the CPU's time
stamp counter as the measure for the spacing of time-outs and for
VTD's clock) or a real PC (a 3.2 GHz CPU, Windows 98 SE: `TICKTEST`,
Epic Pinball's demo and the helper's log). The VM's timer chip is not
a real one in the one respect that matters most here, and "What VTD
does with the timer's ports" says how.

**What Windows 98 does with the timer.**

- VTD hands the timer chip to a DOS program that programs it. While
  the program leaves the timer at 18.2 Hz (a count of 65536), the chip
  counts from about 1190, which is the 1 ms W98SB asks for with
  `VTD_Begin_Min_Int_Period`. As soon as the program writes another
  count, the chip counts from that: 19886 for 60 Hz, 6313 for 189 Hz.
  `VTD_Get_Interrupt_Period` goes on saying 1 ms (VM).
- VMM's time-outs are handled at the timer's interrupts and nowhere
  else. So a 1 ms global time-out comes at the program's rate: 16.7 ms
  apart at 60 Hz, 5.3 ms at 189 Hz (VM, and the same spacing in the
  helper's log on a real PC).
- A DOS program's `CLI` is real. V86 code runs with IOPL 3 and without
  the CPU's virtual interrupt flag (the trap frame of a port access
  shows flags 33046h, CR4 has VME clear). While a program keeps
  interrupts off, and inside its interrupt handlers until they say
  `STI`, no interrupt is taken at all: no time-out, no event, no
  interrupt procedure of any VxD. With interrupts off for 60 ms the
  time-outs are 53 to 57 ms apart (VM).
- `VTD_Get_Real_Time` counts the timer's periods as they end and adds
  what the chip has counted of the running one. Interrupts off for
  longer than a timer period lose the periods in between: ten
  stretches of 60 ms in a second, with the chip at 1 ms, leave VTD's
  clock at 645 ms for 1020 ms (VM). Read in an interrupt procedure it
  can be up to a timer period behind its last value.
- In the VM, VTD's clock also loses time whenever a program writes a
  new count before the old one has run out: 560 to 610 ms a second in
  `TICKTEST`'s phase `frame`, 710 to 910 ms with Epic Pinball in play.
  That is QEMU's timer, not Windows. On a real PC VTD's clock keeps
  time through the same game.

**The card's clock** (`now_ticks` in `win98/vxd/main.c`). On a CPU that
says its time stamp counter keeps one rate (CPUID 80000007h, EDX bit 8,
from Intel's and AMD's CPUID documents) the card's time is that
counter, converted to VTD's unit of 1/1193182 s. Its rate is measured
against `VTD_Get_Real_Time` from `Init_Complete` on, in windows of
250 ms taken by a global time-out. VTD's clock can only lose time
there, and a window in which it did shows too high a rate, so the rate
is the lowest one that three of the last 16 windows share within 0.1 %.
It is measured once, before a DOS program can have the timer, and kept.
On a real PC four windows gave 3,200,023 kHz for a 3.2 GHz CPU. On
every other CPU the card's clock is `VTD_Get_Real_Time`: a counter that
changes its rate with the CPU's speed would be worse than VTD's clock,
which keeps time on a real PC. `Clock=0` chooses VTD's clock anywhere,
and `Clock=2` the counter on any CPU that has one, which is what the
test VM needs: its CPU does not report the bit, and its VTD's clock
loses time as said above. Either way a value behind the last one given
(by up to a second) is not passed on. The helper's log has two `clock:`
lines: the counter's rate, how far `VTD_Get_Real_Time` fell behind and
got ahead while sound ran, and how the time-outs of a running transfer
were spaced.

What no clock changes: the time-out comes at the program's timer rate,
and nothing at all runs while the program keeps interrupts off. The
card then catches up at the next time-out or port access, with the
right time (section 4, a late poll). On the direct path the lead has to
cover those pieces (section 14).

**What VTD does with the timer's ports.** Read from the VTD of Windows
98 SE (version 4.10, inside the VM's `VMM32.VXD`, taken apart with
`tools/w4le.py` and a disassembler). Addresses are object:offset.

- VTD traps ports 40h and 43h, nothing else of the chip (handlers at
  6:0078h and 6:000Ch, installed at `Sys_Critical_Init`). At its start
  it writes the control word 34h and the count 0 to the chip itself
  (A:0110h), so counter 0 runs in mode 2 under Windows.
- A VM's control word for counter 0 never reaches the chip. VTD keeps
  the mode (2 or 3) for the VM's own readings and nothing more, not
  even that a control word came. Latch and read-back commands are
  answered from VTD's books, and control words for the other counters
  go through.
- A VM's count is complete with its second byte. VTD hands it to
  `VTD_Adjust_VM_Count` (section 3), raises it to 1191 when it is lower
  and, when the VM has the focus (the VM named by the last
  `Set_Device_Focus` for all devices or the keyboard's, and the System
  VM once that VM is suspended or ends: 1:0497h, 5:0000h), programs the
  chip (1:04DEh). A count of 65536 means Windows' own period instead.
  The same count as before is not written again.
- Programming the chip is two bytes to port 40h and no control word.
  VTD first waits, with interrupts on, until the counter is neither
  within 20 ticks of its end nor within 10 of its start. On an 8254 such
  a count takes effect when the running period ends.
- VTD's books fit that. At each IRQ 0 (1:0584h) it adds the period it
  believes has just ended to its 64-bit clock and takes the count it
  wrote last as the period that begins. `VTD_Get_Real_Time` (1:0368h) is
  that clock plus what the chip has counted of the running period.
  From the same sum VTD hands VMM the milliseconds that passed
  (`Update_System_Clock`, 1:027Ch), which is `Get_System_Time`,
  `timeGetTime` (VTDAPI asks `Get_System_Time`) and `GetTickCount`. And
  each 65536 ticks of it are one tick of the BIOS count VTD keeps
  (1:05E8h), from which `VTD_Get_Date_And_Time` (1:0725h) makes Windows'
  time of day and which interrupt 1Ah reads and sets in every VM
  (1:0520h). The focus VM gets its interrupt 8 at every IRQ 0 when it
  has set a rate of its own, and at each of those ticks when not.

That explains what was measured. QEMU's timer starts anew at a count
without a control word, which VTD's books do not expect: there VTD's
clock loses what was left of the period. On a real PC the books are
right, and a program's count waits for the end of the running period
although the program sent a control word.

**What that does to a game.** Epic Pinball's timer handler (ep1.exe,
handler at 2FBEh, main loop at 1243h) writes the control word 34h and
the count 6300 at every tick. The third tick of a frame first writes
34h and FFFEh, waits with interrupts off until the vertical retrace
begins (bit 3 of port 3DAh), and then writes 34h and 6300. On a PC
without Windows each of these starts the chip at once. Under Windows 98
on a real PC, whenever that wait outlasts the running period of
5.28 ms, the chip has just begun to count FFFEh, and the 6300 waits
54.9 ms for its end: the game stutters, and its sound, which it mixes
in the timer interrupt, breaks. `TICKTEST`'s phases `epic`, `epicmiss`
and `epicnm` do the game's writes and show it without the game: about
110 intervals of 55 to 60 ms in 10 s, and none in `epicnl`, which
leaves out FFFEh. Every such interval follows a tick whose wait for the
retrace was longer than 5.2 ms. The VM shows none of it.

**The timer fix** does what the program asked for: a count that came
with a control word starts the chip anew, and a count alone is left to
VTD, whose way is the 8254's then. It has four parts (`win98/vxd/main.c`,
"the timer fix", and the arithmetic in `win98/core/timerfix.c`):

- *Seeing the control word.* A trapped port access reaches ring 0 as
  the VM's general protection fault, and a fault hook sees it before
  VMM hands the access to the port's owner. W98SB hooks fault 0Dh for
  V86 code (`Hook_V86_Fault`) and for protected-mode programs
  (`Hook_PM_Fault`), with hook procedures of the Windows 95 kind, so
  that the fault always goes on to the handler before ours. The hook
  only reads, and only for the VM with the focus: after up to four
  prefixes an `OUT` with the port in the instruction or in DX (E6h,
  E7h, EEh, EFh), port 43h, and in AL a control word for counter 0 in
  mode 2 or 3 (written as 2 and 3 or as 6 and 7). The six bytes are
  read only where the instruction can be: within the code segment's
  limit (`LSL`, and the base from `_SelectorMapFlat`) for a
  protected-mode program, within the segment's 64 KB in V86 mode. What
  it saw is remembered until that VM's next count and forgotten when
  the focus moves. String output to the port is left out.
- *Starting the chip.* `VTD_Adjust_VM_Count` is VTD's own opening: it
  calls the service with every count a VM has completed, before it
  programs the chip, and the service does nothing by itself. W98SB
  hooks it (`Hook_Device_Service`), lets whoever hooked before have the
  count first, and when a control word came with the count, reads the
  counter with interrupts off, writes 34h and the count, and the chip
  starts anew. VTD's own write of the same count follows and changes
  nothing. It acts only where VTD is about to program the chip with the
  VM's count: the VM has the focus (W98SB follows the same control
  messages as VTD), is not the System VM, and the count is not 65536.
  Within 100 microseconds of a period's end VTD keeps off the chip
  until the next period has begun, and the count VTD wrote last is
  loaded first. There the hook waits for that start itself, with
  interrupts off, and starts the chip anew then. Without that, a
  retrace wait of just one period leaves intervals of 27 and 60 ms
  (three in 50 s of `TICKTEST` on a real PC).
- *Keeping Windows' clocks right.* VTD credits a period it believes has
  ended at each IRQ 0, so a period that is cut short is credited whole,
  and VTD's clock gains what the counter had left, less the new count
  (and loses when the new count is the longer one). W98SB adds
  up what the counter read, less the new count, less the time from that
  reading to the chip's start. That time has two parts. The time stamp
  counter gives the one up to the count's last byte, in parts of a tick
  (without a known rate, the chip itself times the port accesses). What
  the chip then takes to start is a tick by its data sheet, and W98SB
  counts that at first. Where the counter's rate is known it measures it:
  one reading 10 ticks after a start, with interrupts off about 12
  microseconds longer, until 256 starts have given a good one (320 are
  tried at most). The mean counts from then on, and the VxD's log has it
  (`timer: the chip starts ...`). What is less than a tick is kept for
  the next start.
  Two more hooks take the sum out where VTD hands time on.
  `VTD_Get_Real_Time` returns VTD's value less the sum and never a
  value behind the last, to VTD's own newer services as well (the ones
  at 1:0A60h and 1:0BBFh call it as a service). `Update_System_Clock`
  gets fewer milliseconds while VTD is ahead and up to 8 more a call
  while it is behind, and `Get_System_Time`, `timeGetTime`,
  `GetTickCount` and VMM's time-outs follow. The time of day is behind
  no service: VTD counts it at IRQ 0, and a hook on
  `VTD_Get_Date_And_Time` would only hide the error from Win32 programs
  while the DOS boxes' own counts stayed wrong. So the helper takes the
  same sum out of it with `SetSystemTime`, which ends in VTD's count
  through interrupt 1Ah: whenever a second has come together, five
  seconds at a time at most. Windows cuts the time it is given to whole
  ticks of 55 ms, so the helper reads the clock again after each step and
  counts what it really moved. A reading that cannot be right, because
  something else set the clock in between or Windows held the helper up,
  is not used, and the step then counts as asked for. What the steps
  really moved is summed up in the shared memory, so a helper started
  anew goes on from there. Nothing else moves Windows' time of day.
- *Between a start and the next IRQ 0* the sum is not enough. VTD finds
  the counter above the last one it read, takes its period for over
  (1:0385h) and is wrong by up to the whole new count, 55 ms with
  FFFEh. Read once in that moment, a clock that never goes back would
  stand still for 55 ms, and a driver that waits a few microseconds by
  it would hold the whole PC for so long. So until VTD's clock has moved
  on, which it does at IRQ 0, both hooks take the time from the chip:
  the time of the start and what the counter has done since. The hooks
  find VTD's books (its clock, the running and the next period, the
  lowest count read) through the instructions of `VTD_Get_Real_Time`,
  which are checked first. 0.7.0 to 0.8.1 lack this. On a real PC with
  a WDM driver for HD Audio, `TICKTEST`'s `epic` has 17 intervals of 12
  to 55 ms in 10 s there while Windows plays a WAV file, and none
  without sound or in `epicnl`. With this clock `epic` has none with the
  WAV file either (one run). In the VM 24 of 24 waits of 50
  microseconds right after FFFEh took longer than 0.2 ms with that
  clock, and none of 24 takes longer than 61 microseconds with this one.

The fix rests on how this one VTD keeps its books. So the VxD installs
it only where it finds them: VMM 4.10, a VTD with 18 services whose
`VTD_Adjust_VM_Count` is a bare return and whose `VTD_Get_Real_Time`
begins with the bytes read above (`Get_VMM_Version`, `Get_DDB`). On
anything else the log says so, the Settings page says "(not on this
Windows version)" beside the check box, and nothing is hooked.

**The switch** is the registry value `TimerFix` under
`HKLM\Software\W98SB`, a string like its neighbours, "1" from the INF
and anything but "0" meaning on. It is the one place the VxD can read
when Windows starts and the Settings page can write (section 13). With
"0" at `Device_Init` the VxD hooks nothing. Otherwise the five hooks
are installed for good, since a static
VxD does not unhook, and they act while the switch is on: the page
writes the value and starts the helper anew, and the helper passes it
to the VxD (`W98SB_IOCTL_TIMERFIX`). Switched off that way, the fault
hooks pass on after one comparison, the service hook after the call
before it, and the clock hooks go on taking out what was summed.
Switching it on after a start with "0" needs a restart of Windows, and
the page says so.

**Measured on a real PC** (the Core i5-3470, Windows 98 SE, `TICKTEST
/G /E` and Epic Pinball's demo for two and a half minutes on the direct
path). `epic` has 1895 timer interrupts, all less than 7 ms apart,
where there are 110 intervals of 55 ms without the fix. `epicnc`, which
writes the same counts without control words, keeps its 109 long
periods, as the chip's rule says. In the demo 42,894 control words are
seen in 4.5 million faults and the chip is started 42,891 times. The
hooks' sum for VTD's clock is 10,287 ms, and the time of day is within a
second after it. The game's play is smooth and its
sound whole. In each of the game's frames one time-out interval is 10
to 20 ms long: FFFEh starts at once, so no timer interrupt comes during
the wait for the retrace, as on a PC without Windows. Comanche 3, Duke
Nukem 3D, Doom, FastDoom, Terminal Velocity, Commander Keen, F-22 and
Warcraft II play with it too ([compat.md](compat.md)).

**How well the clock is kept.** The parts of a tick, the chip's own start
and the reading after each step are there because of what is lost
without them. That was measured on another real PC (a Core i3-540)
against a clock set over the network: the time of day is read as the
moment the 2 s time stamp of a file steps on, good to about 10 ms.
Without a game it gains 0.08 s an hour, which is taken out of the
figures here. Without the helper, 184,026 starts of the chip in Epic
Pinball's demo cost it 41,140 ms. The sum in whole ticks says 40,716 ms,
so each start loses 2.3 microseconds (2.7 ticks) that it does not have.
The log shows the same: against the time stamp counter VTD's clock falls
2.27 microseconds per start further behind than the sum. With the helper
the clock ends 1,216 ms behind after 186,621 starts and 41 steps, the 15
ms not yet set right taken out. The starts account for 430 ms of that
and the steps for 787 ms, 19 ms each. A Win32 program reads the time of
day in whole ticks of 55 ms, cut to 10 ms, and the losses fit a
`SetSystemTime` that cuts again to whole ticks. The steps are 1,008 ms
on average, which is 18.35 ticks, and the 0.35 is the 19 ms. Steps of
5,000 ms, as the helper makes them after a time without it, are 91.03
ticks. The cut of the reading is mostly larger than the 0.03, so most of
them lose a whole tick: 50 ms on average over eight steps. At the demo's
pace, about 210 starts a second with its pauses, all this makes about 5
s in an hour.

With these corrections, 130,357 starts and 29 steps in Epic Pinball's demo on the same
PC leave the clock 34 ms from where it should be (ahead, the 413 ms not
yet set right taken out), which is about what the measurement is good
to. Without them it would be 860 ms behind. By the log the sum differs
from VTD's clock against the time stamp counter by 17 ms, 0.13
microseconds per start. The chip starts 1.48 ticks after the count is
written there. On the Core i5-3470, 411,305 starts and 92 steps in 34
minutes of the demo leave the clock 43 ms ahead, its drift without a game
not taken out. By the log the sum is 37 ms off there, and the chip
starts after 1.51 ticks.

The host test (`win98/tests/test_timerfix.c`) has a model of each part. In the model of the chip the sum is about 10 ms off after an
hour with 200 starts a second. In the model of Windows' clock about 170
steps, a good hour of such a game, leave it some tenths of a second off,
also when Windows holds the helper off in every step. In the VM a small
program set the time of day 30 to 100 times in a row by 1 or 5 seconds
with the helper's arithmetic and compared it with the time stamp
counter: what was counted and what the clock did differ by 1 to 2 ms a
step, and by 30 to 34 when each step counts as asked for. Whether the
sum is right to the microsecond on a real chip the VM cannot show: its
chip starts anew with VTD's own write too.

**In the VM** QEMU's timer starts anew at every count by itself, so
the VM cannot show the cure. It shows that the hooks see what they
should (`TICKTEST /G`: 4473 control words, 4471 starts, 854 counts of
`epicnc` left alone), that a read of a trapped port costs `TICKTEST`
the same with the fault hooks as without (2144 cycles for the DMA
count, 2036 to 2491 in runs without), and that the sum is right for a
timer that starts anew: logged once a second, the hooked
`VTD_Get_Real_Time` and `Get_System_Time` are within 6 ms of each
second where VTD's own clock makes 564 and 750 ms. The arithmetic
and the decoding have host tests (`win98/tests/test_timerfix.c`).

**Other ways that were weighed** (section 10 has the decisions):

- *Trapping ports 40h and 43h ourselves.* `Install_IO_Handler` refuses
  a port that has a handler, and no service gives the address of the
  one `Remove_IO_Handler` takes away, so VTD's could not be called
  after ours. VTD installs it at `Sys_Critical_Init`, before a hook on
  `Install_IO_Handler` could catch the address.
- *Hooking what VTD calls when it programs the chip.* It calls nothing
  there: the two bytes are written inline.
- *`VTD_Disable_Trapping`* for the game's VM lets its writes reach the
  chip. VTD then knows nothing of the chip's period, and its clock and
  the VM's interrupt 8 rate run wrong.
- *Other time-outs and timers.* `Set_VM_Time_Out` and Windows 95's
  `Set_Async_Time_Out` are driven by the same timer interrupt. The
  local APIC's timer and the HPET need a vector and a routing that
  VPICD does not know, the ACPI timer only counts, `Hook_VMM_Fault` is
  not for hardware interrupts (ddk31), and IRQ 0 is VTD's, unshared.
- *A lightweight VM around the game* would have to emulate the timer
  chip, the interrupt controller and the VGA's retrace bit against real
  time, which is the same timer problem one level down.

## 16. FM for Windows programs

A few 16-bit Windows programs write to the FM chip's ports themselves
instead of using Windows' MIDI output. Warpath 1.0 does it for its
sound effects, with the C run-time's `outp(388h)` and `outp(389h)`.
Windows 98 runs such a program in the System VM, and W98SB passes the
System VM's port accesses on to the real ports (section 2). On a PC
without an OPL chip nothing answers there, and the program is silent.

**The switch** is the registry value `WinFM` under
`HKLM\Software\W98SB`, the Settings page's check box "Emulate OPL3 chip
for Windows games" (section 13). With `1` the System VM's accesses to
388h-38Bh go to the emulated chip instead. The VxD reads the value at
`Device_Init`, and the helper passes it on whenever it starts
(`W98SB_IOCTL_WINFM`), so a change on the page acts without a restart
of Windows. The VxD's log then has the line `winfm: ports 388-38B of
the System VM are the emulated FM chip's (WinFM=1)`, and `winfm: the
System VM writes the FM ports` at the first write. With any other
value every access of the System VM goes to the real ports as before.
The INF writes `0` and keeps a value that is there. The key `WinFM=1`
in `[W98SB]` (section 6) switches it on whatever the registry says: it
is for the test VM's runs, which set `SYSTEM.INI` keys.

It is off by default because the same ports belong to a real OPL chip
and to the 16-bit FM MIDI drivers of Windows, where a PC has them:
with the switch on, their writes play through the helper and the real
chip hears nothing.

**What is emulated for the System VM, and what is not.** Only the four
FM ports. The Sound Blaster's own ports (2x0h-2xFh, with the FM chip's
second address at 2x0h-2x3h and 2x8h-2x9h), the MPU-401 and the DMA
channels' ports are passed through for the System VM whatever the
switch says: that is where the Windows driver of a real Sound Blaster
talks to its card. The trap needs nothing new. `Install_IO_Handler`
traps a port in every VM, and W98SB's handler has always been called
for the System VM too. It only chose the real port there.

**No owner.** A write from the System VM does not make it the card's
owner (section 2). It claims no IRQ, stops no transfer, touches no DMA
channel and does not poll the transfer. A DOS game that plays digital
sound keeps playing while a Windows program plays FM.

**One synthesizer, two sets of ports.** The helper has one OPL3, and
the register writes of the DOS boxes and of the System VM reach it in
the order they come, as `W98SB_REC_OPL` records with the VxD's time
stamp. What each side has for itself is the part of the chip that
lives in the VxD (`sbcore.c`, `struct opl_front`): the two index
registers, the timers and the status register. Windows switches
between VMs at any instruction, so with one index register a Windows
program's index write between a DOS game's index and data write would
send the game's data to the wrong register. With separate timers a
chip test in one VM (reset the timers, start one, read the status)
cannot be spoilt by the other's. The voices themselves are shared. A
Windows program and a DOS game that both play FM write the same nine
or eighteen voices and are heard in each other's sound, as two
programs at one real chip would be. A DOS game that leaves the chip in
OPL3 mode (register 105h) leaves it so for a Windows program that
writes OPL2 registers only, and such a program's voices then need the
output bits of registers C0h-C8h, which an OPL2 program does not set.
That is the same between two DOS games (one emulated card for all DOS
boxes).

**The status.** A read of 388h from the System VM returns the System
VM's status register with its timers, by the same rule as for a DOS
program: a timer runs out after its time or after its share of status
reads (section 10). Reads of 389h-38Bh return FFh. Warpath does no
chip test. It reads 388h 6 times after an index write and 35 times
after a data write as a delay, and gets 0 each time.

**The helper needs nothing new.** It opens its sound device when
records come and closes it when none have come for the idle time
(`/IDLE`). Neither depends on a DOS VM owning the card: the helper
looks at the ring only. The FM time stamps are the VxD's clock in both
cases.

**Tested on a real PC** by ear: Warpath's FM effects play as they should
([compat.md](compat.md)).

**Tested in the VM** with Warpath 1.0 (the registered version, which
its author made free), "FM Synth" on and "WAV File" off in its
options, a solo game, the helper recording (`/NODEV /WAV`). With
`WinFM=1` the helper's log counts about 2000 register writes in two
minutes and the recording has the game's sounds: two short tones when
the game begins, a tone of 5 s near 195 Hz when a left click in the
sector screen sends the ship off, and a burst of 1.7 to 3.2 s for each
of three laser shots (right clicks), two of them around 2.2 kHz.
Without the key the same session writes nothing to the ring and the
recording is silent.

The SBTEST suite passes with the switch on, and FMTEST in a DOS box
finds the chip at 388h, 220h and 228h and plays its two notes into the
recording. With the suite running in a DOS box while Warpath fires
(`Verbose=2`), the VxD's log shows about 200 register writes of the
System VM between the suite's six transfers and during them, one
`owner:` line for the DOS box, and every SBTEST result is PASS
([testing.md](testing.md) "Warpath in the test VM"). Warpath does not
test the chip, so `WINFM.EXE` (`win98/tests/winfm/`) does: a Win32
program that resets the timers, starts timer 1 and reads the status at
388h. It reads 00h, C0h and 00h with the switch on and FFh three times
without it, in the VM, which has no FM chip. Its port accesses are
trapped like a 16-bit program's. The core's part has a host test
(`win98/tests/test_sbcore.c`). What is not tested is in
[open-points.md](open-points.md).

## 17. ADPCM playback

Some early Sound Blaster programs keep their digital sound in the
card's own compressed form, Creative's 8-bit ADPCM, and let the DSP
unpack it. Duke Nukem II does that for most of its effects. W98SB
decodes it in the core and hands the helper plain 8-bit samples.

**The commands** are the ones of Creative's Sound Blaster Series
Hardware Programming Guide. The compressed data comes through the 8-bit
DMA channel like any 8-bit sound.

| Kind | Samples a byte | Single-cycle | Single-cycle with reference byte | Auto-init with reference byte |
| --- | --- | --- | --- | --- |
| 4 bits a sample | 2 | 74h | 75h | 7Dh |
| 2.6 bits a sample | 3 | 76h | 77h | 7Fh |
| 2 bits a sample | 4 | 16h | 17h | 1Fh |

The single-cycle commands take the block's length in bytes minus one
as two parameter bytes. The auto-init commands take none and use the
length of command 48h. The sample rate is the one of 40h or 41h.

**The reference byte.** With the commands that say so, the first DMA
byte of the transfer is not a byte of codes. It is an 8-bit sample,
the reference: the card plays it as it is, and decoding goes on from
it. A block without a reference byte goes on from where the block
before ended, which is how a program plays a long sound in several
blocks: the first with 75h, the others with 74h. An auto-init transfer
has its reference byte once, at its start. A reset of the DSP puts the
decoder back to the middle (80h).

**The timing** follows the samples, not the bytes, on the card's clock
as for every transfer (section 4). A byte of codes lasts as long as
the 2, 3 or 4 samples it holds, the reference byte as long as one
sample. The core takes a byte from the DMA channel when the time of
all its samples has passed (`xfer_run`), so the DMA count a program
reads moves at the compressed rate, and the block-end interrupt comes
when the time of the block's last sample is over: a block of 501 bytes
with a reference byte in the 4-bit kind is 1001 samples, 91 ms at
10989 Hz. Pause and continue (D0h, D4h), leaving auto-init (DAh), a
masked DMA channel, the late poll and the short block of section 9 act
as for plain 8-bit sound. The decoded samples leave the core as 8-bit
unsigned mono at the transfer's rate, so the helper, its recording and
the direct path (section 11) see nothing special.

**The decoder is behind an interface**, `win98/core/adpcm.h`, and the
core knows that header alone:

| Function | What |
| --- | --- |
| `adpcm_reset(state)` | the decoder as after a reset of the DSP |
| `adpcm_reference(state, sample)` | a reference byte came: decoding goes on from this sample |
| `adpcm_decode(state, kind, byte, out)` | one DMA byte of the given kind into 2, 3 or 4 samples, returns their number |

The state is a block of bytes whose inside belongs to the
implementation. A copy of it is a second decoder, which is what the
tests' encoder relies on. The header says nothing about how a code
becomes a sample.

**The decoder that is linked** is the codec for Creative's ADPCM of
SoX 14.4.2 (`src/adpcms.c`), under the GNU LGPL 2.1 or later. It lives
in `win98/core/sox/` with its notices, the LGPL's text and a README
that lists its origin and every change: the two SoX files are reduced
to the Creative codec, and `adpcm_sox.c` puts the interface on it.
SoX's codec keeps 16-bit samples, so the 8-bit sample sits in its high
byte. When the kind changes without a reference byte, SoX's codec
starts anew from its last sample. Its samples have not been compared
with a real card's. Because of this decoder `W98SB.VXD`
contains LGPL code. The kit says so in `SOXADPCM.TXT`, and the root
`README.md` under "Licenses".

**Another decoder** takes one C file that implements the three
functions, and `make ADPCM=<that file>` ([build.md](build.md) "The
ADPCM decoder"). Nothing in `sbcore.c` changes. The host tests and
SBTEST's ADPCM blocks follow by themselves, because they hold no
decoding rule: their encoder finds each byte by trying all 256 values
through the interface and keeping the one that comes nearest
(`win98/tests/adpcm_enc.h`).

Tested on the host: `test_sbcore` covers the lengths, the timing, the
interrupts, the reference byte, blocks that go on, auto-init and
pause. `test_adpcm` sends a tone through each kind and gets it back
within 24 steps of 256 at every sample and 2 steps on average. In the
test VM `SBTEST /P4`, `/P26` and `/P2` pass and their tone is in the
helper's recording, and Duke Nukem II's intro plays its effects with
the commands 75h, 74h and 77h ([testing.md](testing.md) "Duke Nukem II
in the test VM"). On a real PC the game's effects sound right by ear.
What is not tested is in [open-points.md](open-points.md).
