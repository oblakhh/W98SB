/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * adpcm_enc.h - an ADPCM encoder for tests that knows no decoding rule: it
 * finds each byte by trying all 256 values through the decoder interface
 * (win98/core/adpcm.h) and keeping the one whose samples come nearest. So it
 * fits whichever decoder the build links. The host tests and SBTEST's block
 * generator (tools/dos/sbtest/adpcmgen.c) use it.
 */
#ifndef ADPCM_ENC_H
#define ADPCM_ENC_H

#include "adpcm.h"

/* the samples a byte of the kind holds */
static u32 adpcm_enc_spb(u8 kind) { return kind == ADPCM_4 ? 2u : kind == ADPCM_26 ? 3u : 4u; }

/* The samples pcm[0 ..] into nbytes bytes of codes, going on from the
 * decoder state st, which moves along. model, where given, gets what the
 * decoder makes of the bytes. Returns the samples taken. */
static u32 adpcm_enc_bytes(struct adpcm *st, u8 kind, const u8 *pcm, u32 nbytes, u8 *out, u8 *model)
{
    u32 spb = adpcm_enc_spb(kind), i, k, v;
    for (i = 0; i < nbytes; i++) {
        u32 best = 0, best_err = 0xFFFFFFFFu;
        u8 o[ADPCM_MAX_OUT];
        for (v = 0; v < 256; v++) {
            struct adpcm t = *st;       /* a copy is a decoder of its own (adpcm.h) */
            u32 err = 0, got = adpcm_decode(&t, kind, (u8)v, o);
            for (k = 0; k < got && k < spb; k++) {
                int d = (int)o[k] - (int)pcm[i * spb + k];
                err += (u32)(d * d);
            }
            if (got != spb) err = 0xFFFFFFFEu;
            if (err < best_err) { best_err = err; best = v; }
        }
        out[i] = (u8)best;
        adpcm_decode(st, kind, (u8)best, o);
        if (model) for (k = 0; k < spb; k++) model[i * spb + k] = o[k];
    }
    return nbytes * spb;
}

/* A block with a reference byte: pcm[0] is the reference, then nbytes - 1
 * bytes of codes. Returns the samples taken: 1 + (nbytes - 1) * the kind's. */
static u32 adpcm_enc_ref(struct adpcm *st, u8 kind, const u8 *pcm, u32 nbytes, u8 *out, u8 *model)
{
    if (!nbytes) return 0;
    out[0] = pcm[0];
    if (model) model[0] = pcm[0];
    adpcm_reference(st, pcm[0]);
    return 1 + adpcm_enc_bytes(st, kind, pcm + 1, nbytes - 1, out + 1, model ? model + 1 : 0);
}

#endif
