/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * winfm.c - WINFM.EXE: a Windows program at the FM chip's ports, the test of
 * [W98SB] WinFM=1 in the test VM (docs/design.md section 16).
 *
 * It does what a program does that looks for an AdLib card (reset both
 * timers, start timer 1, read the status) and then plays one note for 1.5 s,
 * all with IN and OUT at 388h/389h from ring 3 of the System VM. The result
 * is one line in C:\SB\RES\WINFM.TXT: "winfm: status 00 then c0 then 00:
 * PASS" where the emulated chip answers, FAIL where nothing does (FFh).
 *
 * CRT-free (kernel32/user32 only), subsystem windows: no console window.
 */
#include <windows.h>

static void outb(unsigned short port, unsigned char v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port)); }
static unsigned char inb(unsigned short port) { unsigned char v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }

/* a register write with the delays of status reads programs use: 6 after the index, 35 after the data */
static void opl(unsigned char reg, unsigned char v)
{
    int i;
    outb(0x388, reg);
    for (i = 0; i < 6; i++) inb(0x388);
    outb(0x389, v);
    for (i = 0; i < 35; i++) inb(0x388);
}

void __stdcall start(void)
{
    char line[96];
    unsigned char s1, s2, s3;
    DWORD n;
    HANDLE f;
    opl(4, 0x60); opl(4, 0x80);             /* both timers masked, the flags reset */
    s1 = inb(0x388);
    opl(2, 0xFF); opl(4, 0x21);             /* timer 1: 80 us */
    Sleep(5);
    s2 = inb(0x388);
    opl(4, 0x60); opl(4, 0x80);
    s3 = inb(0x388);
    n = (DWORD)wsprintfA(line, "winfm: status %02x then %02x then %02x: %s\r\n", s1, s2, s3,
                         (s1 & 0xE0) == 0 && (s2 & 0xE0) == 0xC0 && (s3 & 0xE0) == 0 ? "PASS" : "FAIL");
    f = CreateFileA("C:\\SB\\RES\\WINFM.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, line, n, &n, NULL); CloseHandle(f); }
    opl(0x20, 0x01); opl(0x40, 0x10); opl(0x60, 0xF0); opl(0x80, 0x77);    /* voice 0: modulator */
    opl(0x23, 0x01); opl(0x43, 0x00); opl(0x63, 0xF0); opl(0x83, 0x77);    /* carrier */
    opl(0xA0, 0x41); opl(0xB0, 0x32);       /* 440 Hz, key on */
    Sleep(1500);
    opl(0xB0, 0x12);                        /* key off */
    Sleep(500);
    ExitProcess(0);
}
