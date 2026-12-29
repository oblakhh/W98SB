/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * adpcm_sox.c - W98SB's ADPCM decoder interface (win98/core/adpcm.h) on
 * SoX's Creative ADPCM codec (adpcms.c beside this file).
 *
 * Written for W98SB on 2026-12-28. Copyright (c) 2026 W98SB contributors.
 * The order in which adpcm_decode takes the codes out of a byte, and the
 * start of the codec from the reference byte, follow the ADPCM part of
 * read_samples() in src/voc.c of SoX 14.4.2, a file of libSoX that carries
 * this notice:
 *
 *   libSoX Sound Blaster VOC handler sources.
 *   Copyright 1991 Lance Norskog And Sundry Contributors
 *
 *   This source code is freely redistributable and may be used for
 *   any purpose.  This copyright notice must be maintained.
 *   Lance Norskog And Sundry Contributors are not responsible for
 *   the consequences of using this software.
 *
 * This file includes adpcms.c and is one work with it:
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or (at
 * your option) any later version.
 *
 * This library is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Lesser
 * General Public License for more details.
 *
 * The license's text is the file LICENSE beside this file.
 */
#include "../adpcm.h"
#include "adpcms.c"

/* what lies in struct adpcm's bytes */
struct sox_state {
    adpcm_t codec;      /* SoX's codec: 16-bit signed samples, the 8-bit sample in the high byte */
    int kind;           /* the ADPCM_* kind the codec is set up for, 0: none yet */
    int first;          /* the sample the codec starts from when it is set up */
};

/* the state fits: a negative array size where it does not */
typedef char adpcm_sox_state_fits[sizeof(struct sox_state) <= sizeof(struct adpcm) ? 1 : -1];

static int to16(u8 sample) { return ((int)sample - 128) * 256; }
static u8 to8(int s) { return (u8)(((s + 0x8000) >> 8) & 0xFF); }

void adpcm_reset(struct adpcm *a)
{
    adpcm_reference(a, 0x80);
}

void adpcm_reference(struct adpcm *a, u8 sample)
{
    struct sox_state *st = (struct sox_state *)a;
    st->kind = 0;
    st->first = to16(sample);
}

u32 adpcm_decode(struct adpcm *a, u8 kind, u8 codes, u8 *out)
{
    struct sox_state *st = (struct sox_state *)a;
    int u = codes;
    if (kind < ADPCM_4 || kind > ADPCM_2) return 0;
    if (st->kind != kind) {
        /* after a reference byte, or another kind without one: SoX's codec
         * starts anew, from the reference or from its last sample */
        lsx_adpcm_init(&st->codec, kind - ADPCM_4, st->kind ? st->codec.last_output : st->first);
        st->kind = kind;
    }
    switch (kind) {
    case ADPCM_4:
        out[0] = to8(lsx_adpcm_decode(u >> 4, &st->codec));
        out[1] = to8(lsx_adpcm_decode(u     , &st->codec));
        return 2;
    case ADPCM_26:
        out[0] = to8(lsx_adpcm_decode(u >> 5, &st->codec));
        out[1] = to8(lsx_adpcm_decode(u >> 2, &st->codec));
        out[2] = to8(lsx_adpcm_decode(u << 1, &st->codec));
        return 3;
    default:
        out[0] = to8(lsx_adpcm_decode(u >> 6, &st->codec));
        out[1] = to8(lsx_adpcm_decode(u >> 4, &st->codec));
        out[2] = to8(lsx_adpcm_decode(u >> 2, &st->codec));
        out[3] = to8(lsx_adpcm_decode(u     , &st->codec));
        return 4;
    }
}
