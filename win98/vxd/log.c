/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * log.c - the VxD's log: a small printf to QEMU's debug console (port E9h,
 * used only when the port reads back E9h, which no PC does) and to the log
 * ring in the shared memory, which the helper saves to a file.
 */
#include <stdarg.h>
#include "vxd.h"

static u8 e9_tested, e9_on;
static u8 early[1024];
static u32 early_n;

static void emit(char c)
{
    if (e9_on) io_out8(0xE9, (u8)c);
    if (g_shm) {
        g_shm->log[g_shm->log_wr % W98SB_LOG_BYTES] = (u8)c;
        g_shm->log_wr++;
    } else if (early_n < sizeof early) {
        early[early_n++] = (u8)c;
    }
}

void log_attach(void)           /* the shared memory exists now: move the early lines in */
{
    u32 i;
    for (i = 0; i < early_n; i++) {
        g_shm->log[g_shm->log_wr % W98SB_LOG_BYTES] = early[i];
        g_shm->log_wr++;
    }
    early_n = 0;
}

static void num(u32 v, u32 base, int width, char pad)
{
    char b[12];
    int n = 0;
    do { u32 d = v % base; b[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
    while (width-- > n) emit(pad);
    while (n) emit(b[--n]);
}

void sbh_log(const char *fmt, ...)
{
    va_list ap;
    u32 f = cpu_save_flags_cli();
    if (!e9_tested) { e9_tested = 1; e9_on = (u8)(io_in8(0xE9) == 0xE9); }
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        int width = 0;
        char pad = ' ';
        if (*fmt != '%') { emit(*fmt); continue; }
        fmt++;
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        switch (*fmt) {
        case 'u': num(va_arg(ap, u32), 10, width, pad); break;
        case 'x': num(va_arg(ap, u32), 16, width, pad); break;
        case 's': { const char *p = va_arg(ap, const char *); while (*p) emit(*p++); break; }
        case '%': emit('%'); break;
        default: emit('?'); break;
        }
    }
    va_end(ap);
    emit('\r'); emit('\n');
    cpu_restore_flags(f);
}
