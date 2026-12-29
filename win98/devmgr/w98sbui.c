/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98sbui.c - W98SBUI.DLL, the page "Settings" on W98SB's entry in Device
 * Manager (docs/design.md section 13, "The page in Device Manager").
 *
 * Windows 98's Device Manager is 16-bit code and takes extra pages from a
 * 16-bit DLL: the entry's driver key names it in the value EnumPropPages
 * ("file,function"), Device Manager loads it and calls the function, and
 * the function makes a page with COMMCTRL's CreatePropertySheetPage and
 * hands it to the callback it was given. The declarations below are written
 * from those interface facts (section 3 names the sources).
 *
 * The page shows what the helper wrote to the registry (it asks the running
 * helper for fresh lines once a second) and sets the delay preset, the
 * choice of the compatible path, the two switches and the volume boost there. A change starts the helper anew: it
 * reads the registry when it starts. "Export log" starts W98SBH /EXPORT,
 * which writes the file and leaves its answer in the registry. Nothing here
 * waits for the helper: the timers look again.
 *
 * Open Watcom, 16-bit, large model, one data segment that is not the
 * caller's stack (docs/build.md "Flags and why").
 */
#include <string.h>
#include <windows.h>
#include "w98sbcfg.h"
#include "w98sbui.h"
#include "../../tools/dos/ownotice.h"   /* the DLL links Open Watcom's C run-time library too */

/* ---- the 16-bit property sheet interface of COMMCTRL.DLL */
#define WM_NOTIFY       0x004E
#define DWL_MSGRESULT   0
#define PSN_APPLY       ((UINT)-202)
#define PSM_CHANGED     (WM_USER + 104)
#define WM_CTLCOLORSTATIC 0x0138     /* what Windows 95 and later send instead of WM_CTLCOLOR */
typedef void FAR *HPROPSHEETPAGE;
typedef BOOL (CALLBACK *LPFNADDPROPSHEETPAGE)(HPROPSHEETPAGE, LPARAM);
typedef struct {            /* 38 bytes */
    DWORD     dwSize;
    DWORD     dwFlags;      /* 0: the dialog's caption is the tab's name, no icon, no callback */
    HINSTANCE hInstance;
    LPCSTR    pszTemplate;
    LPCSTR    pszIcon;
    LPCSTR    pszTitle;
    DLGPROC   pfnDlgProc;
    LPARAM    lParam;
    FARPROC   pfnCallback;
    UINT FAR *pcRefParent;
} PROPSHEETPAGE;
typedef struct { HWND hwndFrom; WORD r1; UINT idFrom; WORD r2; UINT code; } NMHDR;     /* the code is the word at offset 8 */
HPROPSHEETPAGE WINAPI CreatePropertySheetPage(const PROPSHEETPAGE FAR *);   /* COMMCTRL.160 */

/* ---- the registry functions of the 16-bit KERNEL (the names here are ours: w98sbui.lnk gives the ordinals) */
#define HKLM            0x80000002UL
#define REG_SZ          1UL
LONG WINAPI KRegOpenKey(DWORD key, LPCSTR sub, DWORD FAR *result);                                      /* KERNEL.217 */
LONG WINAPI KRegCreateKey(DWORD key, LPCSTR sub, DWORD FAR *result);                                    /* KERNEL.218 */
LONG WINAPI KRegCloseKey(DWORD key);                                                                    /* KERNEL.220 */
LONG WINAPI KRegQueryValueEx(DWORD key, LPCSTR name, DWORD FAR *res, DWORD FAR *type, BYTE FAR *data,
                             DWORD FAR *bytes);                                                         /* KERNEL.225 */
LONG WINAPI KRegSetValueEx(DWORD key, LPCSTR name, DWORD res, DWORD type, const BYTE FAR *data, DWORD bytes); /* KERNEL.226 */

static HINSTANCE inst;
static const struct w98sb_preset presets[W98SB_PRESETS] = W98SB_PRESET_TABLE;
static int saved;           /* the preset in the registry, 1 to 3 */
static int saved_compat;    /* the compatible path chosen there */
static int saved_timer;     /* the timer fix chosen there */
static int saved_winfm;     /* Emulate OPL3 chip for Windows games chosen there */
static int saved_boost;     /* the volume boost chosen there: its place in the list */
static const int boosts[W98SB_BOOSTS] = W98SB_BOOST_TABLE;   /* dB */
static int export_looks;    /* how often the export's answer has been looked for */
static int grey;            /* the line under the presets is drawn in the colour of disabled text */
static HBRUSH face;         /* the page's background, for that line */
static char path[8];        /* the helper's W98SB_ST_PATH, empty while it does not run */
static const int rows[5] = { IDC_DRIVER, IDC_HELPER, IDC_DIGITAL, IDC_FM, IDC_DELAYS };

/* a string from the registry; empty when it is not there */
static void reg_get(DWORD root, LPCSTR key, LPCSTR name, char *out, UINT size)
{
    DWORD k, type = 0, n = size - 1;
    out[0] = 0;
    if (KRegOpenKey(root, key, &k) != 0) return;
    if (KRegQueryValueEx(k, name, NULL, &type, (BYTE FAR *)out, &n) != 0 || type != REG_SZ) n = 0;
    out[n < size ? (UINT)n : size - 1] = 0;
    KRegCloseKey(k);
}

static int preset_get(void)
{
    char v[8];
    reg_get(HKLM, W98SB_REG_KEY, W98SB_REG_PRESET, v, sizeof v);
    return v[0] >= '1' && v[0] < '1' + W98SB_PRESETS && !v[1] ? v[0] - '0' : W98SB_PRESET_DEFAULT;
}

static BOOL reg_set(LPCSTR key, LPCSTR name, LPCSTR v)
{
    DWORD k;
    LONG r;
    if (KRegCreateKey(HKLM, key, &k) != 0) return FALSE;
    r = KRegSetValueEx(k, name, 0, REG_SZ, (const BYTE FAR *)v, (DWORD)lstrlen(v) + 1);
    KRegCloseKey(k);
    return r == 0;
}

static BOOL digit_set(LPCSTR name, int d)
{
    char v[2];
    v[0] = (char)('0' + d); v[1] = 0;
    return reg_set(W98SB_REG_KEY, name, v);
}

static int compat_get(void)
{
    char v[8];
    reg_get(HKLM, W98SB_REG_KEY, W98SB_REG_COMPAT, v, sizeof v);
    return v[0] == '1' && !v[1];
}

static int timer_get(void)     /* on unless the registry says "0" */
{
    char v[8];
    reg_get(HKLM, W98SB_REG_KEY, W98SB_REG_TIMERFIX, v, sizeof v);
    return !(v[0] == '0' && !v[1]);
}

static int winfm_get(void)     /* off unless the registry says "1" */
{
    char v[8];
    reg_get(HKLM, W98SB_REG_KEY, W98SB_REG_WINFM, v, sizeof v);
    return v[0] == '1' && !v[1];
}

static int boost_get(void)     /* none unless the registry names one of the list's steps */
{
    char v[8], t[8];
    int i;
    reg_get(HKLM, W98SB_REG_KEY, W98SB_REG_BOOST, v, sizeof v);
    for (i = 1; i < W98SB_BOOSTS; i++) {
        wsprintf(t, "%d", boosts[i]);
        if (!lstrcmp(v, t)) return i;
    }
    return 0;
}

static BOOL boost_set(int i)
{
    char v[8];
    wsprintf(v, "%d", boosts[i]);
    return reg_set(W98SB_REG_KEY, W98SB_REG_BOOST, v);
}

static int boost_chosen(HWND dlg)
{
    int i = (int)SendDlgItemMessage(dlg, IDC_BOOST, CB_GETCURSEL, 0, 0);
    return i >= 0 && i < W98SB_BOOSTS ? i : saved_boost;
}

/* a text only when it differs: no flicker once a second. TRUE: it changed. */
static BOOL text(HWND dlg, int id, LPCSTR s)
{
    char old[W98SB_ST_MAX];
    GetDlgItemText(dlg, id, old, sizeof old);
    if (!lstrcmp(old, s)) return FALSE;
    SetDlgItemText(dlg, id, s);
    return TRUE;
}

/* The status lines one below the other, each as high as its text needs at
 * the width the dialog gave it: no empty lines between them, whatever the
 * helper has to say and whatever the font. */
#define FLOW (SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW)
static void reflow(HWND dlg)
{
    char b[W98SB_ST_MAX];
    static int bottom;
    RECT r, lr, m, all;
    HDC dc = GetDC(dlg);
    HFONT font = (HFONT)SendMessage(dlg, WM_GETFONT, 0, 0), old = font ? (HFONT)SelectObject(dc, font) : (HFONT)0;
    HWND v, l;
    int i, y = 0, line, h;
    for (i = 0; i < 5; i++) {
        v = GetDlgItem(dlg, rows[i]);
        l = GetDlgItem(dlg, rows[i] + IDC_LABEL);
        GetWindowRect(v, &r);
        ScreenToClient(dlg, (POINT FAR *)&r.left);
        ScreenToClient(dlg, (POINT FAR *)&r.right);
        GetWindowRect(l, &lr);
        ScreenToClient(dlg, (POINT FAR *)&lr.left);
        ScreenToClient(dlg, (POINT FAR *)&lr.right);
        if (!i) y = r.top;
        line = lr.bottom - lr.top;
        GetWindowText(v, b, sizeof b);
        m = r;                          /* the height of the text at this width */
        m.bottom = m.top;
        DrawText(dc, b, -1, &m, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        h = m.bottom - m.top < line ? line : m.bottom - m.top;
        SetWindowPos(l, (HWND)0, lr.left, y, lr.right - lr.left, line, FLOW);
        SetWindowPos(v, (HWND)0, r.left, y, r.right - r.left, h, FLOW);
        if (!i) { all.left = lr.left; all.top = y; all.right = r.right; }
        y += h + 1;
    }
    if (old) SelectObject(dc, old);
    ReleaseDC(dlg, dc);
    /* everything the lines covered before or cover now is painted anew: a moved line leaves nothing behind */
    all.bottom = y > bottom ? y : bottom;
    bottom = y;
    RedrawWindow(dlg, &all, (HRGN)0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static int chosen(HWND dlg)
{
    int i;
    for (i = 0; i < W98SB_PRESETS; i++) if (IsDlgButtonChecked(dlg, IDC_PRESET1 + i)) return i + 1;
    return saved;
}

/* The line under the presets: what the chosen one buffers on the path the
 * sound takes, or on both paths while that is not known (nothing has
 * played, or the check box was just cleared). Nothing without the helper. */
static void values(HWND dlg)
{
    char b[W98SB_ST_MAX];
    const struct w98sb_preset *p = &presets[chosen(dlg) - 1];
    char d = path[0], f = path[1];
    if (IsDlgButtonChecked(dlg, IDC_COMPAT)) d = f = 'C';
    else if (saved_compat) d = f = '?';
    if (!path[0]) b[0] = 0;
    else if ((d != 'D' && d != 'C') || (f != 'D' && f != 'C'))
        wsprintf(b, W98SB_FMT_BOTH, p->dl, p->fl + W98SB_FM_DS_MS, p->q + p->p, p->q + W98SB_FM_WAVE_MS);
    else
        wsprintf(b, W98SB_FMT_ONE, d == 'D' ? p->dl : p->q + p->p, f == 'D' ? p->fl + W98SB_FM_DS_MS : p->q + W98SB_FM_WAVE_MS);
    text(dlg, IDC_VALUES, b);
    /* greyed while the command line decides (PageProc's WM_CTLCOLOR): the Buffers row above has the figures in use */
    if (grey != (path[0] && path[1] && path[2] == '*')) {
        grey = !grey;
        InvalidateRect(GetDlgItem(dlg, IDC_VALUES), NULL, TRUE);
    }
}

/* The status: the helper's lines while it runs. Without it only what is
 * known then: that it does not run, and why the driver is not loaded when
 * that is why. */
static void status(HWND dlg)
{
    char b[W98SB_ST_MAX];
    BOOL changed;
    HWND helper = FindWindow(W98SB_STATUS_CLASS, NULL);
    if (helper) PostMessage(helper, W98SB_STATUS_ASK, 0, 0);    /* fresh lines for the next time */
    reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_DRIVER, b, sizeof b);
    if (helper) { if (b[0] != 'R') lstrcpy(b, "Running"); }    /* its own word: it may add that BLASTER is not the card's */
    else if (b[0] != 'N') lstrcpy(b, "Unknown (helper not running)");
    changed = text(dlg, IDC_DRIVER, b);
    changed |= text(dlg, IDC_HELPER, helper ? "Running" : "Not running");
    if (helper) reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_DIGITAL, b, sizeof b); else lstrcpy(b, "-");
    changed |= text(dlg, IDC_DIGITAL, b);
    if (helper) reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_FM, b, sizeof b); else lstrcpy(b, "-");
    changed |= text(dlg, IDC_FM, b);
    if (helper) reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_BUFFERS, b, sizeof b); else lstrcpy(b, "-");
    changed |= text(dlg, IDC_DELAYS, b);
    if (helper) {
        reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_PATH, path, sizeof path);
        if (!path[0]) lstrcpy(path, "??");
    } else path[0] = 0;
    /* beside the timer fix's check box: the helper's word when the fix is not as the box says, else nothing */
    b[0] = 0;
    if (helper) reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_TIMER, b, sizeof b);
    text(dlg, IDC_TIMERNOTE, b);
    /* beside the volume boost's list: what /V on the helper's command line sets instead, and the list is grey */
    b[0] = 0;
    if (helper) reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_BOOST, b, sizeof b);
    text(dlg, IDC_BOOSTNOTE, b);
    if (!IsWindowEnabled(GetDlgItem(dlg, IDC_BOOST)) != (b[0] != 0)) EnableWindow(GetDlgItem(dlg, IDC_BOOST), !b[0]);
    values(dlg);
    if (changed) reflow(dlg);
}

/* The helper reads the preset when it starts: start it anew, with the
 * command line Windows starts it with, and /RESTART to end the running one. */
static void restart(HWND dlg)
{
    char cmd[300];
    reg_get(HKLM, W98SB_REG_RUN, W98SB_REG_RUN_NAME, cmd, sizeof cmd - 10);
    if (cmd[0]) {
        lstrcat(cmd, " /RESTART");
        if (WinExec(cmd, SW_SHOWNORMAL) >= 32) return;
    }
    MessageBox(dlg, "The setting is saved. The helper W98SBH.EXE could not be started: it takes the setting "
               "when it starts next.", "W98SB", MB_OK | MB_ICONINFORMATION);
}

/* "Export log": W98SBH /EXPORT, from the folder this DLL is in, writes the
 * status and the log to the desktop and leaves what to tell the user in the
 * registry. A timer looks for it four times a second, for ten seconds. */
static void export_start(HWND dlg)
{
    char cmd[200];
    int n = GetModuleFileName(inst, cmd, sizeof cmd - 24);
    while (n > 0 && cmd[n - 1] != '\\') n--;
    lstrcpy(cmd + n, "W98SBH.EXE /EXPORT");
    reg_set(W98SB_REG_STATUS, W98SB_ST_EXPORT, "");
    if (WinExec(cmd, SW_SHOWNORMAL) < 32) {
        MessageBox(dlg, "The helper W98SBH.EXE, which writes the log, could not be started.", "W98SB", MB_OK | MB_ICONSTOP);
        return;
    }
    EnableWindow(GetDlgItem(dlg, IDC_EXPORT), FALSE);
    export_looks = 0;
    SetTimer(dlg, 2, 250, NULL);
}

static void export_look(HWND dlg)
{
    static char msg[W98SB_EXPORT_MAX];
    reg_get(HKLM, W98SB_REG_STATUS, W98SB_ST_EXPORT, msg, sizeof msg);
    if (!msg[0] && ++export_looks < 40) return;
    KillTimer(dlg, 2);
    EnableWindow(GetDlgItem(dlg, IDC_EXPORT), TRUE);
    if (msg[0]) MessageBox(dlg, msg, "W98SB", MB_OK | MB_ICONINFORMATION);
    else MessageBox(dlg, "The log was not written within ten seconds.", "W98SB", MB_OK | MB_ICONSTOP);
}

BOOL CALLBACK __loadds PageProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        saved = preset_get();
        saved_compat = compat_get();
        CheckRadioButton(dlg, IDC_PRESET1, IDC_PRESET1 + W98SB_PRESETS - 1, IDC_PRESET1 + saved - 1);
        CheckDlgButton(dlg, IDC_COMPAT, saved_compat);
        saved_timer = timer_get();
        CheckDlgButton(dlg, IDC_TIMER, saved_timer);
        saved_winfm = winfm_get();
        CheckDlgButton(dlg, IDC_WINFM, saved_winfm);
        saved_boost = boost_get();
        {
            char t[12];
            int i;
            SendDlgItemMessage(dlg, IDC_BOOST, CB_ADDSTRING, 0, (LPARAM)(LPCSTR)"Off");
            for (i = 1; i < W98SB_BOOSTS; i++) {
                wsprintf(t, "+%d dB", boosts[i]);
                SendDlgItemMessage(dlg, IDC_BOOST, CB_ADDSTRING, 0, (LPARAM)(LPCSTR)t);
            }
            SendDlgItemMessage(dlg, IDC_BOOST, CB_SETCURSEL, (WPARAM)saved_boost, 0);
        }
        status(dlg);
        SetTimer(dlg, 1, 1000, NULL);
        return TRUE;
    case WM_CTLCOLOR:
    case WM_CTLCOLORSTATIC:     /* a static of a 16-bit dialog does not grey by being disabled: its colour is set here */
        if ((HWND)LOWORD(lp) != GetDlgItem(dlg, IDC_VALUES) || !grey) return FALSE;
        if (!face) face = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
        SetTextColor((HDC)wp, GetSysColor(COLOR_GRAYTEXT));
        SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
        return (BOOL)face;
    case WM_TIMER:
        if (wp == 2) export_look(dlg);
        else status(dlg);
        return TRUE;
    case WM_COMMAND:
        if (wp == IDC_EXPORT) export_start(dlg);
        else if (wp == IDC_BOOST) {         /* the list tells of more than a choice */
            if (HIWORD(lp) == CBN_SELCHANGE && boost_chosen(dlg) != saved_boost)
                SendMessage(GetParent(dlg), PSM_CHANGED, (WPARAM)dlg, 0);
        } else if ((wp >= IDC_PRESET1 && wp < IDC_PRESET1 + W98SB_PRESETS) || wp == IDC_COMPAT || wp == IDC_TIMER ||
                 wp == IDC_WINFM) {
            values(dlg);
            if (chosen(dlg) != saved || (int)IsDlgButtonChecked(dlg, IDC_COMPAT) != saved_compat ||
                (int)IsDlgButtonChecked(dlg, IDC_TIMER) != saved_timer ||
                (int)IsDlgButtonChecked(dlg, IDC_WINFM) != saved_winfm)
                SendMessage(GetParent(dlg), PSM_CHANGED, (WPARAM)dlg, 0);
        }
        return TRUE;
    case WM_NOTIFY:
        if (((NMHDR FAR *)lp)->code == PSN_APPLY) {
            int p = chosen(dlg), c = IsDlgButtonChecked(dlg, IDC_COMPAT) != 0, t = IsDlgButtonChecked(dlg, IDC_TIMER) != 0;
            int w = IsDlgButtonChecked(dlg, IDC_WINFM) != 0, v = boost_chosen(dlg);
            if (p != saved || c != saved_compat || t != saved_timer || w != saved_winfm || v != saved_boost) {
                if (digit_set(W98SB_REG_PRESET, p) && digit_set(W98SB_REG_COMPAT, c) && digit_set(W98SB_REG_TIMERFIX, t) &&
                    digit_set(W98SB_REG_WINFM, w) && boost_set(v)) {
                    saved_winfm = w;
                    saved_boost = v;
                    saved = p;
                    saved_compat = c;
                    saved_timer = t;
                    restart(dlg);
                } else MessageBox(dlg, "The settings could not be written to the registry.", "W98SB", MB_OK | MB_ICONSTOP);
            }
            SetWindowLong(dlg, DWL_MSGRESULT, 0);
            return TRUE;
        }
        return FALSE;
    case WM_DESTROY:
        KillTimer(dlg, 1);
        KillTimer(dlg, 2);
        if (face) { DeleteObject(face); face = 0; }
        grey = 0;
        return TRUE;
    }
    return FALSE;
}

/* Device Manager calls this before it shows the entry's properties. The
 * first argument is setupx's description of the device: this DLL is named
 * by one entry only and does not look at it. */
BOOL CALLBACK __loadds EnumPropPages(void FAR *device, LPFNADDPROPSHEETPAGE add, LPARAM lp)
{
    PROPSHEETPAGE p;
    HPROPSHEETPAGE h;
    (void)device;
    memset(&p, 0, sizeof p);
    p.dwSize = sizeof p;
    p.hInstance = inst;
    p.pszTemplate = MAKEINTRESOURCE(IDD_PAGE);
    p.pfnDlgProc = (DLGPROC)PageProc;
    h = CreatePropertySheetPage(&p);
    if (h) add(h, lp);          /* a page that is not taken stays COMMCTRL's: the sheet is shown without it */
    return TRUE;
}

int CALLBACK LibMain(HINSTANCE h, WORD ds, WORD heap, LPSTR cmd)
{
    (void)ds; (void)heap; (void)cmd;
    inst = h;
    return 1;
}
