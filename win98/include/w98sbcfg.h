/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98sbcfg.h - what the helper W98SBH.EXE and Device Manager's page
 * W98SBUI.DLL share (docs/design.md section 13, "The page in Device
 * Manager"): the registry values and the delay presets. Compiled by MinGW
 * (the helper, Win32) and by Open Watcom's 16-bit compiler (the page), so
 * it holds only names and numbers that mean the same to both.
 */
#ifndef W98SBCFG_H
#define W98SBCFG_H

/* HKEY_LOCAL_MACHINE: the settings, strings. Preset is "1" to "3";
 * Compatible "1" keeps everything on waveOut, also where DirectSound has
 * hardware buffers (the helper's /NODS). The helper reads them when it
 * starts; the page writes them and starts the helper anew. */
#define W98SB_REG_KEY       "Software\\W98SB"
#define W98SB_REG_PRESET    "Preset"
#define W98SB_REG_COMPAT    "Compatible"
#define W98SB_REG_TIMERFIX  "TimerFix"      /* "0": the timer fix is off (docs/design.md section 15). Read by the VxD
                                               when Windows starts, and by the helper */
#define W98SB_REG_WINFM     "WinFM"         /* "1": Windows programs get the emulated FM chip at 388h-38Bh
                                               (docs/design.md section 16). Read like TimerFix */
/* The volume boost on digital sound and FM in dB: "6" or "12", anything
 * else is none (the helper's /V goes before it). Read by the helper when it
 * starts. */
#define W98SB_REG_BOOST     "VolumeBoost"
#define W98SB_BOOSTS        3
#define W98SB_BOOST_TABLE   { 0, 6, 12 }
/* The status, strings in plain words: the helper writes them when it starts,
 * when it ends and when the page asks, and only what has changed. It writes
 * only below a W98SB key that is there: after the removal nothing comes back. */
#define W98SB_REG_STATUS_SUB "Status"
#define W98SB_REG_STATUS    W98SB_REG_KEY "\\" W98SB_REG_STATUS_SUB
#define W98SB_ST_DRIVER     "Driver"
#define W98SB_ST_DIGITAL    "Digital"
#define W98SB_ST_FM         "FM"
#define W98SB_ST_BUFFERS    "Buffers"
/* Which way digital sound and FM go, one letter each: D DirectSound, C the
 * compatible path (waveOut), ? not known yet (nothing has played), then a *
 * when an option on the command line overrides the preset. The page takes
 * it for the line under the presets, which it greys when the preset does
 * not decide. */
#define W98SB_ST_PATH       "Path"
#define W98SB_ST_DETAIL     "Detail"    /* the exact reasons, for the export */
#define W98SB_ST_TIMER      "Timer"     /* why the timer fix is not as the switch says, empty when it is */
#define W98SB_ST_BOOST      "Boost"     /* beside the volume boost's list: what /V on the command line sets, else empty */
#define W98SB_ST_LOG        "Log"       /* the helper's /LOG file, empty without one */
/* W98SBH /EXPORT writes here what the page shows when the export is done
 * (the page empties the value before it starts the export). */
#define W98SB_ST_EXPORT     "Export"
#define W98SB_EXPORT_NAME   "W98SB-log.txt"     /* on the desktop, written anew each time */
#define W98SB_EXPORT_MAX    600         /* bytes of the export's message, with its 0 */
#define W98SB_ST_MAX        200         /* bytes of one status string, with its 0 */
/* W98SB's line in C:\AUTOEXEC.BAT, which the helper keeps equal to the card's
 * settings (W98SBH /BLASTER, win98/helper/blaster.h, docs/design.md section 6):
 * port, IRQ, DMA, 16-bit DMA, MPU port. */
#define W98SB_BLASTER_FMT   "SET BLASTER=A%lX I%lu D%lu H%lu P%lX T6"
/* The helper's command line, as the installer wrote it: the page starts it
 * with /RESTART added. */
#define W98SB_REG_RUN       "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define W98SB_REG_RUN_NAME  "W98SBH"

/* The running helper has a hidden window of this class. The page finds it
 * (the helper runs) and posts this message to it (write the status now). */
#define W98SB_STATUS_CLASS  "W98SBHS"
#define W98SB_STATUS_ASK    0x0401      /* WM_USER + 1 */

/* The presets, in ms: /Q and /P for the compatible path (waveOut), /DL and
 * /FL for DirectSound's hardware buffers. Balanced is what the helper does
 * without any setting. */
struct w98sb_preset {
    const char *name;
    unsigned short q, p, dl, fl;
    unsigned short dlmax;       /* /DLMAX: how far the driver may raise /DL by itself */
};
/* How much sound is buffered ahead, as the page and the status show it: one
 * figure per kind of sound for the path in use, or both paths while it is
 * not known. Compatible path: digital sound /Q + /P, FM /Q + the helper's
 * OPL_LAT. DirectSound: digital sound /DL, FM /FL + the helper's OPL_LAT_DS
 * (the helper checks that the two constants here are its own). */
#define W98SB_FM_WAVE_MS     20
#define W98SB_FM_DS_MS       3
#define W98SB_FMT_ONE        "Digital sound: %u ms, FM: %u ms"
#define W98SB_FMT_BOTH       "DirectSound: %u / %u ms, compatible: %u / %u ms"
#define W98SB_PRESETS        3
#define W98SB_PRESET_DEFAULT 2
#define W98SB_PRESET_TABLE   { { "Aggressive", 40, 20, 5, 10, 20 }, \
                               { "Balanced",   60, 30, 5, 20, 40 }, \
                               { "Relaxed",   100, 50, 10, 40, 60 } }

#endif
