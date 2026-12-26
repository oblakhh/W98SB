/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * vmm.h - the part of the Windows 9x VMM, VPICD, VDMAD and VTD interfaces
 * W98SB.VXD uses. Open Watcom wcc386 only (pragma aux with the INT 20h
 * dynalink bytes, naked functions).
 *
 * Written for this project; the technique: pragma aux dynalinks, naked
 * jumps for the C-convention services.
 * Every number is an interface fact; its source is listed in
 * docs/design.md section 3, "Services used" (RBIL = Ralf Brown's Interrupt List
 * r61 INTERRUP.F tables 01265-01269; vmd = vmdisp9x's vmm.h / vpicd.h;
 * ddk31 = the Windows 3.1 DDK's Virtual Devices help; doslib = doslib's
 * windows/w9xvmm/dev_vxd_dev_vmm.vxddef).
 *
 * A VxD calls a service with `int 20h; dw service; dw device`; VMM patches
 * that into an indirect call. With bit 15 of the service number set it
 * becomes a jump, which is how the C-convention services are wrapped.
 */
#ifndef W98SB_VMM_H
#define W98SB_VMM_H

#include "w98sb.h"

#ifndef NULL
#define NULL ((void *)0)
#endif

/* the CPU's time stamp counter (Pentium and later) */
u64 rdtsc(void);
#pragma aux rdtsc = 0x0F 0x31 value [edx eax] modify exact [eax edx];

/* CPUID (eax = leaf): the returned EAX or ECX */
u32 cpuid_a(u32 leaf);
#pragma aux cpuid_a = 0x31 0xC9 0x0F 0xA2 parm [eax] value [eax] modify exact [eax ebx ecx edx];
u32 cpuid_c(u32 leaf);
#pragma aux cpuid_c = 0x31 0xC9 0x0F 0xA2 parm [eax] value [ecx] modify exact [eax ebx ecx edx];
/* RDMSR: only for MSRs the CPU is known to have (a missing one faults) */
u64 rdmsr(u32 msr);
#pragma aux rdmsr = 0x0F 0x32 parm [ecx] value [edx eax] modify exact [eax edx];

/* ------------------------------------------------------------ DDB (vmd) */
#define DDB_SDK_VERSION_95   0x0400u
#define UNDEFINED_DEVICE_ID  0x0000u
#define UNDEFINED_INIT_ORDER 0x80000000u
#define DDB_SIG_PREV         0x50726576u
#define DDB_SIG_RSV1         0x52737631u
#define DDB_SIG_RSV2         0x52737632u
#define DDB_SIG_RSV3         0x52737633u

#pragma pack(push, 1)
struct vxd_ddb {
    u32 next;
    u16 sdk_version;
    u16 device_id;
    u8  major_version;
    u8  minor_version;
    u16 flags;
    char name[8];
    u32 init_order;
    u32 control_proc;
    u32 v86_api_proc;
    u32 pm_api_proc;
    u32 v86_api_csip;
    u32 pm_api_csip;
    u32 reference_data;
    u32 service_table;
    u32 service_count;
    u32 win32_service_table;
    u32 prev;
    u32 size;
    u32 reserved[3];
};
#pragma pack(pop)
typedef char vmm_ddb_size_check[sizeof(struct vxd_ddb) == 0x50 ? 1 : -1];

/* control messages (vmd) */
#define SYS_CRITICAL_INIT        0x00
#define DEVICE_INIT              0x01
#define INIT_COMPLETE            0x02
#define SYS_VM_INIT              0x03
#define SYSTEM_EXIT              0x05
#define SYS_CRITICAL_EXIT        0x06
#define CREATE_VM                0x07
#define VM_TERMINATE             0x0A
#define VM_NOT_EXECUTEABLE       0x0B
#define VM_SUSPEND               0x0D
#define SET_DEVICE_FOCUS         0x0F     /* EBX VM, EDX device ID (0: every device) */
#define VKD_DEVICE_ID            0x000Du
#define DESTROY_VM               0x0C
#define DEVICE_REBOOT_NOTIFY     0x17
#define CRIT_REBOOT_NOTIFY       0x18
#define W32_DEVICEIOCONTROL      0x23

struct dioc_params {
    u32 internal1;
    u32 vm_handle;
    u32 internal2;
    u32 io_control_code;
    u32 in_buf;
    u32 in_size;
    u32 out_buf;
    u32 out_size;
    u32 bytes_returned;
    u32 overlapped;
    u32 device_handle;
    u32 process_tag;
};
#define DIOC_OPEN          0x00000000u
#define DIOC_CLOSEHANDLE   0xFFFFFFFFu
#define ERROR_NOT_SUPPORTED      50u
#define ERROR_INVALID_PARAMETER  87u

/* the VM control block's start (vmd VMCB_t; ddk31 cb_s) */
struct vm_cb {
    u32 status;
    u32 high_linear;        /* the VM's first megabyte is also mapped here, in every context */
    u32 client_regs;
    u32 vmid;
};
#define VMSTAT_PM_EXEC     0x00000020u      /* doslib: bit 5, the VM runs in protected mode now */
#define VMSTAT_PM_APP      0x00000040u      /* doslib: bit 6, a protected-mode program is present */

/* I/O trap types (doslib, from the 3.1 DDK's VMM.INC) */
#define IO_BYTE_INPUT      0x00u
#define IO_BYTE_OUTPUT     0x04u

/* Call_Priority_VM_Event flags and boosts (doslib: bit numbers 0-4, boost bits 22, 12) */
#define PEF_WAIT_FOR_STI   0x01u
#define PEF_WAIT_NOT_CRIT  0x02u
#define PEF_DONT_UNBOOST   0x04u            /* the boost stays after the callback returns */
#define PEF_ALWAYS_SCHED   0x08u
#define PEF_TIME_OUT       0x10u            /* doslib: bit 4, EDI holds a time-out in ms */
#define PEF_WAIT_IN_PM     0x80u            /* not from a source we have: bit 7 as remembered from the Win95
                                               DDK's VMM.H. W98SB checks the VM's mode in the callback as well */
#define TIME_CRITICAL_BOOST   0x00400000u
#define HIGH_PRI_DEVICE_BOOST 0x00001000u

/* ------------------------------------------------------------ VMM, register services */
u32 vmm_get_cur_vm_handle(void);            /* 0001h */
#pragma aux vmm_get_cur_vm_handle = 0xCD 0x20 0x01 0x00 0x01 0x00 value [ebx] modify exact [ebx];
u32 vmm_get_sys_vm_handle(void);            /* 0003h */
#pragma aux vmm_get_sys_vm_handle = 0xCD 0x20 0x03 0x00 0x01 0x00 value [ebx] modify exact [ebx];
u32 vmm_get_vmm_version(void);              /* 0000h: AH major, AL minor */
#pragma aux vmm_get_vmm_version = 0xCD 0x20 0x00 0x00 0x01 0x00 value [eax] modify exact [eax ecx];
u32 vmm_get_system_time(void);              /* 003Fh, ms */
#pragma aux vmm_get_system_time = 0xCD 0x20 0x3F 0x00 0x01 0x00 value [eax] modify exact [eax];

/* Set_Global_Time_Out 003Ch: EAX ms, EDX reference, ESI callback -> ESI handle (0: none).
 * Cancel_Time_Out 003Eh: ESI handle. */
u32 vmm_set_global_time_out(u32 ms, u32 ref, void (*cb)(void));
#pragma aux vmm_set_global_time_out = 0xCD 0x20 0x3C 0x00 0x01 0x00 parm [eax] [edx] [esi] value [esi] modify exact [esi];
void vmm_cancel_time_out(u32 handle);
#pragma aux vmm_cancel_time_out = 0xCD 0x20 0x3E 0x00 0x01 0x00 parm [esi] modify exact [esi];

/* Install_IO_Handler 0096h: ESI callback, EDX port; carry: the port has a
 * handler already. Initialisation only. Returns 1 when installed. */
u32 vmm_install_io_handler(u32 port, void (*cb)(void));
#pragma aux vmm_install_io_handler = 0xCD 0x20 0x96 0x00 0x01 0x00 \
    0x0F 0x93 0xC0          /* setnc al */ \
    0x0F 0xB6 0xC0          /* movzx eax, al */ \
    parm [edx] [esi] value [eax] modify exact [eax];

/* Remove_IO_Handler 0116h (Windows 95): EDX port; carry: the port has none. */
u32 vmm_remove_io_handler(u32 port);
#pragma aux vmm_remove_io_handler = 0xCD 0x20 0x16 0x01 0x01 0x00 \
    0x0F 0x93 0xC0 0x0F 0xB6 0xC0 \
    parm [edx] value [eax] modify exact [eax];

/* Get_DDB 0146h: EAX device ID (0: by name), EDI the 8-character name,
 * padded with blanks -> ECX the first DDB of that name, 0 when none. */
void *vmm_get_ddb(u32 id, const char *name);
#pragma aux vmm_get_ddb = 0xCD 0x20 0x46 0x01 0x01 0x00 parm [eax] [edi] value [ecx] modify exact [ecx];

/* Get_Profile_Decimal_Int 00ABh / Get_Profile_Hex_Int 00AFh: EAX default,
 * ESI section (0: [386Enh]), EDI key -> EAX. Initialisation only. */
u32 vmm_get_profile_decimal_int(u32 def, const char *section, const char *key);
#pragma aux vmm_get_profile_decimal_int = 0xCD 0x20 0xAB 0x00 0x01 0x00 parm [eax] [esi] [edi] value [eax] modify exact [eax];
u32 vmm_get_profile_hex_int(u32 def, const char *section, const char *key);
#pragma aux vmm_get_profile_hex_int = 0xCD 0x20 0xAF 0x00 0x01 0x00 parm [eax] [esi] [edi] value [eax] modify exact [eax];

/* Call_Priority_VM_Event 0014h: EAX boost, EBX VM, ECX flags, EDX
 * reference, ESI callback, EDI time-out -> ESI handle, 0 when the
 * callback already ran. Cancel_Priority_VM_Event 0015h: ESI handle. */
/* Adjust_Exec_Priority 001Eh: EAX boost (signed), EBX VM */
void vmm_adjust_exec_priority(s32 boost, u32 vm);
#pragma aux vmm_adjust_exec_priority = 0xCD 0x20 0x1E 0x00 0x01 0x00 parm [eax] [ebx] modify exact [];
/* Hook_V86_Fault 007Fh: EAX fault number, ESI handler -> ESI the previous handler (0: none), carry: not
 * installed (returned as FFFFFFFFh). The handler: EBX VM, EBP client registers, interrupts disabled; a
 * near return when it handled the fault, a jump to the previous handler with every register as it came
 * otherwise. */
u32 vmm_hook_v86_fault(u32 fault, void (*handler)(void));
#pragma aux vmm_hook_v86_fault = 0xCD 0x20 0x7F 0x00 0x01 0x00 0x73 0x03 0x83 0xCE 0xFF \
    parm [eax] [esi] value [esi] modify exact [esi];
/* Hook_PM_Fault 0080h: as Hook_V86_Fault, for faults of protected-mode programs in a VM. */
u32 vmm_hook_pm_fault(u32 fault, void (*handler)(void));
#pragma aux vmm_hook_pm_fault = 0xCD 0x20 0x80 0x00 0x01 0x00 0x73 0x03 0x83 0xCE 0xFF \
    parm [eax] [esi] value [esi] modify exact [esi];
/* _SelectorMapFlat 006Eh (vmm.c), C convention: the base address of a selector of that VM, -1 when there is none. */
u32 __cdecl vmm_selector_map_flat(u32 vm, u32 selector, u32 flags);
u32 vmm_call_priority_vm_event(u32 boost, u32 vm, u32 flags, u32 ref, void (*cb)(void), u32 timeout);
#pragma aux vmm_call_priority_vm_event = 0xCD 0x20 0x14 0x00 0x01 0x00 \
    parm [eax] [ebx] [ecx] [edx] [esi] [edi] value [esi] modify exact [esi];
void vmm_cancel_priority_vm_event(u32 handle);
#pragma aux vmm_cancel_priority_vm_event = 0xCD 0x20 0x15 0x00 0x01 0x00 parm [esi] modify exact [esi];

/* Simulate_Int 0046h: EAX interrupt number, in the current VM (its V86 or
 * protected-mode handler, whichever mode it runs in). */
void vmm_simulate_int(u32 n);

/* vmm.c: Call_When_VM_Returns (000Dh: EAX time-out in ms, EDX reference,
 * ESI callback), then Simulate_Int(vec). Call_When_VM_Returns hooks the VM
 * where it is now, so it comes first and the callback runs when the
 * handler's IRET returns there. A negative time-out also calls it once
 * after -timeout ms. Callback: EBX VM, EDX reference, EBP client registers,
 * carry set on the time-out. EBX/EBP set from the arguments. */
void __cdecl vmm_simulate_hw_int(u32 vec, u32 vm, u32 crs, void (*cb)(void), s32 timeout);
#pragma aux vmm_simulate_int = 0xCD 0x20 0x46 0x00 0x01 0x00 parm [eax] modify exact [];

/* Hook_Device_Service 0090h: EAX device ID << 16 | service, ESI hook procedure; carry: not hooked.
 * The procedure is entered as the service is. Windows 95 and later want eight bytes before its
 * entry: a short jump over them (EB 06) and a jump through a variable (FF 25, its address), into
 * which VMM itself writes the handler that was there before. Returns 1 when hooked. */
u32 vmm_hook_device_service(u32 service, u32 hook);
#pragma aux vmm_hook_device_service = 0xCD 0x20 0x90 0x00 0x01 0x00 \
    0x0F 0x93 0xC0 0x0F 0xB6 0xC0 \
    parm [eax] [esi] value [eax] modify exact [eax esi];

/* ------------------------------------------------------------ VMM, C-convention services (vmm.c) */
#define PR_SHARED          0x80060000u
#define PR_FIXED           0x00000008u
#define PD_FIXEDZERO       0x00000003u
#define PC_FIXED           0x00000008u
#define PC_WRITEABLE       0x00020000u
#define PC_USER            0x00040000u
u32 __cdecl vmm_page_reserve(u32 page, u32 npages, u32 flags);                      /* 011Dh: address or -1 */
u32 __cdecl vmm_page_commit(u32 page, u32 npages, u32 hpd, u32 pagerdata, u32 flags); /* 011Eh: nonzero ok */
u32 __cdecl vmm_lin_page_lock(u32 page, u32 npages, u32 flags);                     /* 0063h: nonzero ok */
u32 __cdecl vmm_lin_page_unlock(u32 page, u32 npages, u32 flags);                   /* 0064h */

/* The registry, C convention (vmm.c), ERROR_SUCCESS (0) or an error code:
 * _RegOpenKey 0148h (an existing key), _RegCloseKey 0149h, _RegQueryValueEx
 * 0151h (Win32's arguments). During initialisation only HKEY_LOCAL_MACHINE
 * and HKEY_DYN_DATA are there (Win95 DDK). */
#define HKEY_LOCAL_MACHINE 0x80000002u
u32 __cdecl vmm_reg_open_key(u32 hkey, const char *sub, u32 *out);
u32 __cdecl vmm_reg_close_key(u32 hkey);
u32 __cdecl vmm_reg_query_value_ex(u32 hkey, const char *name, u32 *reserved, u32 *type, void *data, u32 *cb);

/* ------------------------------------------------------------ VPICD (device 0003h) */
#pragma pack(push, 1)
struct vpicd_irq_descriptor {
    u16 irq_number;
    u16 options;
    u32 hw_int_proc;
    u32 virt_int_proc;
    u32 eoi_proc;
    u32 mask_change_proc;
    u32 iret_proc;
    u32 iret_time_out;
    u32 hw_int_ref;
};
#pragma pack(pop)
#define VPICD_OPT_CAN_SHARE     0x0002u
u32 vpicd_virtualize_irq(struct vpicd_irq_descriptor *vid);     /* 0001h; 0 on failure */
#pragma aux vpicd_virtualize_irq = 0xCD 0x20 0x01 0x00 0x03 0x00 \
    0x73 0x02               /* jnc +2 */ \
    0x33 0xC0               /* xor eax, eax */ \
    parm [edi] value [eax] modify exact [eax ecx edx];
void vpicd_set_int_request(u32 irq_handle, u32 vm);             /* 0002h */
#pragma aux vpicd_set_int_request = 0xCD 0x20 0x02 0x00 0x03 0x00 parm [eax] [ebx] modify exact [];
void vpicd_clear_int_request(u32 irq_handle, u32 vm);           /* 0003h */
#pragma aux vpicd_clear_int_request = 0xCD 0x20 0x03 0x00 0x03 0x00 parm [eax] [ebx] modify exact [];
u32 vpicd_get_complete_status(u32 irq_handle, u32 vm);          /* 0005h -> ECX */
#pragma aux vpicd_get_complete_status = 0xCD 0x20 0x05 0x00 0x03 0x00 parm [eax] [ebx] value [ecx] modify exact [ecx];
u32 vpicd_get_irq_complete_status(u32 irq, u32 vm);              /* 000Bh -> ECX, for any IRQ (number) */
#pragma aux vpicd_get_irq_complete_status = 0xCD 0x20 0x0B 0x00 0x03 0x00 parm [eax] [ebx] value [ecx] modify exact [ecx];
#define VPICD_STAT_IN_SERVICE   0x02u   /* in service in the VM's virtual PIC */
#define VPICD_STAT_VIRT_MASK    0x10u   /* masked in the VM's virtual PIC */
u32 vpicd_convert_irq_to_int(u32 irq, u32 vm);                  /* 000Dh; 0 on failure */
#pragma aux vpicd_convert_irq_to_int = 0xCD 0x20 0x0D 0x00 0x03 0x00 \
    0x73 0x02 0x33 0xC0 \
    parm [eax] [ebx] value [eax] modify exact [eax];

/* ------------------------------------------------------------ VDMAD (device 0004h) */
#define DMA_MASKED         0x01u            /* in the mode byte of the virtual state */
#define DMA_REQUESTED      0x02u
#define DMA_MODE_AUTOINIT  0x10u            /* 8237 mode register bits */
#define DMA_MODE_DIR_MASK  0x0Cu
#define DMA_MODE_READ      0x08u            /* memory -> device (playback) */
/* Virtualize_Channel 0001h: EAX channel, ESI callback (EAX handle, EBX VM)
 * -> EAX handle; carry: already owned. */
u32 vdmad_virtualize_channel(u32 chan, void (*cb)(void));       /* 0 on failure */
#pragma aux vdmad_virtualize_channel = 0xCD 0x20 0x01 0x00 0x04 0x00 \
    0x73 0x02 0x33 0xC0 \
    parm [eax] [esi] value [eax] modify exact [eax edx];
/* Get_Virt_State 0004h: EAX handle, EBX VM -> ESI high linear address,
 * ECX count in bytes, DL mode | DMA_MASKED | DMA_REQUESTED, DH extended mode. */
struct vdma_state { u32 addr, count, mode; };
void vdmad_get_virt_state(u32 handle, u32 vm, struct vdma_state *st);
#pragma aux vdmad_get_virt_state = 0xCD 0x20 0x04 0x00 0x04 0x00 \
    0x89 0x37               /* mov [edi], esi */ \
    0x89 0x4F 0x04          /* mov [edi+4], ecx */ \
    0x89 0x57 0x08          /* mov [edi+8], edx */ \
    parm [eax] [ebx] [edi] modify exact [esi ecx edx];
/* Set_Virt_State 0005h: the same registers in. */
void vdmad_set_virt_state(u32 handle, u32 vm, u32 addr, u32 count, u32 mode);
#pragma aux vdmad_set_virt_state = 0xCD 0x20 0x05 0x00 0x04 0x00 \
    parm [eax] [ebx] [esi] [ecx] [edx] modify exact [];

/* Disable_Translation 0013h / Enable_Translation 0014h: EAX handle, EBX VM;
 * carry: failed. Without translation the virtual state's address is the
 * address the VM programmed, not a linear address. */
void vdmad_disable_translation(u32 handle, u32 vm);
#pragma aux vdmad_disable_translation = 0xCD 0x20 0x13 0x00 0x04 0x00 parm [eax] [ebx] modify exact [];
void vdmad_enable_translation(u32 handle, u32 vm);
#pragma aux vdmad_enable_translation = 0xCD 0x20 0x14 0x00 0x04 0x00 parm [eax] [ebx] modify exact [];

/* ------------------------------------------------------------ VTD (device 0005h) */
/* Get_Real_Time 0007h: EDX:EAX in 1/1193182 s since Windows started. */
u64 vtd_get_real_time(void);
#pragma aux vtd_get_real_time = 0xCD 0x20 0x07 0x00 0x05 0x00 value [edx eax] modify exact [edx eax];
/* Begin/End_Min_Int_Period 0003h/0004h: EAX period in ms; carry: refused. */
u32 vtd_begin_min_int_period(u32 ms);       /* 1 when granted */
#pragma aux vtd_begin_min_int_period = 0xCD 0x20 0x03 0x00 0x05 0x00 \
    0x0F 0x93 0xC0 0x0F 0xB6 0xC0 \
    parm [eax] value [eax] modify exact [eax];
void vtd_end_min_int_period(u32 ms);
#pragma aux vtd_end_min_int_period = 0xCD 0x20 0x04 0x00 0x05 0x00 parm [eax] modify exact [eax];

/* ------------------------------------------------------------ CPU */
u32 cpu_save_flags_cli(void);
#pragma aux cpu_save_flags_cli = "pushfd" "cli" "pop eax" value [eax] modify exact [eax];
void cpu_restore_flags(u32 f);
#pragma aux cpu_restore_flags = "push eax" "popfd" parm [eax] modify exact [];
u8 io_in8(u32 port);
#pragma aux io_in8 = "in al, dx" parm [edx] value [al] modify exact [al];
void io_out8(u32 port, u8 v);
#pragma aux io_out8 = "out dx, al" parm [edx] [al] modify exact [];

#endif
