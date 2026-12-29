/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * adpcm.h - the decoder of Creative's 8-bit ADPCM as the DSP core uses it
 * (docs/design.md section 17, "ADPCM playback"). This header says what a
 * decoder does and nothing about how. Exactly one implementation is
 * linked, the one the Makefile's ADPCM variable names (docs/build.md "The
 * ADPCM decoder"). The core, the host tests and SBTEST's block generator
 * know this header alone.
 *
 * Portable C for Open Watcom (the VxD: ring 0, no C run-time, no floating
 * point, no memory allocation) and GCC (the host).
 */
#ifndef ADPCM_H
#define ADPCM_H

#include "w98sb.h"

/* The three kinds, and the samples one DMA byte holds in each. */
#define ADPCM_4     1       /* 4 bits a sample: 2 samples a byte */
#define ADPCM_26    2       /* 2.6 bits a sample: 3 samples a byte */
#define ADPCM_2     3       /* 2 bits a sample: 4 samples a byte */
#define ADPCM_MAX_OUT 4     /* the most samples adpcm_decode writes */

/* A decoder's state. What is inside is the implementation's affair: it
 * lays its own structure over these bytes and checks at compile time that
 * it fits. The state is plain data without pointers into itself, so a copy
 * made by assignment is a second decoder that goes its own way from there. */
#define ADPCM_STATE_WORDS 24
struct adpcm {
    union { void *align; u32 words[ADPCM_STATE_WORDS]; } opaque;
};

/* The decoder as after a reset of the DSP: the last sample is the middle
 * (80h), the adaptation is at its start. */
void adpcm_reset(struct adpcm *a);

/* A reference byte came: the last sample is this one and the adaptation is
 * at its start. The caller plays the reference byte itself as one sample. */
void adpcm_reference(struct adpcm *a, u8 sample);

/* One DMA byte of codes of the given kind (ADPCM_*). Writes the 8-bit
 * unsigned samples it holds to out, oldest first, and returns their number:
 * 2, 3 or 4 by the kind, 0 for a kind that is none of the three. The state
 * goes on from call to call, also from one block to the next when that
 * block brings no reference byte. What the adaptation does when the kind
 * changes without a reference byte is the implementation's choice. */
u32 adpcm_decode(struct adpcm *a, u8 kind, u8 codes, u8 *out);

#endif
