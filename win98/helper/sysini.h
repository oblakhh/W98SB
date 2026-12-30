/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * sysini.h - the [W98SB] section of SYSTEM.INI (docs/design.md section 6,
 * "SYSTEM.INI"). A pure function over the file's text, so that
 * win98/tests/test_sysini.c checks it on the host. The helper (w98sbh.c,
 * /BLASTER and /NOBLASTER) reads and writes the file.
 *
 * The INF does not write the section, because setupx puts a new section
 * before the file's last line when that line has no line end. The line
 * then belongs to [W98SB]: a device= line of [386Enh] would no longer load
 * its driver. The installers of W98SB 0.5.0 to 0.8.0 did that. Such a line
 * is the one line in [W98SB] that is not W98SB's, and it goes back to the
 * end of the section before. It can stand below W98SB's own lines or, after
 * an update between those versions, above or among them, because they wrote
 * their lines anew. With more than one such line somebody edited the
 * section, and nothing is moved.
 *
 * Installing gives each missing key its default and keeps the values that
 * are there. Removing takes W98SB's keys out, and the section when nothing
 * else is in it. Everything else in the file stays byte for byte.
 */
#ifndef SYSINI_H
#define SYSINI_H

static int si_up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int si_space(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* does the line s[0..n) have this key? */
static int si_is_key(const char *s, long n, const char *key)
{
    long i = 0;
    while (i < n && si_space(s[i])) i++;
    for (; *key; key++, i++) if (i >= n || si_up((unsigned char)s[i]) != si_up((unsigned char)*key)) return 0;
    while (i < n && si_space(s[i])) i++;
    return i < n && s[i] == '=';
}

/* 0: blank, 1: a section's name, 2: [W98SB], 3: a comment, 4: a key of W98SB's, 5: IrqMode, 6: anything else */
static int si_kind(const char *s, long n)
{
    static const char *const keys[] = { "Port", "Irq", "Dma", "HDma", "Mpu", "Verbose", "Prof", "EvFlags",
                                        "EvBoost", "PmWait", "Clock", "WinFM", 0 };
    static const char name[] = "[W98SB]";
    long i = 0, k;
    while (i < n && si_space(s[i])) i++;
    if (i == n) return 0;
    if (s[i] == ';') return 3;
    if (s[i] == '[') {
        for (k = 0; name[k]; k++) if (i + k >= n || si_up((unsigned char)s[i + k]) != name[k]) return 1;
        return 2;
    }
    for (k = 0; keys[k]; k++) if (si_is_key(s, n, keys[k])) return 4;
    return si_is_key(s, n, "IrqMode") ? 5 : 6;
}

static long si_line(const char *in, long n, long a)         /* the end of the line that starts at a, its line end included */
{
    while (a < n && in[a] != '\n') a++;
    return a < n ? a + 1 : n;
}

typedef struct { char *p; long n, max; } si_out;
static void si_put(si_out *o, const char *s, long n)
{
    long i;
    if (o->n < 0 || o->n + n > o->max) { o->n = -1; return; }
    for (i = 0; i < n; i++) o->p[o->n++] = s[i];
}
static void si_puts(si_out *o, const char *s) { long n = 0; while (s[n]) n++; si_put(o, s, n); }
static void si_endline(si_out *o, const char *eol) { if (o->n > 0 && o->p[o->n - 1] != '\n') si_puts(o, eol); }

/* in[0..n): the file. install: 1 the section with all its keys, 0 the section taken out. The new text goes
 * to out[0..max). Returns its length, or -1 when it does not fit. */
static long sysini_edit(const char *in, long n, int install, char *out, long max)
{
    static const char *const def[5][2] = { { "Port", "220" }, { "Irq", "5" }, { "Dma", "1" }, { "HDma", "5" }, { "Mpu", "330" } };
    const char *eol = "\r\n";
    long a, e, i, mark = n, sec = -1, body = 0, end = n, stray = -1, stray_e = 0, before = 0, last = 0;
    int k, strays = 0, others = 0, have[5] = { 0, 0, 0, 0, 0 };
    si_out o;
    o.p = out; o.n = 0; o.max = max;
    while (n && in[n - 1] == 0x1A) n--;                     /* an end-of-file mark stays the last byte */
    for (i = 0; i < n; i++) if (in[i] == '\n') { if (!i || in[i - 1] != '\r') eol = "\n"; break; }
    end = n;
    for (a = 0; a < n; a = e) {                             /* the first [W98SB], the one Windows reads */
        e = si_line(in, n, a);
        k = si_kind(in + a, e - a);
        if (sec < 0) {
            if (k == 2) { sec = a; body = last = e; }
            else if (k) before = e;                         /* the end of the last line with text before it */
            continue;
        }
        if (k == 1 || k == 2) { end = a; break; }
        if (k == 4) for (i = 0; i < 5; i++) if (si_is_key(in + a, e - a, def[i][0])) have[i] = 1;
        if (k == 6) { strays++; stray = a; stray_e = e; }
        if (k == 3) others = 1;
        if (k && k != 6) last = e;
    }
    if (strays != 1 || !before) { if (strays) { others = 1; last = stray_e > last ? stray_e : last; } stray = -1; }

    if (sec < 0) {
        si_put(&o, in, n);
        if (install) {
            si_endline(&o, eol);
            si_puts(&o, "[W98SB]"); si_puts(&o, eol);
            for (i = 0; i < 5; i++) { si_puts(&o, def[i][0]); si_puts(&o, "="); si_puts(&o, def[i][1]); si_puts(&o, eol); }
        }
    } else {
        if (stray >= 0) {                                   /* the moved line, back where it was */
            si_put(&o, in, before);
            si_endline(&o, eol);
            si_put(&o, in + stray, stray_e - stray);
            si_endline(&o, eol);
            si_put(&o, in + before, sec - before);
        } else si_put(&o, in, sec);
        if (install || others) si_put(&o, in + sec, body - sec);
        for (a = body; a < end; a = e) {
            e = si_line(in, n, a);
            k = si_kind(in + a, e - a);
            if (!(a == stray || k == 5 || (!install && (k == 4 || (!k && !others))))) si_put(&o, in + a, e - a);
            if (install && e == last) for (i = 0; i < 5; i++) if (!have[i]) {
                si_endline(&o, eol);
                si_puts(&o, def[i][0]); si_puts(&o, "="); si_puts(&o, def[i][1]); si_puts(&o, eol);
            }
        }
        if (install && last == body) for (i = 0; i < 5; i++) if (!have[i]) {    /* nothing of W98SB's was in it */
            si_endline(&o, eol);
            si_puts(&o, def[i][0]); si_puts(&o, "="); si_puts(&o, def[i][1]); si_puts(&o, eol);
        }
        if (end < n) si_endline(&o, eol);
        si_put(&o, in + end, n - end);
    }
    si_put(&o, in + n, mark - n);
    return o.n;
}

#endif
