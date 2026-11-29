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
