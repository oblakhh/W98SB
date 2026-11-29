/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * irqhog.c - IRQHOG.VXD, a test double for "the SB's IRQ belongs to another
 * driver" (on a PCI machine the SB IRQs are often a network card's or
 * a sound card's).
 * Virtualises SYSTEM.INI [IRQHOG] Irq= (default 5) through VPICD before
 * W98SB.VXD initialises, with VPICD_OPT_CAN_SHARE when Share=1 (default 0),
 * and never requests a virtual interrupt. Says what it got on the debug
 * console (port E9h).
 */
#include "vmm.h"

static void control(void);
static void hw(void);

struct vxd_ddb IRQHOG_DDB = {
    0, DDB_SDK_VERSION_95, UNDEFINED_DEVICE_ID, 0, 1, 0,
    { 'I', 'R', 'Q', 'H', 'O', 'G', ' ', ' ' },
    UNDEFINED_INIT_ORDER - 0x1000u,
    (u32)control, 0, 0, 0, 0, 0, 0, 0, 0,
    DDB_SIG_PREV, sizeof(struct vxd_ddb), { DDB_SIG_RSV1, DDB_SIG_RSV2, DDB_SIG_RSV3 }
};

static struct vpicd_irq_descriptor vid;

static void say(const char *s) { while (*s) io_out8(0xE9, (u8)*s++); }

u32 __cdecl irqhog_init(void)
{
    u32 irq = vmm_get_profile_decimal_int(5, "IRQHOG", "Irq");
    u32 share = vmm_get_profile_decimal_int(0, "IRQHOG", "Share");
    char n[3];
    vid.irq_number = (u16)irq;
    vid.options = (u16)(share ? VPICD_OPT_CAN_SHARE : 0);
    vid.hw_int_proc = (u32)hw;
    vid.iret_time_out = 500;
    n[0] = (char)('0' + irq / 10); n[1] = (char)('0' + irq % 10); n[2] = 0;
    say("IRQHOG: IRQ "); say(n); say(share ? " (can share): " : " (exclusive): ");
    say(vpicd_virtualize_irq(&vid) ? "virtualised\r\n" : "REFUSED\r\n");
    return 0;
}

__declspec(naked) static void control(void)
{
    _asm {
        cmp     eax, 1          ; Device_Init
        jne     done
        pushad
        call    irqhog_init
        popad
    done:
        clc
        ret
    }
}

__declspec(naked) static void hw(void)
{
    _asm {
        stc
        ret
    }
}
