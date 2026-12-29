/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* libSoX ADPCM codecs: IMA, OKI, CL.   (c) 2007-8 robs@users.sourceforge.net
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
 * You should have received a copy of the GNU Lesser General Public License
 * along with this library; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

/*
 * W98SB: this file is changed. It is a reduced copy of src/adpcms.c of SoX
 * 14.4.2 (https://sourceforge.net/projects/sox/, tag sox-14.4.2), changed
 * for W98SB on 2026-12-28 so that it compiles alone, without libSoX and
 * without a C library. Every change is marked with "W98SB:". The changes
 * are listed in README.md beside this file.
 */

#include "adpcms.h"
/* W98SB: the line #include "sox_i.h" before this one removed */

/* W98SB: the tables of the IMA and OKI codecs (ima_steps, oki_steps,
 * step_changes) removed */

/* Creative Labs ~8 bit precision; 4, 3, & 2 bit codes: */
static int const cl4_steps[4] = {0x100, 0x200, 0x400, 0x800};
static int const cl4_changes[8] = {-1, 0, 0, 0, 0, 1, 1, 1};

static int const cl3_steps[5] = {0x100, 0x200, 0x400, 0x800, 0xA00};
static int const cl3_changes[4] = {-1, 0, 0, 1};

static int const cl2_steps[6] = {0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000};
static int const cl2_changes[2] = {-1, 1};

static adpcm_setup_t const setup_table[] = {
  /* W98SB: the rows of the IMA and OKI codecs removed, so the types are
   * 0 (4 bit), 1 (3 bit) and 2 (2 bit) here, where SoX has 2, 3 and 4 */
  { 3, 8, 0, cl4_steps, cl4_changes , ~255},
  { 4, 4, 0, cl3_steps, cl3_changes , ~255},
  { 5, 2, 0, cl2_steps, cl2_changes , ~255},
};

void lsx_adpcm_init(adpcm_t * p, int type, int first_sample)
{
  p->setup = setup_table[type];
  p->last_output = first_sample;
  p->step_index = 0;
  p->errors = 0;
}

#define min_sample -0x8000
#define max_sample 0x7fff

int lsx_adpcm_decode(int code, adpcm_t * p)
{
  int s = ((code & (p->setup.sign - 1)) << 1) | 1;
  s = ((p->setup.steps[p->step_index] * s) >> (p->setup.shift + 1)) & p->setup.mask;
  if (code & p->setup.sign)
    s = -s;
  s += p->last_output;
  if (s < min_sample || s > max_sample) {
    int grace = (p->setup.steps[p->step_index] >> (p->setup.shift + 1)) & p->setup.mask;
    if (s < min_sample - grace || s > max_sample + grace) {
      /* W98SB: the call of lsx_debug_most removed */
      p->errors++;
    }
    s = s < min_sample? min_sample : max_sample;
  }
  p->step_index += p->setup.changes[code & (p->setup.sign - 1)];
  /* W98SB: range_limit(p->step_index, 0, p->setup.max_step_index) written out */
  if (p->step_index < 0)
    p->step_index = 0;
  if (p->step_index > p->setup.max_step_index)
    p->step_index = p->setup.max_step_index;
  return p->last_output = s;
}

/* W98SB: lsx_adpcm_encode and the format methods (lsx_adpcm_reset to
 * lsx_adpcm_stopwrite) removed */
