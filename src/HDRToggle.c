// HDR Toggle (version native C) - un clic sur l'icône active / désactive le HDR.
// Conçu pour être le plus léger et discret possible :
//  - Win32 pur, aucun runtime .NET, un seul thread ;
//  - pas de sondage permanent : l'état est relu quand Windows signale un changement d'affichage ;
//  - la mémoire inutilisée est rendue à Windows après chaque action.
// Compilation : build.cmd (Zig : zig cc).
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include "HDRToggle.h"

#define REG_KEY L"Software\\HDRToggle"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_NAME L"HDRToggle"
#define MAXMON 16

// Types de requêtes DisplayConfig (certains absents des en-têtes : Windows 11 24H2+)
#define GET_TARGET_NAME 2
#define GET_ADVANCED_COLOR_INFO 9
#define SET_ADVANCED_COLOR_STATE 10
#define GET_ADVANCED_COLOR_INFO_2 15
#define SET_HDR_STATE 16

#define WM_TRAY (WM_APP + 1)
#define TIMER_REFRESH 1
enum { CMD_TOGGLE = 1, CMD_SETTINGS, CMD_STARTUP, CMD_QUIT, CMD_MON = 100, CMD_PICK = 200 };

typedef struct {
    LUID adapter; UINT32 target;
    WCHAR name[64]; WCHAR path[128];
    BOOL supported, enabled, newApi, included;
} Mon;

static Mon mons[MAXMON];
static int nmon;
static HWND hwnd;
static UINT taskbarCreated;
static HICON icons[3];
static int shownState = -2;

// ---------------- Réglages (registre) ----------------
static void ReadExcluded(WCHAR *buf, DWORD cch)
{
    DWORD cb = cch * sizeof(WCHAR);
    buf[0] = buf[1] = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"Excluded", RRF_RT_REG_MULTI_SZ, NULL, buf, &cb) != ERROR_SUCCESS) buf[0] = buf[1] = 0;
}

static BOOL InMulti(const WCHAR *multi, const WCHAR *id)
{
    for (const WCHAR *p = multi; *p; p += lstrlenW(p) + 1)
        if (lstrcmpiW(p, id) == 0) return TRUE;
    return FALSE;
}

static void SetExcluded(const WCHAR *id, BOOL excluded)
{
    static WCHAR cur[4096], out[4200];
    ReadExcluded(cur, 4096);
    WCHAR *o = out;
    for (const WCHAR *p = cur; *p; p += lstrlenW(p) + 1)
        if (lstrcmpiW(p, id) != 0 && o - out + lstrlenW(p) + 2 < 4096) { lstrcpyW(o, p); o += lstrlenW(p) + 1; }
    if (excluded) { lstrcpyW(o, id); o += lstrlenW(id) + 1; }
    *o++ = 0;
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(k, L"Excluded", 0, REG_MULTI_SZ, (const BYTE *)out, (DWORD)((o - out) * sizeof(WCHAR)));
        RegCloseKey(k);
    }
}

static BOOL StartupEnabled(void)
{
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_NAME, RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void SetStartup(BOOL on)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    if (on)
    {
        WCHAR path[MAX_PATH + 2], v[MAX_PATH + 4];
        GetModuleFileNameW(NULL, path, MAX_PATH);
        wsprintfW(v, L"\"%s\"", path);
        RegSetValueExW(k, RUN_NAME, 0, REG_SZ, (const BYTE *)v, (DWORD)((lstrlenW(v) + 1) * sizeof(WCHAR)));
    }
    else RegDeleteValueW(k, RUN_NAME);
    RegCloseKey(k);
}

// ---------------- HDR (API DisplayConfig) ----------------
static void Header(BYTE *p, int type, int size, const Mon *m)
{
    ZeroMemory(p, size);
    DISPLAYCONFIG_DEVICE_INFO_HEADER *h = (DISPLAYCONFIG_DEVICE_INFO_HEADER *)p;
    h->type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)type;
    h->size = size;
    h->adapterId = m->adapter;
    h->id = m->target;
}

static void ReadState(Mon *m)
{
    BYTE p[64];
    Header(p, GET_ADVANCED_COLOR_INFO_2, 36, m);
    if (DisplayConfigGetDeviceInfo((DISPLAYCONFIG_DEVICE_INFO_HEADER *)p) == ERROR_SUCCESS)
    {
        UINT32 v = *(UINT32 *)(p + 20);
        m->newApi = TRUE;
        m->supported = (v >> 4) & 1;
        m->enabled = (v >> 5) & 1;
        return;
    }
    m->newApi = FALSE;
    Header(p, GET_ADVANCED_COLOR_INFO, 32, m);
    if (DisplayConfigGetDeviceInfo((DISPLAYCONFIG_DEVICE_INFO_HEADER *)p) == ERROR_SUCCESS)
    {
        UINT32 v = *(UINT32 *)(p + 20);
        m->supported = v & 1;
        m->enabled = (v >> 1) & 1;
    }
    else m->supported = m->enabled = FALSE;
}

static void LoadMonitors(void)
{
    static DISPLAYCONFIG_PATH_INFO paths[64];
    static DISPLAYCONFIG_MODE_INFO modes[128];
    static WCHAR excl[4096];
    UINT32 np = 64, nm = 128;
    nmon = 0;
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths, &nm, modes, NULL) != ERROR_SUCCESS) return;
    ReadExcluded(excl, 4096);
    for (UINT32 i = 0; i < np && nmon < MAXMON; i++)
    {
        Mon *m = &mons[nmon];
        m->adapter = paths[i].targetInfo.adapterId;
        m->target = paths[i].targetInfo.id;
        BOOL dup = FALSE;
        for (int j = 0; j < nmon; j++)
            if (mons[j].adapter.LowPart == m->adapter.LowPart && mons[j].adapter.HighPart == m->adapter.HighPart && mons[j].target == m->target) dup = TRUE;
        if (dup) continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        Header((BYTE *)&tn, GET_TARGET_NAME, sizeof tn, m);
        m->name[0] = m->path[0] = 0;
        if (DisplayConfigGetDeviceInfo(&tn.header) == ERROR_SUCCESS)
        {
            lstrcpynW(m->name, tn.monitorFriendlyDeviceName, 64);
            lstrcpynW(m->path, tn.monitorDevicePath, 128);
        }
        if (!m->name[0]) wsprintfW(m->name, L"Écran %d", nmon + 1);
        if (!m->path[0]) lstrcpyW(m->path, m->name);
        m->included = !InMulti(excl, m->path);
        ReadState(m);
        nmon++;
    }
}

static BOOL SendState(int type, const Mon *m, BOOL on)
{
    BYTE p[32];
    Header(p, type, 24, m);
    *(UINT32 *)(p + 20) = on ? 1 : 0;
    return DisplayConfigSetDeviceInfo((DISPLAYCONFIG_DEVICE_INFO_HEADER *)p) == ERROR_SUCCESS;
}

static BOOL SetHdr(const Mon *m, BOOL on)
{
    if (m->newApi && SendState(SET_HDR_STATE, m, on)) return TRUE;
    return SendState(SET_ADVANCED_COLOR_STATE, m, on);
}

// -1 = aucun écran HDR piloté, 0 = HDR éteint, 1 = HDR allumé (sur au moins un écran piloté)
static int GlobalState(void)
{
    BOOL any = FALSE, on = FALSE;
    for (int i = 0; i < nmon; i++)
        if (mons[i].supported && mons[i].included) { any = TRUE; if (mons[i].enabled) on = TRUE; }
    return !any ? -1 : on ? 1 : 0;
}

// ---------------- Icône de notification ----------------
static void Trim(void) { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }

static HICON GetIcon(int state)
{
    int i = state + 1;
    if (!icons[i])
    {
        int cx = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
        icons[i] = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(ICO_NA + i), IMAGE_ICON, cx, cx, 0);
    }
    return icons[i];
}

static void InitNid(NOTIFYICONDATAW *n, UINT flags)
{
    ZeroMemory(n, sizeof *n);
    n->cbSize = sizeof *n;
    n->hWnd = hwnd;
    n->uID = 1;
    n->uFlags = flags;
}

static void UpdateIcon(BOOL add)
{
    int st = GlobalState();
    if (!add && st == shownState) return; // rien n'a changé : aucun appel au shell
    NOTIFYICONDATAW n;
    InitNid(&n, NIF_ICON | NIF_TIP | (add ? NIF_MESSAGE : 0));
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = GetIcon(st);
    lstrcpyW(n.szTip, st == 1 ? L"HDR : activé (clic pour désactiver)"
                    : st == 0 ? L"HDR : désactivé (clic pour activer)"
                              : L"HDR : aucun écran compatible piloté");
    Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &n);
    shownState = st;
}

static void Refresh(void) { LoadMonitors(); UpdateIcon(FALSE); }

static void Balloon(const WCHAR *text)
{
    NOTIFYICONDATAW n;
    InitNid(&n, NIF_INFO);
    lstrcpyW(n.szInfoTitle, L"HDR Toggle");
    lstrcpynW(n.szInfo, text, 256);
    n.dwInfoFlags = NIIF_WARNING | NIIF_NOSOUND;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

static BOOL ToggleAll(void)
{
    LoadMonitors();
    int st = GlobalState();
    if (st == -1) return FALSE;
    BOOL target = st == 0, ok = TRUE;
    for (int i = 0; i < nmon; i++)
        if (mons[i].supported && mons[i].included && mons[i].enabled != target) ok &= SetHdr(&mons[i], target);
    return ok;
}

static void Toggle(void)
{
    LoadMonitors();
    if (GlobalState() == -1) Balloon(L"Aucun écran compatible HDR n'est piloté par le clic (clic droit → Écrans pilotés par le clic).");
    else if (!ToggleAll()) Balloon(L"Windows a refusé de changer l'état HDR d'un écran.");
    Refresh();
}

static void ShowMenu(void)
{
    LoadMonitors();
    int st = GlobalState();
    WCHAR t[160];
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (st == -1 ? MF_GRAYED : 0), CMD_TOGGLE, st == 1 ? L"Désactiver le HDR" : L"Activer le HDR");
    SetMenuDefaultItem(m, CMD_TOGGLE, FALSE);
    if (nmon > 0)
    {
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        HMENU pick = CreatePopupMenu();
        int picks = 0;
        for (int i = 0; i < nmon; i++)
        {
            if (mons[i].supported) lstrcpyW(t, mons[i].name);
            else wsprintfW(t, L"%s  (HDR non pris en charge)", mons[i].name);
            AppendMenuW(m, MF_STRING | (mons[i].enabled ? MF_CHECKED : 0) | (mons[i].supported ? 0 : MF_GRAYED), CMD_MON + i, t);
            if (mons[i].supported) { AppendMenuW(pick, MF_STRING | (mons[i].included ? MF_CHECKED : 0), CMD_PICK + i, mons[i].name); picks++; }
        }
        if (picks) AppendMenuW(m, MF_POPUP, (UINT_PTR)pick, L"Écrans pilotés par le clic");
        else DestroyMenu(pick);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_SETTINGS, L"Paramètres d'affichage Windows…");
    AppendMenuW(m, MF_STRING | (StartupEnabled() ? MF_CHECKED : 0), CMD_STARTUP, L"Lancer au démarrage de Windows");
    AppendMenuW(m, MF_STRING, CMD_QUIT, L"Quitter");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);

    if (cmd == CMD_TOGGLE) { Toggle(); return; }
    if (cmd == CMD_SETTINGS) ShellExecuteW(NULL, L"open", L"ms-settings:display", NULL, NULL, SW_SHOWNORMAL);
    else if (cmd == CMD_STARTUP) SetStartup(!StartupEnabled());
    else if (cmd == CMD_QUIT) { DestroyWindow(hwnd); return; }
    else if (cmd >= CMD_PICK && cmd - CMD_PICK < nmon) { SetExcluded(mons[cmd - CMD_PICK].path, mons[cmd - CMD_PICK].included); shownState = -2; }
    else if (cmd >= CMD_MON && cmd - CMD_MON < nmon)
    {
        Mon *mo = &mons[cmd - CMD_MON];
        if (!SetHdr(mo, !mo->enabled)) { wsprintfW(t, L"Impossible de changer le HDR de %s.", mo->name); Balloon(t); }
    }
    Refresh();
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP) { Toggle(); Trim(); }
        else if (LOWORD(lp) == WM_RBUTTONUP) { ShowMenu(); Trim(); }
        return 0;
    // Changement d'affichage fait ailleurs (Paramètres, Win+Alt+B, écran branché...) :
    // on relit l'état un peu plus tard, une seule fois pour une rafale de messages
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
    case WM_DEVICECHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        SetTimer(h, TIMER_REFRESH, 400, NULL);
        break;
    case WM_TIMER:
        KillTimer(h, TIMER_REFRESH);
        Refresh();
        Trim();
        return 0;
    case WM_DESTROY:
    {
        NOTIFYICONDATAW n;
        InitNid(&n, 0);
        Shell_NotifyIconW(NIM_DELETE, &n);
        PostQuitMessage(0);
        return 0;
    }
    }
    if (msg == taskbarCreated && msg != 0)
    {
        for (int i = 0; i < 3; i++) if (icons[i]) { DestroyIcon(icons[i]); icons[i] = NULL; }
        LoadMonitors();
        UpdateIcon(TRUE);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ---------------- Ligne de commande : --status / --toggle ----------------
static void Print(const WCHAR *s)
{
    HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!o || o == INVALID_HANDLE_VALUE) { AttachConsole(ATTACH_PARENT_PROCESS); o = GetStdHandle(STD_OUTPUT_HANDLE); }
    if (!o || o == INVALID_HANDLE_VALUE) return;
    DWORD w;
    if (GetFileType(o) == FILE_TYPE_CHAR) { WriteConsoleW(o, s, lstrlenW(s), &w, NULL); return; }
    char buf[2048];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, sizeof buf, NULL, NULL);
    if (n > 1) WriteFile(o, buf, n - 1, &w, NULL);
}

static BOOL HasArg(const WCHAR *a)
{
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    BOOL r = FALSE;
    for (int i = 1; argv && i < argc; i++) if (lstrcmpiW(argv[i], a) == 0) r = TRUE;
    LocalFree(argv);
    return r;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)cmd; (void)show;
    if (HasArg(L"--status") || HasArg(L"--toggle"))
    {
        WCHAR line[512];
        if (HasArg(L"--toggle")) Print(ToggleAll() ? L"OK\n" : L"ECHEC ou aucun ecran HDR pilote\n");
        LoadMonitors();
        if (nmon == 0) Print(L"Aucun ecran actif\n");
        for (int i = 0; i < nmon; i++)
        {
            wsprintfW(line, L"%s | supporte=%d | active=%d | api24H2=%d | pilote_par_clic=%d | id=%s\n",
                      mons[i].name, mons[i].supported, mons[i].enabled, mons[i].newApi, mons[i].included, mons[i].path);
            Print(line);
        }
        return 0;
    }

    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\HDRToggle_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"HDRToggleWnd";
    RegisterClassExW(&wc);
    // Fenêtre invisible de premier niveau (pas « message-only ») : elle reçoit les messages diffusés
    // (WM_DISPLAYCHANGE, WM_SETTINGCHANGE, TaskbarCreated...)
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"HDR Toggle", 0, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    LoadMonitors();
    UpdateIcon(TRUE);
    Trim();

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    CloseHandle(mutex);
    return 0;
}
