/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * blaster.h - W98SB's SET BLASTER line in C:\AUTOEXEC.BAT (docs/design.md
 * section 6, "BLASTER follows the settings"). A pure function over the
 * file's text, so that win98/tests/test_blaster.c checks it on the host;
 * the helper (w98sbh.c, /BLASTER) reads and writes the file.
 *
 * W98SB's line is one of exactly this form, in any case of letters:
 *     SET BLASTER=A220 I5 D1 H5 P330 T6
 * the six fields in this order with one space between them, whatever their
 * values: the installers of W98SB 0.5.0 to 0.7.0 appended such a line at
 * each installation, and their documents told the user to change the
 * values in it. The file ends up with one such line that names the card,
 * in the place of the last one it had, and the others are taken out. Any
 * other SET BLASTER line (other fields, as a sound card's own installer
 * writes it: T4, E620, no H) is somebody else's and stays as it is. DOS
 * keeps the last SET, so when such a line comes after W98SB's last one,
 * W98SB's line goes to the file's end instead. A line of W98SB's form that
 * another installer wrote cannot be told from W98SB's own: it would lose
 * to W98SB's line after it anyway. Everything else in the file stays byte
 * for byte, with its line ends.
 */
#ifndef BLASTER_H
#define BLASTER_H

static int bl_up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* does s[0..n) start with the word w (upper case), in any case of letters? Returns its length or 0. */
static long bl_word(const char *s, long n, const char *w)
{
    long i;
    for (i = 0; w[i]; i++) if (i >= n || bl_up((unsigned char)s[i]) != w[i]) return 0;
    return i;
}

static long bl_digits(const char *s, long n, int hex)
{
    long i;
    for (i = 0; i < n; i++) {
        int c = bl_up((unsigned char)s[i]);
        if (!((c >= '0' && c <= '9') || (hex && c >= 'A' && c <= 'F'))) break;
    }
    return i;
}

/* 0: not a SET BLASTER line, 1: W98SB's, 2: another SET BLASTER line */
static int bl_kind(const char *s, long n)
{
    static const char field[5] = { 'A', 'I', 'D', 'H', 'P' };
    long i = 0, k, d;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) n--;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i < n && s[i] == '@') i++;
    if (!(k = bl_word(s + i, n - i, "SET"))) return 0;
    i += k;
    if (i >= n || (s[i] != ' ' && s[i] != '\t')) return 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (!(k = bl_word(s + i, n - i, "BLASTER"))) return 0;
    i += k;
    while (i < n && s[i] == ' ') i++;
    if (i >= n || s[i] != '=') return 0;
    i++;
    for (k = 0; k < 5; k++) {
        if (i >= n || bl_up((unsigned char)s[i]) != field[k]) return 2;
        i++;
        d = bl_digits(s + i, n - i, k == 0 || k == 4);
        if (!d) return 2;
        i += d;
        if (i >= n || s[i] != ' ') return 2;
        i++;
    }
    return bl_word(s + i, n - i, "T6") == 2 && i + 2 == n ? 1 : 2;
}

/* in[0..n): the file. line: W98SB's line without a line end, or 0 to take W98SB's lines out. The new
 * text goes to out[0..max). Returns its length, or -1 when it does not fit. */
static long blaster_edit(const char *in, long n, const char *line, char *out, long max)
{
    long i, a, e, o = 0, last_ours = -1, last_other = -1, keep = -1, idx, len = 0, tail = 0;
    const char *eol = "\r\n";
    int k;
    while (line && line[len]) len++;
    while (n && in[n - 1] == 0x1A) { n--; tail++; }         /* an end-of-file mark stays the last byte */
    for (i = 0; i < n; i++)
        if (in[i] == '\n') { if (!i || in[i - 1] != '\r') eol = "\n"; break; }
    for (a = 0, idx = 0; a < n; a = e, idx++) {
        for (e = a; e < n && in[e] != '\n'; e++) ;
        k = bl_kind(in + a, e - a);
        if (e < n) e++;
        if (k == 1) last_ours = idx; else if (k == 2) last_other = idx;
    }
    if (line && last_ours > last_other) keep = last_ours;
    for (a = 0, idx = 0; a < n; a = e, idx++) {
        long body;
        for (e = a; e < n && in[e] != '\n'; e++) ;
        body = e - a;
        k = bl_kind(in + a, body);
        if (e < n) e++;
        if (k != 1) {
            if (o + (e - a) > max) return -1;
            for (i = a; i < e; i++) out[o++] = in[i];
            continue;
        }
        if (idx != keep) continue;
        while (body && in[a + body - 1] == '\r') body--;    /* the line's own end stays */
        if (o + len + (e - a - body) > max) return -1;
        for (i = 0; i < len; i++) out[o++] = line[i];
        for (i = a + body; i < e; i++) out[o++] = in[i];
    }
    if (line && keep < 0) {
        if (o + len + 4 > max) return -1;
        if (o && out[o - 1] != '\n') for (i = 0; eol[i]; i++) out[o++] = eol[i];
        for (i = 0; i < len; i++) out[o++] = line[i];
        for (i = 0; eol[i]; i++) out[o++] = eol[i];
    }
    if (o + tail > max) return -1;
    while (tail--) out[o++] = 0x1A;
    return o;
}

#endif
