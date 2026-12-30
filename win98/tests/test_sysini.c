/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_sysini.c - host test of the helper's edit of SYSTEM.INI
 * (win98/helper/sysini.h, docs/design.md section 6): the [W98SB] section
 * added, completed and removed, a line that an earlier installer moved into
 * it put back, all the rest byte for byte.
 */
#include <stdio.h>
#include <string.h>
#include "sysini.h"

static int fails;
#define DEF "Port=220\r\nIrq=5\r\nDma=1\r\nHDma=5\r\nMpu=330\r\n"
#define SEC "[W98SB]\r\n" DEF
#define ENH "[boot]\r\nshell=Explorer.exe\r\n\r\n[386Enh]\r\ndevice=*vcd\r\n"

static void t(int ln, const char *in, int install, const char *want)
{
    char out[2048], again[2048];
    long n = sysini_edit(in, (long)strlen(in), install, out, sizeof out), m, i;
    if (n != (long)strlen(want) || memcmp(out, want, (size_t)n)) {
        fails++;
        printf("FAIL line %d: got %ld bytes:\n%.*s\n", ln, n, (int)(n < 0 ? 0 : n), out);
        return;
    }
    m = sysini_edit(out, n, install, again, sizeof again);  /* a second run changes nothing */
    if (m != n || memcmp(out, again, (size_t)n)) { fails++; printf("FAIL line %d: not stable\n", ln); }
    for (i = 0; i < n; i++)                                 /* too little room is an error, never a cut file */
        if (sysini_edit(in, (long)strlen(in), install, again, i) != -1) { fails++; printf("FAIL line %d: room %ld\n", ln, i); break; }
}
#define ADD(in, want) t(__LINE__, in, 1, want)
#define DEL(in, want) t(__LINE__, in, 0, want)

int main(void)
{
    /* a new section comes after everything, also after a last line without a line end */
    ADD("", SEC);
    ADD(ENH, ENH SEC);
    ADD(ENH "device=C:\\A.VXD", ENH "device=C:\\A.VXD\r\n" SEC);
    ADD(ENH "[TTFontDimenCache]\r\n0 22=13 22", ENH "[TTFontDimenCache]\r\n0 22=13 22\r\n" SEC);
    ADD(ENH "a=b\x1a", ENH "a=b\r\n" SEC "\x1a");
    ADD("[a]\nb=c", "[a]\nb=c\n[W98SB]\nPort=220\nIrq=5\nDma=1\nHDma=5\nMpu=330\n");
    /* what is there stays, what is missing comes in, IrqMode goes */
    ADD(ENH SEC, ENH SEC);
    ADD("[w98sb]\r\nirq = 7\r\nClock=2\r\n; mine\r\n\r\n[x]\r\ny=z",
        "[w98sb]\r\nirq = 7\r\nClock=2\r\n; mine\r\nPort=220\r\nDma=1\r\nHDma=5\r\nMpu=330\r\n\r\n[x]\r\ny=z");
    ADD("[W98SB]\r\n" DEF "IrqMode=0\r\n[x]\r\n", SEC "[x]\r\n");
    ADD(ENH "[W98SB]", ENH SEC);
    ADD(ENH "[W98SB]\r\n\r\n[x]\r\n", ENH "[W98SB]\r\n\r\n" DEF "[x]\r\n");
    ADD(ENH "[W98SB]\r\nPort=240", ENH "[W98SB]\r\nPort=240\r\nIrq=5\r\nDma=1\r\nHDma=5\r\nMpu=330\r\n");
    /* the line that setupx moved goes back: a driver, the font cache, at the file's end or not */
    ADD(ENH SEC "\r\ndevice=C:\\A.VXD", ENH "device=C:\\A.VXD\r\n" SEC "\r\n");
    ADD(ENH SEC "\r\ndevice=C:\\A.VXD\r\n\r\n[x]\r\ny=z", ENH "device=C:\\A.VXD\r\n" SEC "\r\n\r\n[x]\r\ny=z");
    ADD("[386Enh]\n" SEC "\r\ndevice=C:\\A.VXD\r\n", "[386Enh]\ndevice=C:\\A.VXD\r\n[W98SB]\r\n" DEF "\r\n");
    ADD("[f]\r\n0 20=12 20\r\n" SEC "\r\n0 22=13 22", "[f]\r\n0 20=12 20\r\n0 22=13 22\r\n" SEC "\r\n");
    ADD("[a]\r\nb=c\r\n\r\n" SEC "d=e\r\n", "[a]\r\nb=c\r\nd=e\r\n\r\n" SEC);
    /* what 0.8.0's removal left behind */
    ADD(ENH "[W98SB]\r\n\r\ndevice=C:\\A.VXD\r\n", ENH "device=C:\\A.VXD\r\n" "[W98SB]\r\n\r\n" DEF);
    DEL(ENH "[W98SB]\r\n\r\ndevice=C:\\A.VXD\r\n", ENH "device=C:\\A.VXD\r\n");
    /* after an update from 0.5.0 it stands above W98SB's lines, or among them */
    ADD("[f]\r\n0 20=12 20\r\n[W98SB]\r\n\r\n0 22=13 22\r\n" DEF "\r\n", "[f]\r\n0 20=12 20\r\n0 22=13 22\r\n[W98SB]\r\n\r\n" DEF "\r\n");
    ADD(ENH SEC "device=C:\\A.VXD\r\nClock=2\r\n", ENH "device=C:\\A.VXD\r\n" SEC "Clock=2\r\n");
    DEL(ENH "[W98SB]\r\ndevice=C:\\A.VXD\r\n" DEF, ENH "device=C:\\A.VXD\r\n");
    /* not the installer's doing: two such lines, or no section before */
    ADD(ENH SEC "a=1\r\nb=2\r\n", ENH SEC "a=1\r\nb=2\r\n");
    ADD(ENH "[W98SB]\r\na=1\r\n" DEF "b=2\r\n", ENH "[W98SB]\r\na=1\r\n" DEF "b=2\r\n");
    ADD(SEC "a=1\r\n", SEC "a=1\r\n");
    /* the removal */
    DEL("", "");
    DEL(ENH "a=b", ENH "a=b");
    DEL(ENH SEC, ENH);
    DEL(ENH SEC "Clock=2\r\nIrqMode=0\r\n\r\n[x]\r\ny=z", ENH "[x]\r\ny=z");
    DEL(ENH SEC "\r\ndevice=C:\\A.VXD", ENH "device=C:\\A.VXD\r\n");
    DEL(ENH "[W98SB]\r\n; mine\r\n" DEF, ENH "[W98SB]\r\n; mine\r\n");
    DEL(ENH SEC "a=1\r\nb=2\r\n", ENH "[W98SB]\r\na=1\r\nb=2\r\n");
    if (!fails) printf("test_sysini: all passed\n");
    return fails != 0;
}
