/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * adpcm_silent.c - the smallest implementation of adpcm.h: every code is
 * the middle (80h), so an ADPCM block plays as silence of the right length.
 */
#include "adpcm.h"

void adpcm_reset(struct adpcm *a) { a->opaque.words[0] = 0; }

void adpcm_reference(struct adpcm *a, u8 sample) { (void)sample; adpcm_reset(a); }

u32 adpcm_decode(struct adpcm *a, u8 kind, u8 codes, u8 *out)
{
    u32 i, n = kind == ADPCM_4 ? 2 : kind == ADPCM_26 ? 3 : kind == ADPCM_2 ? 4 : 0;
    (void)a; (void)codes;
    for (i = 0; i < n; i++) out[i] = 0x80;
    return n;
}
