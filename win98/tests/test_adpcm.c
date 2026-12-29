/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_adpcm.c - the ADPCM decoder the build links, tested through its
 * interface alone (win98/core/adpcm.h), with no knowledge of its rule: what
 * every decoder of the format does. `make test`.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "adpcm_enc.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* a tone of amp around 128, per samples a period (integer arithmetic: a parabola for each half) */
static u8 tone(u32 i, u32 per, int amp)
{
    int x = (int)(i % per), h = (int)per / 2, y;
    if (x < h) y = 4 * x * (h - x);
    else { x -= h; y = -4 * x * (h - x); }
    return (u8)(128 + y * amp / (h * h));
}

int main(void)
{
    /* A tone in each kind, encoded by trying (adpcm_enc.h) and decoded again. The tolerance: the
       decoded tone stays within max_err steps of the 256 at every sample and within mean_err_x16
       sixteenths of a step (2 steps) on average. The fewer bits a sample has, the slower and quieter the
       tone a decoder can follow, so each kind has its own tone. */
    static const struct { u8 kind; const char *name; u32 spb, per; int amp; u32 max_err, mean_err_x16; } t[] = {
        { ADPCM_4, "4 bit", 2, 40, 100, 24, 32 },           /* 275 Hz at 11 kHz */
        { ADPCM_26, "2.6 bit", 3, 60, 80, 24, 32 },
        { ADPCM_2, "2 bit", 4, 100, 60, 24, 32 },
    };
    static u8 pcm[4096], enc[4096], model[4096], dec[4096];
    struct adpcm a, b;
    u8 o[ADPCM_MAX_OUT + 4];
    u32 k, i, n, bytes, sum, worst, e, v, m;

    for (k = 0; k < 3; k++) {
        bytes = 1 + 3000 / t[k].spb;
        n = 1 + (bytes - 1) * t[k].spb;
        for (i = 0; i < n; i++) pcm[i] = tone(i, t[k].per, t[k].amp);
        adpcm_reset(&a);
        CHECK(adpcm_enc_ref(&a, t[k].kind, pcm, bytes, enc, model) == n);

        /* decoding: the reference byte is the first sample, every byte gives the kind's samples */
        adpcm_reset(&a);
        adpcm_reference(&a, enc[0]);
        dec[0] = enc[0];
        m = 1;
        for (i = 1; i < bytes; i++) {
            memset(o, 0xEE, sizeof o);
            e = adpcm_decode(&a, t[k].kind, enc[i], o);
            CHECK(e == t[k].spb);
            CHECK(o[ADPCM_MAX_OUT] == 0xEE && (e == ADPCM_MAX_OUT || o[e] == 0xEE));    /* nothing written beyond */
            memcpy(dec + m, o, e);
            m += e;
        }
        CHECK(m == n && !memcmp(dec, model, n));            /* the same bytes give the same samples */
        sum = worst = 0;
        for (i = 0; i < n; i++) {
            e = (u32)abs((int)dec[i] - (int)pcm[i]);
            sum += e;
            if (e > worst) worst = e;
        }
        printf("  ADPCM %s: %u samples from %u bytes, error mean %u/16, worst %u\n",
               t[k].name, n, bytes, sum * 16 / n, worst);
        CHECK(worst <= t[k].max_err && sum * 16 / n <= t[k].mean_err_x16);

        /* a copy of the state is a decoder of its own: both give the same from here on */
        b = a;
        for (i = 1; i < 200; i++) {
            u8 o2[ADPCM_MAX_OUT];
            adpcm_decode(&a, t[k].kind, enc[i], o);
            adpcm_decode(&b, t[k].kind, enc[i], o2);
            CHECK(!memcmp(o, o2, t[k].spb));
        }

        /* a block without reference byte goes on from the state: decoding in two parts, the second
           without a new reference, gives what decoding in one part gives */
        adpcm_reset(&a);
        adpcm_reference(&a, enc[0]);
        for (i = 1, m = 1; i < bytes; i++) m += adpcm_decode(&a, t[k].kind, enc[i], dec + m);
        CHECK(!memcmp(dec, model, n));

        /* the reference byte is where decoding starts: after another reference the same bytes give
           other samples, near the new reference at first */
        adpcm_reference(&a, 0x20);
        adpcm_decode(&a, t[k].kind, enc[1], o);
        CHECK(abs((int)o[0] - 0x20) <= 16);
        adpcm_reference(&a, 0xE0);
        adpcm_decode(&a, t[k].kind, enc[1], o);
        CHECK(abs((int)o[0] - 0xE0) <= 16);

        /* after a reset the decoder starts from the middle */
        adpcm_reset(&a);
        adpcm_decode(&a, t[k].kind, enc[1], o);
        CHECK(abs((int)o[0] - 0x80) <= 16);

        /* every byte value from both ends of the range: the samples stay 8-bit values the decoder
           reaches without a wrap from one end to the other */
        for (v = 0; v < 256; v++) {
            adpcm_reference(&a, 0xFF);
            CHECK(adpcm_decode(&a, t[k].kind, (u8)v, o) == t[k].spb && o[0] >= 0x80);
            adpcm_reference(&a, 0x00);
            CHECK(adpcm_decode(&a, t[k].kind, (u8)v, o) == t[k].spb && o[0] < 0x80);
        }
    }
    /* a kind the interface does not have gives no samples */
    adpcm_reset(&a);
    CHECK(adpcm_decode(&a, 0, 0x55, o) == 0);

    printf("test_adpcm: %s\n", fails ? "FAILED" : "all checks pass");
    return fails ? 1 : 0;
}
