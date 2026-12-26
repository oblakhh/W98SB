/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * vmm.c - C-convention VMM services as naked __cdecl functions: only the
 * dynalink in its jump form (service | 0x8000), so the service sees the
 * caller's stack as a __cdecl call left it and returns to the caller.
 */
#include "vmm.h"

#define VMM_JMP(svc) _asm { int 20h } _asm { dw 0x8000 + svc } _asm { dw 0x0001 }

__declspec(naked) u32 __cdecl vmm_page_reserve(u32 page, u32 npages, u32 flags)
{
    (void)page; (void)npages; (void)flags;
    VMM_JMP(0x011D)
}

__declspec(naked) u32 __cdecl vmm_page_commit(u32 page, u32 npages, u32 hpd, u32 pagerdata, u32 flags)
{
    (void)page; (void)npages; (void)hpd; (void)pagerdata; (void)flags;
    VMM_JMP(0x011E)
}

__declspec(naked) u32 __cdecl vmm_lin_page_lock(u32 page, u32 npages, u32 flags)
{
    (void)page; (void)npages; (void)flags;
    VMM_JMP(0x0063)
}

__declspec(naked) u32 __cdecl vmm_lin_page_unlock(u32 page, u32 npages, u32 flags)
{
    (void)page; (void)npages; (void)flags;
    VMM_JMP(0x0064)
}

__declspec(naked) u32 __cdecl vmm_reg_open_key(u32 hkey, const char *sub, u32 *out)
{
    (void)hkey; (void)sub; (void)out;
    VMM_JMP(0x0148)
}

__declspec(naked) u32 __cdecl vmm_reg_close_key(u32 hkey)
{
    (void)hkey;
    VMM_JMP(0x0149)
}

__declspec(naked) u32 __cdecl vmm_reg_query_value_ex(u32 hkey, const char *name, u32 *reserved, u32 *type,
                                                     void *data, u32 *cb)
{
    (void)hkey; (void)name; (void)reserved; (void)type; (void)data; (void)cb;
    VMM_JMP(0x0151)
}

__declspec(naked) u32 __cdecl vmm_selector_map_flat(u32 vm, u32 selector, u32 flags)
{
    (void)vm; (void)selector; (void)flags;
    VMM_JMP(0x006E)
}

#define VMM_CALL(svc) _asm { int 20h } _asm { dw svc } _asm { dw 0x0001 }

/* A hardware interrupt simulated the way VPICD does it, without waiting in
 * ring 0: Call_When_VM_Returns (000Dh: EAX time-out, EDX reference, ESI
 * callback) first, because it hooks the VM where it is now ("call when the VM
 * returns to where it is now", Win95 DDK), then Simulate_Int (0046h). The
 * callback runs when the handler's IRET returns there. EBX VM, EBP client
 * registers from the arguments. */
__declspec(naked) void __cdecl vmm_simulate_hw_int(u32 vec, u32 vm, u32 crs, void (*cb)(void), s32 timeout)
{
    (void)vec; (void)vm; (void)crs; (void)cb; (void)timeout;
    _asm { push ebp } _asm { push ebx } _asm { push esi } _asm { push edx }
    _asm { mov ebx, [esp + 24] } _asm { mov ebp, [esp + 28] } _asm { mov esi, [esp + 32] } _asm { mov eax, [esp + 36] }
    _asm { xor edx, edx }
    VMM_CALL(0x000D)                    /* Call_When_VM_Returns */
    _asm { mov ebx, [esp + 24] } _asm { mov ebp, [esp + 28] } _asm { mov eax, [esp + 20] }
    VMM_CALL(0x0046)                    /* Simulate_Int: EAX vector */
    _asm { pop edx } _asm { pop esi } _asm { pop ebx } _asm { pop ebp } _asm { ret }
}
