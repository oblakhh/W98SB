/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * adpcmgen.c - the ADPCM blocks of SBTEST's /P modes, made on the build host:
 * one second of a 441 Hz triangle in each of the three kinds, as C arrays on
 * standard output (adpcmtab.h in the build folder). build.sh compiles this
 * with the host's compiler and the ADPCM decoder the build links
 * (win98/core/adpcm.h, the Makefile's ADPCM), and the encoder finds each byte
 * by trying it through that decoder (win98/tests/adpcm_enc.h). So the DOS
 * program carries the blocks as data and no decoder.
 *
 * For each kind: two blocks of half a second. The first is the reference
 * byte and block - 1 bytes of codes, the second block bytes that go on from
 * the first one's end.
 */
#include <stdio.h>
#include <stdlib.h>
#include "adpcm_enc.h"

/* a triangle of 25 samples a period (441 Hz at 11025 Hz), 96 to 160 */
static u8 triangle(u32 i)
{
    u32 x = i % 25u;
    return (u8)(96 + (x < 13 ? x * 5 : (25 - x) * 5));
}

int main(void)
{
    static const struct { u8 kind; const char *name; } t[3] = {
        { ADPCM_4, "adpcm_p4" }, { ADPCM_26, "adpcm_p26" }, { ADPCM_2, "adpcm_p2" } };
    static u8 pcm[12000], enc[6000], model[12000];    /* 11001 samples at the most */
    u32 k, i;
    puts("/* made by tools/dos/sbtest/adpcmgen.c at build time: do not edit */");
    for (k = 0; k < 3; k++) {
        struct adpcm st;
        u32 spb = adpcm_enc_spb(t[k].kind), block = 5500u / spb, n, sum = 0;
        for (i = 0; i < sizeof pcm; i++) pcm[i] = triangle(i);
        adpcm_reset(&st);
        n = adpcm_enc_ref(&st, t[k].kind, pcm, block, enc, model);
        n += adpcm_enc_bytes(&st, t[k].kind, pcm + n, block, enc + block, model + n);
        for (i = 0; i < n; i++) sum += (u32)abs((int)model[i] - (int)pcm[i]);
        printf("/* %u samples, the decoder's mean error %u/16 of a step */\n", n, sum * 16 / n);
        printf("#define %s_block %uu\n", t[k].name, block);
        printf("static const u8 %s[%u] = {", t[k].name, 2 * block);
        for (i = 0; i < 2 * block; i++) printf("%s0x%02X,", i % 16 ? " " : "\n    ", enc[i]);
        puts("\n};");
    }
    return 0;
}
