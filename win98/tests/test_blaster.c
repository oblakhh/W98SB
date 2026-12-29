/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_blaster.c - host test of the helper's edit of C:\AUTOEXEC.BAT
 * (win98/helper/blaster.h, docs/design.md section 6): W98SB's SET BLASTER
 * lines become one that names the card, other SET BLASTER lines and all
 * the rest stay byte for byte.
 */
#include <stdio.h>
#include <string.h>
#include "blaster.h"

static int fails;
#define L7 "SET BLASTER=A220 I7 D1 H5 P330 T6"

/* the file `in` with W98SB's line L7 (or none when line is 0) is `want` */
static void t(int ln, const char *in, const char *line, const char *want)
{
    char out[512], again[512];
    long n = blaster_edit(in, (long)strlen(in), line, out, sizeof out), m;
    if (n != (long)strlen(want) || memcmp(out, want, (size_t)n)) {
        fails++;
        printf("FAIL line %d: got %ld bytes:\n%.*s\n", ln, n, (int)(n < 0 ? 0 : n), out);
        return;
    }
    m = blaster_edit(out, n, line, again, sizeof again);    /* a second run changes nothing */
    if (m != n || memcmp(out, again, (size_t)n)) { fails++; printf("FAIL line %d: not stable\n", ln); }
}
#define T(in, line, want) t(__LINE__, in, line, want)
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    char out[64];
    /* no file, or an empty one: the line with CR LF */
    T("", L7, L7 "\r\n");
    T("", 0, "");
    /* appended, the rest untouched; a last line without a line end gets one */
    T("@ECHO OFF\r\nPATH C:\\DOS\r\n", L7, "@ECHO OFF\r\nPATH C:\\DOS\r\n" L7 "\r\n");
    T("@ECHO OFF\r\nPATH C:\\DOS", L7, "@ECHO OFF\r\nPATH C:\\DOS\r\n" L7 "\r\n");
    T("@ECHO OFF\nPATH C:\\DOS\n", L7, "@ECHO OFF\nPATH C:\\DOS\n" L7 "\n");       /* the file's own line ends */
    T("@ECHO OFF\r\n\x1a", L7, "@ECHO OFF\r\n" L7 "\r\n\x1a");                      /* before an end-of-file mark */
    /* the right line is there: nothing changes, whatever its case and place */
    T("A\r\n" L7 "\r\nB\r\n", L7, "A\r\n" L7 "\r\nB\r\n");
    /* the lines the installers of 0.5.0 to 0.7.0 piled up, one of them edited by hand: one line, where the last was */
    T("A\r\nSET BLASTER=A220 I5 D1 H5 P330 T6\r\nB\r\nSET BLASTER=A220 I5 D1 H5 P330 T6\r\nset blaster=a240 i10 d3 h7 p300 t6  \r\nC\r\n",
      L7, "A\r\nB\r\n" L7 "\r\nC\r\n");
    T("SET BLASTER=A220 I5 D1 H5 P330 T6", L7, L7);                                 /* no line end, and none added */
    T("A\r\n@SET  BLASTER=A220 I5 D1 H5 P330 T6\r\n", L7, "A\r\n" L7 "\r\n");
    /* somebody else's lines stay: other fields, REM lines, conditions, other variables */
    T("SET BLASTER=A220 I5 D1 T4\r\nSET BLASTER=A220 I5 D1 H5 P330 T6\r\n", L7, "SET BLASTER=A220 I5 D1 T4\r\n" L7 "\r\n");
    T("SET BLASTER=A220 I5 D1 H5 P330 E620 T6\r\n", L7, "SET BLASTER=A220 I5 D1 H5 P330 E620 T6\r\n" L7 "\r\n");
    T("REM - By Windows Setup - SET BLASTER=A220 I5 D1 H5 P330 T6\r\nIF \"%BLASTER%\"==\"\" SET BLASTER=A220 I5 D1 H5 P330 T6\r\n"
      "SET BLASTERX=A220 I5 D1 H5 P330 T6\r\nSET SOUND=C:\\SB16\r\n", L7,
      "REM - By Windows Setup - SET BLASTER=A220 I5 D1 H5 P330 T6\r\nIF \"%BLASTER%\"==\"\" SET BLASTER=A220 I5 D1 H5 P330 T6\r\n"
      "SET BLASTERX=A220 I5 D1 H5 P330 T6\r\nSET SOUND=C:\\SB16\r\n" L7 "\r\n");
    /* somebody else's line after W98SB's would win in DOS: W98SB's goes to the end */
    T("SET BLASTER=A220 I5 D1 H5 P330 T6\r\nSET BLASTER=A220 I5 D1 T4\r\nB\r\n", L7, "SET BLASTER=A220 I5 D1 T4\r\nB\r\n" L7 "\r\n");
    T(L7 "\r\nSET BLASTER=A220 I5 D1 T4", L7, "SET BLASTER=A220 I5 D1 T4\r\n" L7 "\r\n");
    /* the removal: W98SB's lines go, the others stay */
    T("A\r\nSET BLASTER=A220 I5 D1 T4\r\n" L7 "\r\nSET BLASTER=A220 I5 D1 H5 P330 T6\r\nB\r\n", 0, "A\r\nSET BLASTER=A220 I5 D1 T4\r\nB\r\n");
    T("A\r\n" L7, 0, "A\r\n");
    T(L7 "\r\n\x1a", 0, "\x1a");
    /* a text that does not fit is not cut */
    CHECK(blaster_edit("A\r\n", 3, L7, out, 20) == -1);
    CHECK(blaster_edit("A long line that stays\r\n", 24, 0, out, 10) == -1);
    if (fails) { printf("test_blaster: %d check(s) failed\n", fails); return 1; }
    puts("test_blaster: all checks pass");
    return 0;
}
