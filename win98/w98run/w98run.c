/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98run.c - test runner inside the Windows 98 test VM (tools/qemu/w98vm.py).
 *
 * Started by WIN.INI's run= line. Reads C:\SB\RUN.TXT, one job per line:
 *
 *     & command line          start it and go on (the helper)
 *     N command line          start it, wait up to N seconds for it to end
 *                             or for the file C:\SB\RES\DONE to appear
 *                             (deleted before each job); then end it
 *     # comment
 *
 * Every step is logged to C:\SB\RES\RUN.LOG. After the last line Windows is
 * shut down (the VM powers off, the host reads C:\SB\RES back). Without a
 * RUN.TXT nothing happens: the desktop stays (interactive runs).
 *
 * CRT-free (kernel32/user32 only), subsystem windows: no console window.
 */
#include <windows.h>

static HANDLE logf = INVALID_HANDLE_VALUE;

static void put(const char *s)
{
    DWORD n;
    if (logf != INVALID_HANDLE_VALUE) { WriteFile(logf, s, lstrlenA(s), &n, NULL); FlushFileBuffers(logf); }
}

static void putf(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(b, fmt, ap);
    va_end(ap);
    put(b);
}

static int exists(const char *p) { return GetFileAttributesA(p) != 0xFFFFFFFFu; }

static void job(char *line)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD t0 = GetTickCount(), limit = 0, code = 0;
    int nowait = 0;
    while (*line == ' ') line++;
    if (!*line || *line == '#') return;
    if (*line == '&') { nowait = 1; line++; }
    else { while (*line >= '0' && *line <= '9') limit = limit * 10 + (DWORD)(*line++ - '0'); }
    while (*line == ' ') line++;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    DeleteFileA("C:\\SB\\RES\\DONE");
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, "C:\\SB", &si, &pi)) {
        putf("[%lu] FAILED to start (error %lu): %s\r\n", t0, GetLastError(), line);
        return;
    }
    putf("[%lu] started%s: %s\r\n", t0, nowait ? " (no wait)" : "", line);
    if (!nowait) {
        for (;;) {
            if (WaitForSingleObject(pi.hProcess, 250) == WAIT_OBJECT_0) {
                GetExitCodeProcess(pi.hProcess, &code);
                putf("[%lu] ended, exit code %lu, %lu ms\r\n", GetTickCount(), code, GetTickCount() - t0);
                break;
            }
            if (exists("C:\\SB\\RES\\DONE")) {
                putf("[%lu] DONE file after %lu ms\r\n", GetTickCount(), GetTickCount() - t0);
                Sleep(500);
                TerminateProcess(pi.hProcess, 0);
                break;
            }
            if (GetTickCount() - t0 > limit * 1000u) {
                putf("[%lu] TIMEOUT after %lu s, terminating\r\n", GetTickCount(), limit);
                TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

void __stdcall start(void)
{
    static char buf[16384];
    HANDLE f;
    DWORD n = 0;
    char *p, *e;
    f = CreateFileA("C:\\SB\\RUN.TXT", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) ExitProcess(0);
    ReadFile(f, buf, sizeof buf - 1, &n, NULL);
    CloseHandle(f);
    buf[n] = 0;
    CreateDirectoryA("C:\\SB\\RES", NULL);
    logf = CreateFileA("C:\\SB\\RES\\RUN.LOG", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    putf("[%lu] w98run: %lu bytes of RUN.TXT\r\n", GetTickCount(), n);
    Sleep(3000);                        /* let the shell settle */
    for (p = buf; *p; p = e) {
        for (e = p; *e && *e != '\r' && *e != '\n'; e++) ;
        while (*e == '\r' || *e == '\n') *e++ = 0;
        job(p);
    }
    putf("[%lu] w98run: shutting Windows down\r\n", GetTickCount());
    CloseHandle(logf);
    Sleep(1000);
    ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCE, 0);
    Sleep(60000);
    ExitProcess(0);
}
