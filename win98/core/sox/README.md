SoX 14.4.2, the codec of libSoX for Creative's 8-bit ADPCM, (c) 2007-8
robs@users.sourceforge.net, LGPL 2.1 or later (LICENSE), changed: from
https://sourceforge.net/p/sox/code at the tag `sox-14.4.2` (commit
45b161d73ec087a8e003747b1aed07cd33589bca), fetched 2026-12-28.

The files as fetched (`src/adpcms.c`, `src/adpcms.h`, `LICENSE.LGPL`):

    09a719a9a491bbf3a7443d4013d2ca802c2358db195675949e9ee69ae14734af  adpcms.c
    cf24a8f63370077405d2a4ccafe5d70bf55a8a5fa1a92384126434833310db61  adpcms.h
    5df07007198989c622f5d41de8d703e7bef3d0e79d62e24332ee739a452af62a  LICENSE.LGPL

`LICENSE` is SoX's `LICENSE.LGPL`, unchanged. SoX's `COPYING` says which
license covers what: "the files that make up libsox are licensed under
the less restrictive LGPL". Both files carry the LGPL's notice in their
header, which is kept as it is. `src/adpcms.c` is the same at SoX's
`master` (f3094754a7c2a7e55c35621d20fa9945736e72df).

## The changes

`adpcms.c` and `adpcms.h` are reduced to the Creative codec so that
they compile alone, with Open Watcom for the VxD and with GCC, without
libSoX, a C library, floating point or memory allocation. Changed on
2026-12-28. Each change is marked with `W98SB:` in the file, and each
file says at its top that it is changed.

`adpcms.c`:

- A line with the SPDX identifier is added before the header, and the
  notice of the change after it.
- `#include "sox_i.h"` is removed.
- The tables of the IMA and OKI codecs (`ima_steps`, `oki_steps`,
  `step_changes`) and their two rows of `setup_table` are removed. The
  Creative rows are the table's rows 0, 1 and 2 now, so
  `lsx_adpcm_init` takes the types 0 (4 bit), 1 (3 bit) and 2 (2 bit)
  where SoX has 2, 3 and 4.
- The call of `lsx_debug_most` in `lsx_adpcm_decode` is removed.
- `range_limit(...)`, a macro of SoX's `util.h`, is written out as two
  comparisons.
- `lsx_adpcm_encode` and the format methods (`lsx_adpcm_reset` to
  `lsx_adpcm_stopwrite`) are removed.

The Creative tables, `lsx_adpcm_init` and the arithmetic of
`lsx_adpcm_decode` are SoX's, unchanged.

`adpcms.h`: the SPDX line and the notice of the change are added, and
the declarations of `lsx_adpcm_encode`, `adpcm_io_t` and the format
methods are removed.

## What W98SB adds

`adpcm_sox.c` puts W98SB's decoder interface
([../adpcm.h](../adpcm.h)) on the codec. It includes `adpcms.c`, so the
three files are one translation unit and one work under the LGPL. It
takes the codes out of a byte in the order of the ADPCM part of
`read_samples()` in SoX's `src/voc.c` and starts the codec from the
reference byte as that function does. That file's own notice (Lance
Norskog and sundry contributors) is kept in `adpcm_sox.c`. SoX's codec
works on 16-bit signed samples with the 8-bit sample in the high byte,
and `adpcm_sox.c` converts at both ends.

Compiled into W98SB.VXD (`ADPCM` in the Makefile,
[docs/build.md](../../../docs/build.md) "The ADPCM decoder"), which is
therefore distributed under terms compatible with the LGPL: its source
is this repository. The host tests and the generator of SBTEST's ADPCM
blocks link it too. They are not distributed.
