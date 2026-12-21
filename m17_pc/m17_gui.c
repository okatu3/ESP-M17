/* m17_pc: a window for the M17 station of m17_engine.c.
 * Look: the dark theme of dstar_pc (a radio's display): a black panel at the top shows where we are linked in
 * green, under it two cards with the fields (where to / this station), the log in a black panel and the yellow PTT
 * key; at the right the station card, the meters with last heard, and the switch for recordings. F2 toggles PTT
 * like the button. Settings are kept in m17_pc.ini next to the program.
 * The reflector list is hosts\M17Hosts.txt, filtered as you type.
 * Mode "無線機": instead of a reflector, an FM radio on the sound card (4FSK made here, radio_win.c); its devices and
 * PTT are set in a small window and kept in the [radio] section of m17_pc.ini.
 * Mode "中継": the radio and the reflector at the same time; calls heard on the radio go to the reflector, and (only
 * if switched on in that window) calls from the reflector are transmitted by the radio. */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <setupapi.h>
#include <devpropdef.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "audio_win.h"
#include "license_check.h"
#include "m17_engine.h"
#include "m17_parrot.h"
#include "mic_win.h"
#include "radio_win.h"

enum {
    ID_FILTER = 100, ID_REFL, ID_HOST, ID_PORT, ID_MODULE, ID_CALL, ID_DEST, ID_MIC, ID_SPK, ID_SAVE, ID_CONNECT, ID_PTT,
    ID_STATUS, ID_RXINFO, ID_HEARD, ID_LOG, ID_PARROT, ID_ADD, ID_DEL, ID_MODE, ID_RADIOSET, ID_HINT, ID_NEURAL,
    ID_TIMER = 1, WM_LOGLINE = WM_APP + 1
};
#define ID_FIRST ID_FILTER

static HWND s_wnd, s_ctl[64];
static HFONT s_font, s_small, s_val, s_big, s_ptt, s_mono, s_hero;
static int s_dpi = 96;
static wchar_t s_ini[MAX_PATH], s_dir[MAX_PATH];
static bool s_connected, s_warned;
static int s_heard_shown = -1;
static char s_heard_top[40];

static int S(int v)
{
    return MulDiv(v, s_dpi, 96);
}

static HWND ctl(int id)
{
    return s_ctl[id - ID_FIRST];
}

/* ------------------------------------------------------------------ look: colours, drawing helpers */
/* A radio's display: neutral near-black surfaces, black panels with a thin rim for what the station shows
 * (reflector, log), phosphor green for live values, and one strong colour, the yellow PTT. */
#define C_BG        RGB(0x16, 0x18, 0x1d)
#define C_CARD      RGB(0x1e, 0x20, 0x26)
#define C_PANEL     RGB(0x05, 0x05, 0x06)
#define C_RIM       RGB(0x2c, 0x2f, 0x36)
#define C_FIELD     RGB(0x10, 0x11, 0x15)
#define C_FIELD_OFF RGB(0x19, 0x1b, 0x20)
#define C_TEXT      RGB(0xe4, 0xe6, 0xea)
#define C_LABEL     RGB(0x9a, 0x9e, 0xa8)
#define C_MUTED     RGB(0x6a, 0x6e, 0x78)
#define C_LINE      RGB(0x34, 0x37, 0x3e)
#define C_BTN       RGB(0x24, 0x26, 0x2c)
#define C_BTN_DOWN  RGB(0x32, 0x35, 0x3c)
#define C_BTN_RIM   RGB(0x38, 0x3b, 0x42)
#define C_BTN_TEXT  RGB(0xe4, 0xe6, 0xea)
#define C_GREEN     RGB(0x7d, 0xfc, 0x9a)
#define C_GREEN_DIM RGB(0x5f, 0xc9, 0x7e)
#define C_ON        C_GREEN
#define C_PTT       RGB(0xf2, 0xb7, 0x05)
#define C_PTT_DOWN  RGB(0xd9, 0xa4, 0x04)
#define C_PTT_EDGE  RGB(0xa4, 0x7a, 0x02)
#define C_PTT_TEXT  RGB(0x1a, 0x16, 0x08)
#define C_TX        RGB(0xe5, 0x48, 0x4d)
#define C_TX_EDGE   RGB(0x9c, 0x2a, 0x2e)
#define C_TX_TEXT   RGB(0x2c, 0x07, 0x08)
#define C_TX_LABEL  RGB(0xff, 0x8f, 0x8f)
#define C_RX        C_GREEN
#define C_RX_LABEL  C_GREEN

enum { K_BUTTON = 1, K_PTT, K_TOGGLE };   /* owner-drawn button kinds (property "kind") */

static COLORREF s_cur_bg = C_BG;          /* surface the controls being created sit on */
static HWND s_parent;                     /* window the controls being created go into */

static HBRUSH brush(COLORREF c)
{
    static COLORREF key[24];
    static HBRUSH b[24];
    static int n;
    for (int i = 0; i < n; ++i) {
        if (key[i] == c) {
            return b[i];
        }
    }
    if (n == 24) {
        return (HBRUSH)GetStockObject(BLACK_BRUSH);
    }
    key[n] = c;
    b[n] = CreateSolidBrush(c);
    return b[n++];
}

static void set_color(HWND h, const wchar_t *key, COLORREF c)
{
    SetPropW(h, key, (HANDLE)(INT_PTR)(c + 1));
}

static COLORREF get_color(HWND h, const wchar_t *key, COLORREF def)
{
    INT_PTR v = (INT_PTR)GetPropW(h, key);
    return v ? (COLORREF)(v - 1) : def;
}

/* GDI+ (flat API, loaded at run time) for smooth rounded shapes; plain GDI RoundRect if it is not there. */
static struct {
    bool ok;
    int(WINAPI *from_hdc)(HDC, void **);
    int(WINAPI *smoothing)(void *, int);
    int(WINAPI *pixel_offset)(void *, int);
    int(WINAPI *solid)(DWORD, void **);
    int(WINAPI *path)(int, void **);
    int(WINAPI *arc)(void *, float, float, float, float, float, float);
    int(WINAPI *close)(void *);
    int(WINAPI *fill)(void *, void *, void *);
    int(WINAPI *del_path)(void *);
    int(WINAPI *del_brush)(void *);
    int(WINAPI *del_graphics)(void *);
} gp;

static void gdiplus_init(void)
{
    HMODULE m = LoadLibraryW(L"gdiplus.dll");
    if (!m) {
        return;
    }
    struct { UINT32 version; void *debug; BOOL no_thread, no_codecs; } in = { 1, NULL, FALSE, FALSE };
    int(WINAPI *startup)(ULONG_PTR *, const void *, void *) = (void *)GetProcAddress(m, "GdiplusStartup");
    gp.from_hdc = (void *)GetProcAddress(m, "GdipCreateFromHDC");
    gp.smoothing = (void *)GetProcAddress(m, "GdipSetSmoothingMode");
    gp.pixel_offset = (void *)GetProcAddress(m, "GdipSetPixelOffsetMode");
    gp.solid = (void *)GetProcAddress(m, "GdipCreateSolidFill");
    gp.path = (void *)GetProcAddress(m, "GdipCreatePath");
    gp.arc = (void *)GetProcAddress(m, "GdipAddPathArc");
    gp.close = (void *)GetProcAddress(m, "GdipClosePathFigure");
    gp.fill = (void *)GetProcAddress(m, "GdipFillPath");
    gp.del_path = (void *)GetProcAddress(m, "GdipDeletePath");
    gp.del_brush = (void *)GetProcAddress(m, "GdipDeleteBrush");
    gp.del_graphics = (void *)GetProcAddress(m, "GdipDeleteGraphics");
    ULONG_PTR token;
    gp.ok = startup && gp.from_hdc && gp.smoothing && gp.pixel_offset && gp.solid && gp.path && gp.arc && gp.close &&
            gp.fill && gp.del_path && gp.del_brush && gp.del_graphics && startup(&token, &in, NULL) == 0;
}

/* A filled rectangle with round corners (radius in device pixels; half the height = a pill). */
static void fill_round(HDC dc, RECT r, int rad, COLORREF c)
{
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) {
        return;
    }
    if (rad * 2 > w) rad = w / 2;
    if (rad * 2 > h) rad = h / 2;
    if (gp.ok && rad > 0) {
        void *g = NULL, *b = NULL, *p = NULL;
        if (gp.from_hdc(dc, &g) == 0) {
            gp.smoothing(g, 4);              /* anti-alias */
            gp.pixel_offset(g, 4);           /* half: edges on pixel boundaries */
            gp.solid(0xFF000000u | ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) | GetBValue(c), &b);
            gp.path(0, &p);
            float x = (float)r.left, y = (float)r.top, d = (float)(rad * 2), fw = (float)w, fh = (float)h;
            gp.arc(p, x, y, d, d, 180.0f, 90.0f);
            gp.arc(p, x + fw - d, y, d, d, 270.0f, 90.0f);
            gp.arc(p, x + fw - d, y + fh - d, d, d, 0.0f, 90.0f);
            gp.arc(p, x, y + fh - d, d, d, 90.0f, 90.0f);
            gp.close(p);
            gp.fill(g, b, p);
            gp.del_path(p);
            gp.del_brush(b);
            gp.del_graphics(g);
            return;
        }
    }
    HGDIOBJ ob = SelectObject(dc, brush(c)), op = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, rad * 2, rad * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
}

static RECT rect_s(int x, int y, int w, int h)      /* logical (96 dpi) -> device */
{
    RECT r = { S(x), S(y), S(x + w), S(y + h) };
    return r;
}

static void text_at(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, const wchar_t *t, UINT fmt)
{
    RECT r = rect_s(x, y, w, h);
    SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t, -1, &r, fmt | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* Windows' own dark parts: title bar (DWM), and the dark themes of drop-down lists and scrollbars (uxtheme;
 * ordinals 133/135 are the documented-by-use AllowDarkModeForWindow / SetPreferredAppMode). All optional. */
static HRESULT(WINAPI *s_set_theme)(HWND, LPCWSTR, LPCWSTR);
static BOOL(WINAPI *s_allow_dark)(HWND, BOOL);

static void dark_init(void)
{
    HMODULE ux = LoadLibraryW(L"uxtheme.dll");
    if (!ux) {
        return;
    }
    int(WINAPI *app_mode)(int) = (void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    if (app_mode) {
        app_mode(2);                         /* force dark */
    }
    s_allow_dark = (void *)GetProcAddress(ux, MAKEINTRESOURCEA(133));
    s_set_theme = (void *)GetProcAddress(ux, "SetWindowTheme");
}

static void dark_control(HWND c, const wchar_t *theme)
{
    if (s_allow_dark) {
        s_allow_dark(c, TRUE);
    }
    if (s_set_theme) {
        s_set_theme(c, theme, NULL);
    }
}

static void dark_title(HWND h)
{
    HMODULE m = LoadLibraryW(L"dwmapi.dll");
    HRESULT(WINAPI *set)(HWND, DWORD, LPCVOID, DWORD) = m ? (void *)GetProcAddress(m, "DwmSetWindowAttribute") : NULL;
    if (!set) {
        return;
    }
    BOOL on = TRUE;
    if (set(h, 20, &on, sizeof(on)) != S_OK) {   /* DWMWA_USE_IMMERSIVE_DARK_MODE (19 before Windows 10 20H1) */
        set(h, 19, &on, sizeof(on));
    }
    COLORREF cap = C_BG, txt = C_LABEL;
    set(h, 35, &cap, sizeof(cap));               /* caption colour, Windows 11 */
    set(h, 36, &txt, sizeof(txt));
}

/* ------------------------------------------------------------------ controls */
static HWND add(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), s_parent,
                             (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)s_font, TRUE);
    set_color(c, L"bg", s_cur_bg);
    if (id >= ID_FIRST && id - ID_FIRST < 64) {
        s_ctl[id - ID_FIRST] = c;
    }
    return c;
}

static HWND label(const wchar_t *text, int x, int y, int w)
{
    HWND c = add(L"STATIC", text, SS_LEFT | SS_NOPREFIX, x, y + 7, w, 18, -1);
    set_color(c, L"fg", C_LABEL);
    return c;
}

static HWND note(const wchar_t *text, int x, int y, int w, int h, int id)    /* small muted text */
{
    HWND c = add(L"STATIC", text, SS_LEFT | SS_NOPREFIX, x, y, w, h, id);
    SendMessageW(c, WM_SETFONT, (WPARAM)s_small, TRUE);
    set_color(c, L"fg", C_MUTED);
    return c;
}

/* An input field: a borderless edit inside a rounded box the parent paints (property "field"). */
static HWND field(int id, int x, int y, int w, int maxlen, bool upper, bool right)
{
    HWND e = add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | (upper ? ES_UPPERCASE : 0) | (right ? ES_RIGHT : 0),
                 x + 9, y + 7, w - 18, 18, id);
    SendMessageW(e, EM_SETLIMITTEXT, maxlen, 0);
    SetPropW(e, L"field", (HANDLE)1);
    return e;
}

/* Drop-downs paint their face themselves (a rounded field and a chevron); the list uses Windows' dark theme. */
static LRESULT CALLBACK combo_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, brush(get_color(h, L"bg", C_BG)));
        bool en = IsWindowEnabled(h);
        fill_round(dc, rc, S(8), en ? C_FIELD : C_FIELD_OFF);
        int cx = rc.right - S(16), cy = (rc.top + rc.bottom) / 2;
        HPEN pen = CreatePen(PS_SOLID, S(2) > 1 ? S(2) - 1 : 1, en ? C_LABEL : C_MUTED);
        HGDIOBJ op = SelectObject(dc, pen);
        POINT v[3] = { { cx - S(4), cy - S(2) }, { cx, cy + S(2) }, { cx + S(4), cy - S(2) } };
        Polyline(dc, v, 3);
        SelectObject(dc, op);
        DeleteObject(pen);
        if ((GetWindowLongW(h, GWL_STYLE) & 3) == CBS_DROPDOWNLIST) {
            wchar_t t[300];
            GetWindowTextW(h, t, 300);
            if (!t[0] && GetPropW(h, L"ph")) {
                wcscpy(t, (const wchar_t *)GetPropW(h, L"ph"));   /* e.g. the fixed UR outside RS-MS3W mode */
            }
            RECT tr = rc;
            tr.left += S(10);
            tr.right -= S(30);
            SelectObject(dc, (HFONT)SendMessageW(h, WM_GETFONT, 0, 0));
            SetTextColor(dc, en ? C_TEXT : C_MUTED);
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, t, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        EndPaint(h, &ps);
        return 0;
    }
    LRESULT r = DefSubclassProc(h, msg, wp, lp);
    /* the control also draws its face directly on these; paint ours over it */
    if (msg == WM_ENABLE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == CB_SETCURSEL || msg == WM_KEYDOWN ||
        msg == WM_CHAR || msg == WM_MOUSEWHEEL || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED || msg == WM_SETTEXT) {
        InvalidateRect(h, NULL, FALSE);
    }
    return r;
}

static HWND combo(int id, int x, int y, int w, DWORD style)
{
    HWND c = add(L"COMBOBOX", L"", style | WS_TABSTOP | WS_VSCROLL, x, y, w, 260, id);
    dark_control(c, L"DarkMode_CFD");                       /* (first: a theme change resets the heights) */
    SendMessageW(c, CB_SETITEMHEIGHT, (WPARAM)-1, S(30));   /* face as tall as a field box (32) */
    SendMessageW(c, CB_SETITEMHEIGHT, 0, S(22));
    SetWindowSubclass(c, combo_proc, 1, 0);
    return c;
}

static HWND button(int id, const wchar_t *text, int kind, int x, int y, int w, int h)
{
    HWND b = add(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, x, y, w, h, id);
    SetPropW(b, L"kind", (HANDLE)(INT_PTR)kind);
    return b;
}

static HWND toggle(int id, const wchar_t *text, int x, int y, int w)
{
    return button(id, text, K_TOGGLE, x, y, w, 26);
}

static bool tg_get(HWND b)
{
    return GetPropW(b, L"on") != NULL;
}

static void tg_set(HWND b, bool on)
{
    if (on) {
        SetPropW(b, L"on", (HANDLE)1);
    } else {
        RemovePropW(b, L"on");
    }
    InvalidateRect(b, NULL, FALSE);
}

/* Owner-drawn buttons: pills (K_BUTTON), the PTT (yellow, red while sending) and toggle switches. */
static bool draw_item(const DRAWITEMSTRUCT *d)
{
    if (d->CtlType == ODT_LISTBOX) {           /* rows "name<tab>host<tab>protocols", the selection a soft band */
        if (d->itemID == (UINT)-1) {
            return true;
        }
        HDC dc = d->hDC;
        RECT r = d->rcItem;
        FillRect(dc, &r, brush(get_color(d->hwndItem, L"bg", C_CARD)));
        if (d->itemState & ODS_SELECTED) {
            RECT band = r;
            InflateRect(&band, -S(4), -S(1));
            fill_round(dc, band, S(7), C_BTN_DOWN);
        }
        wchar_t t[200];
        SendMessageW(d->hwndItem, LB_GETTEXT, d->itemID, (LPARAM)t);
        SelectObject(dc, (HFONT)SendMessageW(d->hwndItem, WM_GETFONT, 0, 0));
        SetBkMode(dc, TRANSPARENT);
        static const int COL_REFL[3] = { 14, 112, 330 }, COL_RPT[3] = { 14, 100, 396 };
        const int *COL = GetPropW(d->hwndItem, L"wide2") ? COL_RPT : COL_REFL;
        wchar_t *s = t;
        for (int c = 0; c < 3 && s; ++c) {
            wchar_t *tab = wcschr(s, L'\t');
            if (tab) {
                *tab = 0;
            }
            RECT cr = r;
            cr.left = r.left + S(COL[c]);
            SetTextColor(dc, c == 0 ? C_TEXT : C_LABEL);
            DrawTextW(dc, s, -1, &cr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            s = tab ? tab + 1 : NULL;
        }
        return true;
    }
    if (d->CtlType != ODT_BUTTON) {
        return false;
    }
    HWND b = d->hwndItem;
    int kind = (int)(INT_PTR)GetPropW(b, L"kind");
    RECT r = d->rcItem;
    HDC dc = d->hDC;
    FillRect(dc, &r, brush(get_color(b, L"bg", C_BG)));
    bool en = IsWindowEnabled(b), down = (d->itemState & ODS_SELECTED) != 0;
    bool focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    wchar_t t[120];
    GetWindowTextW(b, t, 120);
    SelectObject(dc, (HFONT)SendMessageW(b, WM_GETFONT, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    if (kind == K_TOGGLE) {
        bool on = tg_get(b);
        int th = S(18), tw = S(34), ty = (r.top + r.bottom - th) / 2;
        RECT track = { r.left, ty, r.left + tw, ty + th };
        fill_round(dc, track, th / 2, !en ? C_FIELD_OFF : (on ? C_ON : C_FIELD));
        int k = th - S(6), kx = on ? track.right - S(3) - k : track.left + S(3);
        RECT knob = { kx, ty + S(3), kx + k, ty + S(3) + k };
        fill_round(dc, knob, k / 2, !en ? C_MUTED : (on ? C_CARD : C_LABEL));
        RECT tr = r;
        tr.left += tw + S(10);
        SetTextColor(dc, en ? (focus ? C_ON : C_TEXT) : C_MUTED);
        DrawTextW(dc, t, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        return true;
    }
    if (kind == K_PTT) {                       /* a key: the pill stands on a darker edge and sinks when pressed */
        bool tx = GetPropW(b, L"tx") != NULL;
        COLORREF fill = !en ? C_BTN : (tx ? C_TX : (down ? C_PTT_DOWN : C_PTT));
        COLORREF edge = !en ? C_FIELD : (tx ? C_TX_EDGE : C_PTT_EDGE);
        int depth = S(6), sink = down && en ? S(3) : 0;
        RECT base = r, top = r;
        base.top += depth;
        top.top += sink;
        top.bottom -= depth - sink;
        fill_round(dc, base, (base.bottom - base.top) / 2, edge);
        fill_round(dc, top, (top.bottom - top.top) / 2, fill);
        SetTextColor(dc, !en ? C_MUTED : (tx ? C_TX_TEXT : C_PTT_TEXT));
        DrawTextW(dc, t, -1, &top, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        return true;
    }
    RECT in = r;                               /* a flat key with a thin rim */
    InflateRect(&in, -1, -1);
    fill_round(dc, r, S(7), focus ? C_GREEN_DIM : C_BTN_RIM);
    fill_round(dc, in, S(6), down ? C_BTN_DOWN : C_BTN);
    SetTextColor(dc, en ? C_BTN_TEXT : C_MUTED);
    DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    return true;
}

static COLORREF status_color(void);

/* Text colours and backgrounds of statics, edits and lists (they ask their parent with WM_CTLCOLOR*). */
static LRESULT ctl_color(UINT msg, HDC dc, HWND c)
{
    wchar_t cls[16];
    GetClassNameW(c, cls, 16);
    if (msg == WM_CTLCOLORLISTBOX) {
        COLORREF bg = get_color(c, L"bg", C_FIELD);
        if (!GetPropW(c, L"bg")) {
            bg = C_FIELD;                        /* a drop-down's list */
        }
        SetTextColor(dc, get_color(c, L"fg", C_TEXT));
        SetBkColor(dc, bg);
        return (LRESULT)brush(bg);
    }
    if (!_wcsicmp(cls, L"Edit")) {
        HWND owner = GetPropW(c, L"field") ? c : GetParent(c);   /* the edit inside a COM drop-down */
        bool en = IsWindowEnabled(owner);
        COLORREF bg = en ? C_FIELD : C_FIELD_OFF;
        if (GetPropW(c, L"panel")) {             /* the log: read-only text on the black panel */
            SetTextColor(dc, get_color(c, L"fg", C_LABEL));
            SetBkColor(dc, C_PANEL);
            return (LRESULT)brush(C_PANEL);
        }
        SetTextColor(dc, en ? C_TEXT : C_MUTED);
        SetBkColor(dc, bg);
        return (LRESULT)brush(bg);
    }
    COLORREF bg = get_color(c, L"bg", C_BG), fg = get_color(c, L"fg", C_TEXT);
    if (s_wnd && c == ctl(ID_STATUS)) {
        fg = status_color();
    }
    SetTextColor(dc, IsWindowEnabled(c) ? fg : C_MUTED);
    SetBkColor(dc, bg);
    return (LRESULT)brush(bg);
}

typedef struct {
    RECT cards[8];                           /* logical */
    const wchar_t *titles[8];
    int n;
    bool panel[8];                           /* a black panel with a rim instead of a card */
} card_set_t;

/* Background, cards and the rounded boxes behind the input fields of a window. */
static void paint_surface(HWND h, HDC dc, const card_set_t *cs)
{
    RECT rc;
    GetClientRect(h, &rc);
    FillRect(dc, &rc, brush(C_BG));
    for (int i = 0; cs && i < cs->n; ++i) {
        RECT r = rect_s(cs->cards[i].left, cs->cards[i].top, cs->cards[i].right - cs->cards[i].left,
                        cs->cards[i].bottom - cs->cards[i].top);
        if (cs->panel[i]) {
            RECT in = r;
            InflateRect(&in, -1, -1);
            fill_round(dc, r, S(12), C_RIM);
            fill_round(dc, in, S(11), C_PANEL);
        } else {
            fill_round(dc, r, S(12), C_CARD);
        }
        if (cs->titles[i]) {
            text_at(dc, s_small, C_LABEL, cs->cards[i].left + 16, cs->cards[i].top + 10,
                    cs->cards[i].right - cs->cards[i].left - 32, 18, cs->titles[i], 0);
        }
    }
    for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (!GetPropW(c, L"field") || !IsWindowVisible(c)) {
            continue;
        }
        RECT r;
        GetWindowRect(c, &r);
        MapWindowPoints(NULL, h, (POINT *)&r, 2);
        InflateRect(&r, S(9), S(7));
        fill_round(dc, r, S(8), IsWindowEnabled(c) ? C_FIELD : C_FIELD_OFF);
    }
}

/* WM_PAINT through a memory bitmap (no flicker); extra() draws the window's own parts. */
static void paint_buffered(HWND h, const card_set_t *cs, void (*extra)(HDC dc))
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);
    paint_surface(h, mem, cs);
    if (extra) {
        extra(mem);
    }
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

/* Messages every themed window handles the same way; true if handled (*res is the result). */
static bool theme_message(HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT *res)
{
    switch (msg) {
    case WM_ERASEBKGND:
        *res = 1;
        return true;
    case WM_DRAWITEM:
        *res = draw_item((const DRAWITEMSTRUCT *)lp);
        return true;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)lp)->itemHeight = S(28);
        *res = TRUE;
        return true;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        *res = ctl_color(msg, (HDC)wp, (HWND)lp);
        return true;
    case WM_COMMAND:
        if ((HIWORD(wp) == CBN_SELCHANGE || HIWORD(wp) == CBN_CLOSEUP) && lp) {
            InvalidateRect((HWND)lp, NULL, FALSE);   /* a drop-down's face after choosing */
        }
        if ((HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED) && lp &&
            (INT_PTR)GetPropW((HWND)lp, L"kind") == K_TOGGLE) {
            tg_set((HWND)lp, !tg_get((HWND)lp));
        }
        return false;                         /* the window still acts on the command */
    }
    return false;
}

static HWND make_window(const wchar_t *cls, WNDPROC proc, const wchar_t *title, DWORD style, int w, int h,
                        HWND owner, int x, int y)
{
    static wchar_t done[4][32];
    bool known = false;
    for (int i = 0; i < 4; ++i) {
        known = known || !wcscmp(done[i], cls);
    }
    if (!known) {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = brush(C_BG);
        wc.lpszClassName = cls;
        wc.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        for (int i = 0; i < 4; ++i) {
            if (!done[i][0]) {
                wcscpy(done[i], cls);
                break;
            }
        }
    }
    RECT r = { 0, 0, S(w), S(h) };
    AdjustWindowRect(&r, style, FALSE);
    HWND wnd = CreateWindowW(cls, title, style | WS_CLIPCHILDREN, x, y, r.right - r.left, r.bottom - r.top, owner, NULL,
                             GetModuleHandleW(NULL), NULL);
    dark_title(wnd);
    return wnd;
}

/* ---------------------------------------------------------------- reflector list
 * hosts\M17Hosts.txt (UTF-8): one reflector per line, "NAME HOST [PORT]  # comment"; the comment is shown in the
 * list. The add / delete buttons write the file (add: appended at the end; delete: that line removed). */
typedef struct {
    char name[64], host[128], desc[128];
    unsigned port;
} refl_t;
static refl_t *s_refl;
static int s_refl_n, s_refl_cap;
static int s_shown[4000];                   /* combo row -> s_refl index */
static int s_shown_n;

static int refl_cmp(const void *a, const void *b)
{
    return _stricmp(((const refl_t *)a)->name, ((const refl_t *)b)->name);
}

static void hosts_path(wchar_t *path)
{
    swprintf(path, MAX_PATH, L"%ls\\hosts\\M17Hosts.txt", s_dir);
}

/* splits "NAME HOST [PORT] # comment"; false for blank and comment-only lines */
static bool parse_host_line(const char *line, refl_t *r)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", line);
    buf[strcspn(buf, "\r\n")] = 0;
    char *hash = strchr(buf, '#');
    r->desc[0] = 0;
    if (hash) {
        *hash = 0;
        const char *d = hash + 1;
        while (*d == ' ' || *d == '\t') {
            ++d;
        }
        snprintf(r->desc, sizeof(r->desc), "%s", d);
    }
    unsigned port = 0;
    if (sscanf(buf, "%63s %127s %u", r->name, r->host, &port) < 2) {
        return false;
    }
    r->port = port ? port : M17_PORT;
    return true;
}

static void load_reflectors(void)
{
    s_refl_n = 0;
    wchar_t path[MAX_PATH];
    hosts_path(path);
    FILE *f = _wfopen(path, L"r");
    if (!f) {
        return;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        refl_t r;
        if (!parse_host_line(line, &r)) {
            continue;
        }
        if (s_refl_n == s_refl_cap) {
            s_refl_cap = s_refl_cap ? s_refl_cap * 2 : 256;
            s_refl = realloc(s_refl, (size_t)s_refl_cap * sizeof(refl_t));
        }
        s_refl[s_refl_n++] = r;
    }
    fclose(f);
    qsort(s_refl, (size_t)s_refl_n, sizeof(refl_t), refl_cmp);
}

static bool contains_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (!n) {
        return true;
    }
    for (; *hay; ++hay) {
        if (!_strnicmp(hay, needle, n)) {
            return true;
        }
    }
    return false;
}

static void fill_reflectors(void)
{
    const char *flt = "";                        /* (the filter field was taken out: every reflector is listed) */
    HWND cb = ctl(ID_REFL);
    SendMessageW(cb, WM_SETREDRAW, FALSE, 0);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    s_shown_n = 0;
    for (int i = 0; i < s_refl_n && s_shown_n < (int)(sizeof(s_shown) / sizeof(s_shown[0])); ++i) {
        const refl_t *r = &s_refl[i];
        if (!contains_ci(r->name, flt) && !contains_ci(r->host, flt) && !contains_ci(r->desc, flt)) {
            continue;
        }
        char a[400];
        wchar_t w[400];
        snprintf(a, sizeof(a), "%s  %s  (%s:%u)", r->name, r->desc, r->host, r->port);
        MultiByteToWideChar(CP_UTF8, 0, a, -1, w, 400);
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        s_shown[s_shown_n++] = i;
    }
    SendMessageW(cb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(cb, NULL, TRUE);
}

static void pick_reflector(void)
{
    int row = (int)SendMessageW(ctl(ID_REFL), CB_GETCURSEL, 0, 0);
    if (row < 0 || row >= s_shown_n) {
        return;
    }
    const refl_t *r = &s_refl[s_shown[row]];
    SetWindowTextA(ctl(ID_HOST), r->host);
    char port[12];
    snprintf(port, sizeof(port), "%u", r->port);
    SetWindowTextA(ctl(ID_PORT), port);
}

static void select_reflector(const char *name)    /* show the list unfiltered and select NAME */
{
    fill_reflectors();
    for (int i = 0; i < s_shown_n; ++i) {
        if (!_stricmp(s_refl[s_shown[i]].name, name)) {
            SendMessageW(ctl(ID_REFL), CB_SETCURSEL, (WPARAM)i, 0);
            return;
        }
    }
}

/* rewrites hosts\M17Hosts.txt without the lines whose NAME is `name` (comments and order kept); appends `add` */
static bool rewrite_hosts(const char *name, const char *add)
{
    wchar_t path[MAX_PATH], tmp[MAX_PATH];
    hosts_path(path);
    swprintf(tmp, MAX_PATH, L"%ls.new", path);
    wchar_t dir[MAX_PATH];
    swprintf(dir, MAX_PATH, L"%ls\\hosts", s_dir);
    CreateDirectoryW(dir, NULL);
    FILE *in = _wfopen(path, L"rb");
    FILE *out = _wfopen(tmp, L"wb");
    if (!out) {
        if (in) {
            fclose(in);
        }
        return false;
    }
    char line[512];
    bool ends_nl = true;
    while (in && fgets(line, sizeof(line), in)) {
        refl_t r;
        if (name && parse_host_line(line, &r) && !_stricmp(r.name, name)) {
            continue;
        }
        fputs(line, out);
        size_t n = strlen(line);
        ends_nl = n && line[n - 1] == '\n';
    }
    if (in) {
        fclose(in);
    }
    if (add) {
        if (!ends_nl) {
            fputs("\n", out);
        }
        fputs(add, out);
        fputs("\n", out);
    }
    bool ok = fclose(out) == 0;
    return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

/* ---------------------------------------------------------------- settings */
static void ini_get(const wchar_t *key, const wchar_t *def, int id)
{
    wchar_t v[256];
    GetPrivateProfileStringW(L"m17_pc", key, def, v, 256, s_ini);
    SetWindowTextW(ctl(id), v);
}

static void ini_put(const wchar_t *key, int id)
{
    wchar_t v[256];
    GetWindowTextW(ctl(id), v, 256);
    WritePrivateProfileStringW(L"m17_pc", key, v, s_ini);
}

static int mode_sel(void)                         /* 0 reflector, 1 radio, 2 relay */
{
    return (int)SendMessageW(ctl(ID_MODE), CB_GETCURSEL, 0, 0);
}

static bool radio_mode(void)                       /* the sound card is used (radio or relay) */
{
    return mode_sel() >= 1;
}

/* ---- sound devices are kept by name: Windows numbers them anew when a USB device is plugged in or out.
 * The number is kept too, for settings written before 2026-12-12. */
typedef enum { DEV_MIC, DEV_SPK, DEV_RADIO_IN, DEV_RADIO_OUT } dev_kind_t;
#define DEV_MISSING (-3)

static bool dev_name(dev_kind_t k, int i, wchar_t *out, int n)
{
    char a[128];
    bool ok = k == DEV_MIC ? i < mic_device_count() && mic_device_name(i, a, sizeof(a))
            : k == DEV_SPK ? audio_device_name(i, a, sizeof(a))
            : k == DEV_RADIO_IN ? i < radio_in_count() && radio_in_name(i, a, sizeof(a))
                                : i < radio_out_count() && radio_out_name(i, a, sizeof(a));
    return ok && MultiByteToWideChar(CP_ACP, 0, a, -1, out, n) > 0;
}

/* "Speakers (3- USB Audio CODEC" -> without the "3- ", which Windows changes with the USB socket */
static void dev_plain(const wchar_t *in, wchar_t *out)
{
    const wchar_t *p = wcschr(in, L'('), *q = p ? p + 1 : NULL;
    while (q && *q >= L'0' && *q <= L'9') {
        ++q;
    }
    if (q && q > p + 1 && q[0] == L'-' && q[1] == L' ') {
        swprintf(out, 128, L"%.*ls%ls", (int)(p + 1 - in), in, q + 2);
    } else {
        swprintf(out, 128, L"%ls", in);
    }
}

static int dev_find(dev_kind_t k, const wchar_t *name)
{
    wchar_t w[128], a[128], b[128];
    for (int i = 0; dev_name(k, i, w, 128); ++i) {
        if (!wcscmp(w, name)) {
            return i;
        }
    }
    dev_plain(name, a);
    for (int i = 0; dev_name(k, i, w, 128); ++i) {
        dev_plain(w, b);
        size_t la = wcslen(a), lb = wcslen(b), m = la < lb ? la : lb;    /* names are cut at 31 characters */
        if (m >= 12 && !wcsncmp(a, b, m)) {
            return i;
        }
    }
    return DEV_MISSING;
}

static int dev_get(const wchar_t *sec, const wchar_t *key, dev_kind_t k)
{
    wchar_t nk[24], name[128];
    swprintf(nk, 24, L"%ls_name", key);
    GetPrivateProfileStringW(sec, nk, L"", name, 128, s_ini);
    return name[0] ? dev_find(k, name) : (int)GetPrivateProfileIntW(sec, key, -1, s_ini);
}

static void dev_put(const wchar_t *sec, const wchar_t *key, dev_kind_t k, int dev)
{
    wchar_t nk[24], name[128], v[16];
    swprintf(nk, 24, L"%ls_name", key);
    if (dev < 0 || !dev_name(k, dev, name, 128)) {
        name[0] = 0;
    }
    swprintf(v, 16, L"%d", dev);
    WritePrivateProfileStringW(sec, key, v, s_ini);
    WritePrivateProfileStringW(sec, nk, name[0] ? name : NULL, s_ini);
}

/* the microphone or the speaker of the main window: 0 = Windows' default, then the devices */
static void dev_list(int id, dev_kind_t k, int cur)
{
    HWND cb = ctl(id);
    wchar_t w[128];
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Windows の既定");
    int n = 0;
    while (dev_name(k, n, w, 128)) {
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        ++n;
    }
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)(cur >= 0 && cur < n ? cur + 1 : 0), 0);
}

static void load_settings(void)
{
    ini_get(L"host", L"", ID_HOST);
    ini_get(L"port", L"17000", ID_PORT);
    ini_get(L"callsign", L"", ID_CALL);
    ini_get(L"dest", L"@ALL", ID_DEST);
    int mod = GetPrivateProfileIntW(L"m17_pc", L"module", 0, s_ini);
    SendMessageW(ctl(ID_MODULE), CB_SETCURSEL, (WPARAM)(mod >= 0 && mod < 26 ? mod : 0), 0);
    dev_list(ID_MIC, DEV_MIC, dev_get(L"m17_pc", L"mic", DEV_MIC));
    dev_list(ID_SPK, DEV_SPK, dev_get(L"m17_pc", L"spk", DEV_SPK));
    tg_set(ctl(ID_SAVE), GetPrivateProfileIntW(L"m17_pc", L"save_rx", 0, s_ini) != 0);
    tg_set(ctl(ID_NEURAL), me_neural_available() && GetPrivateProfileIntW(L"m17_pc", L"neural_rx", 1, s_ini) != 0);
    int md = GetPrivateProfileIntW(L"m17_pc", L"mode", 0, s_ini);
    SendMessageW(ctl(ID_MODE), CB_SETCURSEL, (WPARAM)(md >= 0 && md <= 2 ? md : 0), 0);
}

static void save_settings(void)
{
    ini_put(L"host", ID_HOST);
    ini_put(L"port", ID_PORT);
    ini_put(L"callsign", ID_CALL);
    ini_put(L"dest", ID_DEST);
    wchar_t v[16];
    swprintf(v, 16, L"%d", (int)SendMessageW(ctl(ID_MODULE), CB_GETCURSEL, 0, 0));
    WritePrivateProfileStringW(L"m17_pc", L"module", v, s_ini);
    dev_put(L"m17_pc", L"mic", DEV_MIC, (int)SendMessageW(ctl(ID_MIC), CB_GETCURSEL, 0, 0) - 1);
    dev_put(L"m17_pc", L"spk", DEV_SPK, (int)SendMessageW(ctl(ID_SPK), CB_GETCURSEL, 0, 0) - 1);
    WritePrivateProfileStringW(L"m17_pc", L"save_rx",
                               tg_get(ctl(ID_SAVE)) ? L"1" : L"0", s_ini);
    if (me_neural_available()) {
        WritePrivateProfileStringW(L"m17_pc", L"neural_rx", tg_get(ctl(ID_NEURAL)) ? L"1" : L"0", s_ini);
    }
    wchar_t ms[4];
    swprintf(ms, 4, L"%d", mode_sel());
    WritePrivateProfileStringW(L"m17_pc", L"mode", ms, s_ini);
}

static void get_a(int id, char *out, int size)
{
    wchar_t w[256];
    GetWindowTextW(ctl(id), w, 256);
    WideCharToMultiByte(CP_ACP, 0, w, -1, out, size, NULL, NULL);
    char *s = out;                               /* trim */
    while (*s == ' ') {
        ++s;
    }
    memmove(out, s, strlen(s) + 1);
    size_t n = strlen(out);
    while (n && out[n - 1] == ' ') {
        out[--n] = 0;
    }
}

/* ---------------------------------------------------------------- log */
/* every log line also goes to m17_pc_log_YYYYMMDD.txt next to the program (UTF-8): the window keeps only the last
 * part, and on 2026-11-19 a two-radio QSO could not be analysed afterwards because its log was only on screen */
static void log_file(const wchar_t *w)
{
    static FILE *f;
    static int day;
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (!f || day != st.wDay) {
        if (f) {
            fclose(f);
        }
        wchar_t p[MAX_PATH];
        swprintf(p, MAX_PATH, L"%ls\\m17_pc_log_%04u%02u%02u.txt", s_dir, st.wYear, st.wMonth, st.wDay);
        f = _wfopen(p, L"ab");
        day = st.wDay;
        if (!f) {
            return;
        }
    }
    char u[1400];
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), NULL, NULL) > 0) {
        fputs(u, f);
        fflush(f);
    }
}

static void append_log(const char *line)
{
    HWND e = ctl(ID_LOG);
    wchar_t w[600];
    int n = MultiByteToWideChar(CP_ACP, 0, line, -1, w, 590);
    if (n <= 0) {
        return;
    }
    wcscat(w, L"\r\n");
    log_file(w);
    int len = GetWindowTextLengthW(e);
    if (len > 60000) {
        SendMessageW(e, EM_SETSEL, 0, 20000);
        SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)L"");
        len = GetWindowTextLengthW(e);
    }
    SendMessageW(e, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)w);
}

static void append_logw(const wchar_t *text)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t w[700];
    swprintf(w, 700, L"%02u:%02u:%02u  %ls\r\n", st.wHour % 24u, st.wMinute % 60u, st.wSecond % 60u, text);
    log_file(w);
    HWND e = ctl(ID_LOG);
    int len = GetWindowTextLengthW(e);
    SendMessageW(e, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)w);
}

/* ---------------------------------------------------------------- licence check (once per callsign per run)
 * Opens the public search of 総務省 電波利用ポータル for the callsign in the user's own browser; the user sees
 * whether the station is listed. m17_pc keeps working either way. Off with license_check=0 in m17_pc.ini. */
static char s_checked[16][16];
static int s_checked_n;

static void license_check_open(const char *call)
{
    if (!GetPrivateProfileIntW(L"m17_pc", L"license_check", 1, s_ini)) {
        return;
    }
    char base[16];
    license_base_call(call, base);
    for (int i = 0; i < s_checked_n; ++i) {
        if (!strcmp(s_checked[i], base)) {
            return;                                  /* already shown during this run */
        }
    }
    if (s_checked_n < 16) {
        snprintf(s_checked[s_checked_n++], 16, "%s", base);
    }
    wchar_t w[600];
    if (!license_is_japanese(base)) {
        swprintf(w, 600, L"免許の照合: %hs は日本のアマチュア局の形式ではないので照合しません", base);
        append_logw(w);
        return;
    }
    char url[400];
    license_search_url(base, url, sizeof(url));
    if ((INT_PTR)ShellExecuteA(s_wnd, "open", url, NULL, NULL, SW_SHOWNORMAL) <= 32) {
        append_logw(L"免許の照合: ブラウザを開けませんでした。このまま使えます");
        return;
    }
    swprintf(w, 600, L"免許の照合: 総務省 電波利用ポータルの無線局等情報検索で %hs をブラウザに表示しました", base);
    append_logw(w);
    swprintf(w, 600,
             L"総務省 電波利用ポータルの「無線局等情報検索」で、%hs の検索結果をブラウザに表示しました。\n\n"
             L"一覧に「（%hs）」がない場合、無線局の免許を受けずに送信すると、電波法により罰せられる可能性があります。\n\n"
             L"このまま使い続けることはできます。",
             base, base);
    MessageBoxW(s_wnd, w, L"m17_pc  免許の照合", MB_OK | MB_ICONINFORMATION);
}

static void engine_log(const char *line)          /* engine thread -> window thread */
{
    char *copy = _strdup(line);
    if (!copy || !PostMessageW(s_wnd, WM_LOGLINE, 0, (LPARAM)copy)) {
        free(copy);
    }
}

/* ---------------------------------------------------------------- small modal windows in the same look
 * (the one-line prompt and the radio settings): one is open at a time; OK / やめる / Enter / Esc end it. */
static struct {
    HWND wnd;
    bool done, ok;
    card_set_t cards;
} DLG;

static LRESULT CALLBACK dlg_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT res;
    if (theme_message(h, msg, wp, lp, &res)) {
        return res;
    }
    switch (msg) {
    case WM_PAINT:
        paint_buffered(h, &DLG.cards, NULL);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            DLG.ok = LOWORD(wp) == IDOK;
            DLG.done = true;
            return 0;
        }
        break;
    case WM_CLOSE:
        DLG.done = true;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* A dialog window centred over the main window, `top` logical pixels below its top; controls go into it. */
static HWND dlg_begin(const wchar_t *title, int w, int h, int top)
{
    RECT pr;
    GetWindowRect(s_wnd, &pr);
    RECT r = { 0, 0, S(w), S(h) };
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&r, style, FALSE);
    int x = pr.left + ((pr.right - pr.left) - (r.right - r.left)) / 2;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int y = pr.top + S(top);
    if (y + (r.bottom - r.top) > work.bottom) {
        y = work.bottom - (r.bottom - r.top);
    }
    DLG.wnd = make_window(L"m17_pc_dialog", dlg_proc, title, style, w, h, s_wnd, x < work.left ? work.left : x,
                          y < work.top ? work.top : y);
    memset(&DLG.cards, 0, sizeof(DLG.cards));
    DLG.done = DLG.ok = false;
    s_parent = DLG.wnd;
    s_cur_bg = C_BG;
    return DLG.wnd;
}

static int dlg_card(int x, int y, int w, int h, const wchar_t *title)    /* returns the first row's y */
{
    RECT r = { x, y, x + w, y + h };
    DLG.cards.cards[DLG.cards.n] = r;
    DLG.cards.titles[DLG.cards.n++] = title;
    s_cur_bg = C_CARD;
    return y + 34;
}

/* Shows the window and waits until it is ended; true for OK. The caller reads its controls, then dlg_end(). */
static bool dlg_run(HWND focus)
{
    s_parent = s_wnd;
    s_cur_bg = C_BG;
    EnableWindow(s_wnd, FALSE);
    ShowWindow(DLG.wnd, SW_SHOW);
    if (focus) {
        SetFocus(focus);
    }
    MSG m;
    while (!DLG.done && GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(DLG.wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return DLG.ok;
}

static void dlg_end(void)
{
    EnableWindow(s_wnd, TRUE);
    DestroyWindow(DLG.wnd);
    DLG.wnd = NULL;
    SetForegroundWindow(s_wnd);
}

/* ---------------------------------------------------------------- a one-line text prompt (modal) */
static bool prompt(const wchar_t *title, const wchar_t *text, wchar_t *io, int size)
{
    dlg_begin(title, 440, 160, 120);
    HWND t = add(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 18, 16, 404, 40, -1);
    set_color(t, L"fg", C_TEXT);
    HWND e = field(-1, 18, 62, 404, size - 1, false, false);
    SetWindowTextW(e, io);
    SendMessageW(e, EM_SETSEL, 0, -1);
    button(IDOK, L"OK", K_BUTTON, 238, 110, 88, 34);
    button(IDCANCEL, L"やめる", K_BUTTON, 334, 110, 88, 34);
    bool ok = dlg_run(e);
    if (ok) {
        GetWindowTextW(e, io, size);
    }
    dlg_end();
    return ok;
}

/* ---------------------------------------------------------------- radio settings ([radio] in m17_pc.ini) */
static int rini(const wchar_t *key, int def)
{
    return (int)GetPrivateProfileIntW(L"radio", key, def, s_ini);
}

#define EQ_705_DEFAULT L"eq\\705STANDARD.txt"

static void eq_path(const wchar_t *in, char *out, size_t size)   /* relative -> next to the program */
{
    wchar_t full[MAX_PATH];
    if (in[0] && !(in[0] == L'\\' || in[0] == L'/' || in[1] == L':')) {
        swprintf(full, MAX_PATH, L"%ls\\%ls", s_dir, in);
    } else {
        swprintf(full, MAX_PATH, L"%ls", in);
    }
    WideCharToMultiByte(CP_ACP, 0, full, -1, out, (int)size, NULL, NULL);
}

static void radio_cfg_from_ini(radio_cfg_t *c)
{
    radio_default_cfg(c);
    c->in_device = dev_get(L"radio", L"in", DEV_RADIO_IN);
    c->out_device = dev_get(L"radio", L"out", DEV_RADIO_OUT);
    c->ptt = (radio_ptt_t)rini(L"ptt", RP_NONE);
    if (c->ptt > RP_CIV) {
        c->ptt = RP_NONE;
    }
    wchar_t w[32];
    GetPrivateProfileStringW(L"radio", L"port", L"", w, 32, s_ini);
    WideCharToMultiByte(CP_ACP, 0, w, -1, c->ptt_port, sizeof(c->ptt_port), NULL, NULL);
    GetPrivateProfileStringW(L"radio", L"civ_addr", L"A4", w, 32, s_ini);
    c->civ_addr = (unsigned)wcstoul(w, NULL, 16) & 0xFF;
    c->civ_baud = (unsigned)rini(L"civ_baud", 115200);
    c->tx_dbfs = (float)rini(L"tx_level_db", -10);
    c->tx_delay_ms = (unsigned)rini(L"tx_delay_ms", 150);
    c->tx_tail_ms = (unsigned)rini(L"tx_tail_ms", 50);
    c->tx_invert = rini(L"tx_invert", 0) != 0;
    /* a radio without a data port over USB (IC-705): IF receive and TX precompensation */
    c->rx_if = c->tx_pre = rini(L"usb_radio", 0) != 0;
    c->pre_floor_hz = (float)rini(L"pre_floor_hz", 50);
    c->pre_gain_db = (float)rini(L"pre_gain_db", 30);
    c->mute_viterbi = (float)rini(L"mute_viterbi", 35);      /* bad-frame mute; 0 = off */
    c->mute_evm = (float)rini(L"mute_evm_pct", 50) / 100.0f;
    /* defaults: the IC-705 FM-D path measured with taikou-test1-1 on 2026-11-18 */
    c->pre_radio.hp_hz = rini(L"radio_hp_hz", 110);
    c->pre_radio.hp_order = rini(L"radio_hp_order", 2);
    c->pre_radio.preemph_us = rini(L"radio_preemph_us", 5000);
    /* equalizers learned with taikou-test1-1 (eq_A_tx.txt / eq_A.txt): only with the USB radio */
    wchar_t p[260];
    /* the default transmit equalizer is the one shipped in eq\ (eq_A_tx.txt of taikou-test1-1, the IC-705 that
     * worked on 2026-11-18); a path without a drive is taken from the program's folder */
    GetPrivateProfileStringW(L"radio", L"tx_eq", EQ_705_DEFAULT, p, 260, s_ini);
    eq_path(p, c->tx_eq, sizeof(c->tx_eq));
    GetPrivateProfileStringW(L"radio", L"rx_eq", L"", p, 260, s_ini);
    eq_path(p, c->rx_eq, sizeof(c->rx_eq));
    if (!c->rx_if) {
        c->tx_eq[0] = c->rx_eq[0] = 0;
    }
}

static void wput_int(const wchar_t *key, int v)
{
    wchar_t w[16];
    swprintf(w, 16, L"%d", v);
    WritePrivateProfileStringW(L"radio", key, w, s_ini);
}

enum { RD_IN = 300, RD_OUT, RD_PTT, RD_PORT, RD_ADDR, RD_BAUD, RD_LEVEL, RD_DELAY, RD_INV, RD_N2R, RD_KEEP, RD_CMD,
       RD_BUSY, RD_USB, RD_FLOOR, RD_PGAIN, RD_TXEQ };

static void rd_devices(HWND cb, bool input, int cur)
{
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Windows の既定");
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"内部で折り返す（試験・音は出ない）");
    int n = input ? radio_in_count() : radio_out_count();
    for (int i = 0; i < n; ++i) {
        char a[96];
        wchar_t w[96];
        if (input ? radio_in_name(i, a, sizeof(a)) : radio_out_name(i, a, sizeof(a))) {
            MultiByteToWideChar(CP_ACP, 0, a, -1, w, 96);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        }
    }
    /* list: 0 = default, 1 = loopback, 2.. = devices 0.. (the inverse of rd_device) */
    int sel = cur == RADIO_DEV_LOOP ? 1 : (cur < 0 || cur >= n ? 0 : cur + 2);
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)sel, 0);
}

static int rd_device(HWND cb)
{
    int i = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
    return i <= 0 ? RADIO_DEV_DEFAULT : (i == 1 ? RADIO_DEV_LOOP : i - 2);
}

static HWND rd_field(int id, const wchar_t *text, int x, int y, int w, int maxlen, bool upper)
{
    HWND e = field(id, x, y, w, maxlen, upper, false);
    SetWindowTextW(e, text);
    return e;
}

/* ---- the COM ports for the PTT: a list "COM19  IC-705（CI-V）"; what is saved is the first word */
static const GUID PORTS_CLASS = { 0x4d36e978, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
/* DEVPKEY_Device_BusReportedDeviceDesc: the name the USB device itself gives */
static const DEVPROPKEY BUS_DESC = { { 0x540b947e, 0x8b40, 0x45bc, { 0xa8, 0xa2, 0x6a, 0x0b, 0x89, 0x4c, 0xbd, 0xa2 } }, 4 };

static bool port_listed(HWND cb, const wchar_t *port)
{
    int n = (int)SendMessageW(cb, CB_GETCOUNT, 0, 0);
    size_t len = wcslen(port);
    for (int i = 0; i < n; ++i) {
        wchar_t w[200];
        if (SendMessageW(cb, CB_GETLBTEXTLEN, (WPARAM)i, 0) < 200
            && SendMessageW(cb, CB_GETLBTEXT, (WPARAM)i, (LPARAM)w) >= (LRESULT)len && !_wcsnicmp(w, port, len)
            && (!w[len] || w[len] == L' ')) {
            SendMessageW(cb, CB_SETCURSEL, (WPARAM)i, 0);
            return true;
        }
    }
    return false;
}

static void port_name(HDEVINFO set, SP_DEVINFO_DATA *dev, wchar_t *out, int n)
{
    wchar_t id[200] = L"", bus[80] = L"", fn[120] = L"";
    DEVPROPTYPE type;
    SetupDiGetDeviceInstanceIdW(set, dev, id, 200, NULL);
    if (!SetupDiGetDevicePropertyW(set, dev, &BUS_DESC, &type, (BYTE *)bus, sizeof(bus) - sizeof(wchar_t), NULL, 0)) {
        bus[0] = 0;
    }
    if (!SetupDiGetDeviceRegistryPropertyW(set, dev, SPDRP_FRIENDLYNAME, NULL, (BYTE *)fn, sizeof(fn) - sizeof(wchar_t),
                                           NULL)) {
        fn[0] = 0;
    }
    wchar_t *p = wcsstr(fn, L" (COM");             /* the port is already in front */
    if (p) {
        *p = 0;
    }
    /* the IC-705 has two ports with the same name: the first answers CI-V, the second sends GPS (seen 2026-12-12) */
    if (wcsstr(id, L"VID_0C26&PID_0036")) {
        swprintf(out, n, L"IC-705%ls", wcsstr(id, L"&MI_00") ? L"（CI-V）" : L"（GPS など。CI-V ではない）");
    } else {
        swprintf(out, n, L"%ls", wcsncmp(id, L"USB\\", 4) || !bus[0] ? fn : bus);
    }
}

static void rd_ports(HWND cb, const wchar_t *cur)
{
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"");
    HDEVINFO set = SetupDiGetClassDevsW(&PORTS_CLASS, NULL, NULL, DIGCF_PRESENT);
    if (set != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA dev = { .cbSize = sizeof(dev) };
        for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
            wchar_t port[32] = L"", name[120], line[160];
            DWORD size = sizeof(port) - sizeof(wchar_t);
            HKEY k = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (k != INVALID_HANDLE_VALUE) {
                RegQueryValueExW(k, L"PortName", NULL, NULL, (BYTE *)port, &size);
                RegCloseKey(k);
            }
            if (!wcsncmp(port, L"COM", 3)) {
                port_name(set, &dev, name, 120);
                swprintf(line, 160, L"%ls  %ls", port, name);
                SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)line);
            }
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    HKEY k;                                        /* virtual ports that are not in the "Ports" class */
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        for (DWORD i = 0;; ++i) {
            wchar_t name[256], port[32] = L"";
            DWORD nn = 256, size = sizeof(port) - sizeof(wchar_t);
            LONG r = RegEnumValueW(k, i, name, &nn, NULL, NULL, (BYTE *)port, &size);
            if (r == ERROR_NO_MORE_ITEMS) {
                break;
            }
            if (r == ERROR_SUCCESS && !wcsncmp(port, L"COM", 3) && !port_listed(cb, port)) {
                SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)port);
            }
        }
        RegCloseKey(k);
    }
    SendMessageW(cb, CB_SETCURSEL, 0, 0);
    if (cur[0] && !port_listed(cb, cur)) {         /* unplugged now: keep the setting */
        wchar_t line[80];
        swprintf(line, 80, L"%ls  （今は見つかりません）", cur);
        SendMessageW(cb, CB_SETCURSEL, (WPARAM)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)line), 0);
    }
    SendMessageW(cb, CB_SETDROPPEDWIDTH, (WPARAM)S(330), 0);
}

/* An equalizer: a drop-down of the files in eq\ (one per radio, e.g. 705STANDARD.txt; more are added by putting
 * files there), and any other path can be typed. Empty = no equalizer. */
static HWND eq_box(int id, const wchar_t *cur, int x, int y)
{
    HWND cb = combo(id, x, y, 374, CBS_DROPDOWN | CBS_AUTOHSCROLL);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"");
    wchar_t pat[MAX_PATH];
    swprintf(pat, MAX_PATH, L"%ls\\eq\\*.txt", s_dir);
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW(pat, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            wchar_t n[MAX_PATH];
            swprintf(n, MAX_PATH, L"eq\\%ls", fd.cFileName);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)n);
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    SendMessageW(cb, CB_LIMITTEXT, 259, 0);
    SetWindowTextW(cb, cur);
    return cb;
}

/* A switch with a small line under it saying what it does. */
static HWND rd_switch(int id, const wchar_t *text, const wchar_t *sub, bool on, int x, int y, int w)
{
    HWND b = toggle(id, text, x, y, w);
    tg_set(b, on);
    if (sub) {
        note(sub, x + 44, y + 26, w - 44, 18, -1);
    }
    return b;
}

/* The radio's settings, in the look of the main window: left the sound card and PTT, right relaying and a radio
 * without a data port (IC-705); kept in [radio] of m17_pc.ini when OK is pressed. */
static void radio_settings(void)
{
    radio_cfg_t c;
    radio_cfg_from_ini(&c);
    dlg_begin(L"m17_pc - 無線機の設定", 996, 556, 20);
    wchar_t t[32];

    /* left column */
    int y = dlg_card(12, 12, 480, 116, L"音声の入出力（DATA 端子 9600bps 用、または IC-705 の USB）");
    label(L"無線機から", 28, y, 90);
    HWND in = combo(RD_IN, 122, y, 354, CBS_DROPDOWNLIST);
    rd_devices(in, true, c.in_device);
    y += 40;
    label(L"無線機へ", 28, y, 90);
    HWND out = combo(RD_OUT, 122, y, 354, CBS_DROPDOWNLIST);
    rd_devices(out, false, c.out_device);

    y = dlg_card(12, 140, 480, 210, L"PTT と送信");
    label(L"PTT", 28, y, 90);
    HWND ptt = combo(RD_PTT, 122, y, 170, CBS_DROPDOWNLIST);
    static const wchar_t *pn[4] = { L"なし（VOX・手動）", L"RTS", L"DTR", L"CI-V（Icom）" };
    for (int i = 0; i < 4; ++i) {
        SendMessageW(ptt, CB_ADDSTRING, 0, (LPARAM)pn[i]);
    }
    SendMessageW(ptt, CB_SETCURSEL, (WPARAM)c.ptt, 0);
    label(L"ポート", 306, y, 50);
    swprintf(t, 32, L"%hs", c.ptt_port);
    HWND port = combo(RD_PORT, 358, y, 118, CBS_DROPDOWNLIST);
    rd_ports(port, t);
    y += 40;
    label(L"CI-V アドレス", 28, y, 90);
    swprintf(t, 32, L"%02X", c.civ_addr);
    HWND addr = rd_field(RD_ADDR, t, 122, y, 60, 2, true);
    label(L"速度", 196, y, 40);
    swprintf(t, 32, L"%u", c.civ_baud);
    HWND baud = rd_field(RD_BAUD, t, 238, y, 90, 7, false);
    note(L"16 進。IC-705 は A4", 342, y + 8, 140, 18, -1);
    y += 40;
    label(L"送信レベル", 28, y, 90);
    swprintf(t, 32, L"%d", (int)c.tx_dbfs);
    HWND level = rd_field(RD_LEVEL, t, 122, y, 60, 4, false);
    note(L"dBFS", 188, y + 8, 40, 18, -1);
    label(L"送信遅延", 238, y, 70);
    swprintf(t, 32, L"%u", c.tx_delay_ms);
    HWND delay = rd_field(RD_DELAY, t, 310, y, 60, 5, false);
    note(L"ms", 376, y + 8, 40, 18, -1);
    y += 42;
    HWND inv = rd_switch(RD_INV, L"送信の変調を反転する", L"相手のログに inverted と出るとき", c.tx_invert, 28, y, 448);

    s_cur_bg = C_BG;
    note(L"マイク端子・スピーカー端子では通りません（300 Hz〜3 kHz の帯域では復調できないことを試験で確認）。"
         L"USB の IC-705 は 2026-11-18 に 2 台の対向試験（ダミーロード）で、送信イコライザーを使って受信を確認しました。"
         L"送信の前に、免許の範囲か確かめてください。調整はダミーロードで。",
         16, 364, 472, 84, -1);

    /* right column */
    y = dlg_card(504, 12, 480, 270, L"中継モード（無線機で受けた通話は、いつもリフレクターへ）");
    HWND n2r = rd_switch(RD_N2R, L"リフレクターの通話を、無線機から送信する", L"自動で電波が出ます",
                         rini(L"relay_to_radio", 0) != 0, 520, y, 448);
    y += 56;
    HWND keep = rd_switch(RD_KEEP, L"そのとき送信元を相手のコールサインのままにする", L"既定は自局のコールサイン",
                          rini(L"relay_keep_src", 0) != 0, 520, y, 448);
    y += 56;
    HWND cmd = rd_switch(RD_CMD, L"無線機からの操作を受け付け、返事を送信する", L"宛先 M17-XXX A・UNLINK・ECHO・INFO など",
                         rini(L"relay_commands", 1) != 0, 520, y, 448);
    y += 56;
    HWND busy = rd_switch(RD_BUSY, L"他局が送信中は、PTT を押しても送信しない", L"中継と返事は、いつも空くまで待ちます",
                          rini(L"busy_lock", 0) != 0, 520, y, 448);

    y = dlg_card(504, 294, 480, 156, L"DATA 端子のない無線機（IC-705 を USB で）");
    HWND usb = rd_switch(RD_USB, L"USB でつなぐ（受信は 12 kHz の IF、送信は補正）", NULL, c.rx_if, 520, y, 448);
    y += 36;
    label(L"戻す下限", 520, y, 70);
    swprintf(t, 32, L"%d", (int)c.pre_floor_hz);
    HWND floor_ = rd_field(RD_FLOOR, t, 594, y, 60, 4, false);
    note(L"Hz", 660, y + 8, 30, 18, -1);
    label(L"補正後のレベル", 700, y, 100);
    swprintf(t, 32, L"%d", (int)c.pre_gain_db);
    HWND pgain = rd_field(RD_PGAIN, t, 804, y, 60, 4, false);
    note(L"dB", 870, y + 8, 30, 18, -1);
    y += 40;
    wchar_t ep[260];
    label(L"送信 EQ", 520, y, 70);
    GetPrivateProfileStringW(L"radio", L"tx_eq", EQ_705_DEFAULT, ep, 260, s_ini);
    HWND txeq = eq_box(RD_TXEQ, ep, 594, y);

    s_cur_bg = C_BG;
    note(L"無線機は FM-D、DATA MOD＝USB、USB AF/IF 出力＝IF。IC-705 の実測値：送信レベル -47、戻す下限 50、補正後 30。"
         L"送信 EQ は taikou-test1-1 で作るファイル（eq フォルダーに機種ごとに置くと一覧から選べます。既定は同梱の 705STANDARD。空欄なら使わない）。受信側にイコライザーは要りません。",
         508, 462, 300, 84, -1);
    button(IDOK, L"OK", K_BUTTON, 818, 508, 80, 36);
    button(IDCANCEL, L"やめる", K_BUTTON, 904, 508, 80, 36);

    if (dlg_run(in)) {
        dev_put(L"radio", L"in", DEV_RADIO_IN, rd_device(in));
        dev_put(L"radio", L"out", DEV_RADIO_OUT, rd_device(out));
        wput_int(L"ptt", (int)SendMessageW(ptt, CB_GETCURSEL, 0, 0));
        wchar_t pl[200];
        GetWindowTextW(port, pl, 200);
        pl[wcscspn(pl, L" ")] = 0;                 /* "COM19  IC-705（CI-V）" -> "COM19" */
        pl[31] = 0;
        wcscpy(t, pl);
        WritePrivateProfileStringW(L"radio", L"port", t, s_ini);
        GetWindowTextW(addr, t, 32);
        WritePrivateProfileStringW(L"radio", L"civ_addr", t, s_ini);
        GetWindowTextW(baud, t, 32);
        WritePrivateProfileStringW(L"radio", L"civ_baud", t, s_ini);
        GetWindowTextW(level, t, 32);
        wput_int(L"tx_level_db", _wtoi(t) > 0 ? 0 : _wtoi(t));
        GetWindowTextW(delay, t, 32);
        WritePrivateProfileStringW(L"radio", L"tx_delay_ms", t, s_ini);
        wput_int(L"tx_invert", tg_get(inv));
        wput_int(L"usb_radio", tg_get(usb));
        GetWindowTextW(floor_, t, 32);
        wput_int(L"pre_floor_hz", _wtoi(t) < 5 ? 5 : _wtoi(t));
        GetWindowTextW(pgain, t, 32);
        wput_int(L"pre_gain_db", _wtoi(t) > 40 ? 40 : _wtoi(t));   /* +30 for the IC-705 (its pre-emphasis) */
        wchar_t ep2[260];
        GetWindowTextW(txeq, ep2, 260);
        WritePrivateProfileStringW(L"radio", L"tx_eq", ep2, s_ini);
        wput_int(L"relay_to_radio", tg_get(n2r));
        wput_int(L"relay_keep_src", tg_get(keep));
        wput_int(L"relay_commands", tg_get(cmd));
        wput_int(L"busy_lock", tg_get(busy));
        append_logw(L"無線機の設定を保存しました");
    }
    dlg_end();
}

/* ---------------------------------------------------------------- add to / delete from the reflector list */
static void add_reflector(void)
{
    char host[128], port_s[16];
    get_a(ID_HOST, host, sizeof(host));
    get_a(ID_PORT, port_s, sizeof(port_s));
    unsigned port = (unsigned)atoi(port_s);
    if (!host[0] || strchr(host, ' ') || strchr(host, '#')) {
        MessageBoxW(s_wnd, L"先に「ホスト」と「ポート」に、追加したいリフレクターを入れてください。", L"m17_pc  一覧に追加",
                    MB_ICONINFORMATION);
        return;
    }
    if (!port) {
        port = M17_PORT;
    }
    wchar_t name[64] = L"";
    me_status_t st;
    me_get_status(&st);
    if (s_connected && st.reflector[0]) {
        MultiByteToWideChar(CP_ACP, 0, st.reflector, -1, name, 64);     /* the name the reflector gives in PING */
    } else {
        for (int i = 0; i < s_refl_n; ++i) {
            if (!_stricmp(s_refl[i].host, host) && s_refl[i].port == port) {
                MultiByteToWideChar(CP_UTF8, 0, s_refl[i].name, -1, name, 64);
                break;
            }
        }
    }
    wchar_t text[300];
    swprintf(text, 300, L"%hs:%u を一覧に追加します。名前を入れてください（例 M17-XXX、空白なし）。", host, port);
    if (!prompt(L"m17_pc  一覧に追加", text, name, 64)) {
        return;
    }
    char n8[64];
    int k = 0;
    for (const wchar_t *c = name; *c && k < 32; ++c) {               /* letters, digits and - _ / . only */
        wchar_t ch = *c >= L'a' && *c <= L'z' ? (wchar_t)(*c - 32) : *c;
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'_' || ch == L'/' || ch == L'.') {
            n8[k++] = (char)ch;
        } else if (ch == L' ' && k) {
            n8[k++] = '-';
        }
    }
    n8[k] = 0;
    if (!k) {
        MessageBoxW(s_wnd, L"名前には英字・数字・ - _ / . を使ってください。", L"m17_pc  一覧に追加", MB_ICONINFORMATION);
        return;
    }
    wchar_t desc[128] = L"";
    if (!prompt(L"m17_pc  一覧に追加", L"説明（なくてもよい。一覧の名前の横に出ます）", desc, 128)) {
        return;
    }
    for (wchar_t *c = desc; *c; ++c) {
        if (*c == L'#' || *c == L'\r' || *c == L'\n') {
            *c = L' ';
        }
    }
    bool exists = false;
    for (int i = 0; i < s_refl_n; ++i) {
        exists |= !_stricmp(s_refl[i].name, n8);
    }
    if (exists) {
        wchar_t q[200];
        swprintf(q, 200, L"%hs はもう一覧にあります。新しいホストとポートで置き換えますか？", n8);
        if (MessageBoxW(s_wnd, q, L"m17_pc  一覧に追加", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
            return;
        }
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    char d8[400], line[700];
    WideCharToMultiByte(CP_UTF8, 0, desc, -1, d8, sizeof(d8), NULL, NULL);
    snprintf(line, sizeof(line), "%-8s %-28s %-5u  # %s%s(追加 %04u-%02u-%02u)", n8, host, port, d8, d8[0] ? " " : "",
             t.wYear, t.wMonth, t.wDay);
    if (!rewrite_hosts(exists ? n8 : NULL, line)) {
        MessageBoxW(s_wnd, L"hosts\\M17Hosts.txt に書き込めませんでした。", L"m17_pc  一覧に追加", MB_ICONWARNING);
        return;
    }
    load_reflectors();
    select_reflector(n8);
    wchar_t w[300];
    swprintf(w, 300, L"一覧に追加しました: %hs  %hs:%u", n8, host, port);
    append_logw(w);
}

static void delete_reflector(void)
{
    int row = (int)SendMessageW(ctl(ID_REFL), CB_GETCURSEL, 0, 0);
    if (row < 0 || row >= s_shown_n) {
        MessageBoxW(s_wnd, L"消したいリフレクターを「リフレクター」の一覧で選んでください。", L"m17_pc  一覧から削除",
                    MB_ICONINFORMATION);
        return;
    }
    refl_t r = s_refl[s_shown[row]];
    wchar_t q[300];
    swprintf(q, 300, L"%hs（%hs:%u）を一覧から消しますか？\n（hosts\\M17Hosts.txt から、その行がなくなります）", r.name,
             r.host, r.port);
    if (MessageBoxW(s_wnd, q, L"m17_pc  一覧から削除", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
        return;
    }
    if (!rewrite_hosts(r.name, NULL)) {
        MessageBoxW(s_wnd, L"hosts\\M17Hosts.txt に書き込めませんでした。", L"m17_pc  一覧から削除", MB_ICONWARNING);
        return;
    }
    load_reflectors();
    fill_reflectors();
    wchar_t w[200];
    swprintf(w, 200, L"一覧から削除しました: %hs", r.name);
    append_logw(w);
}

/* ---------------------------------------------------------------- connect / PTT */
static void set_enabled_fields(bool on)
{
    static const int ids[] = { ID_REFL, ID_HOST, ID_PORT, ID_MODULE, ID_CALL, ID_DEST, ID_MIC, ID_SPK, ID_SAVE, ID_DEL,
                               ID_MODE, ID_RADIOSET };
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        EnableWindow(ctl(ids[i]), on);
    }
    InvalidateRect(s_wnd, NULL, FALSE);            /* the field boxes are painted by the window */
}

static void do_connect(void)
{
    if (s_connected) {
        me_stop();
        s_connected = false;
        SetWindowTextW(ctl(ID_CONNECT), L"接続");
        set_enabled_fields(true);
        return;
    }
    me_cfg_t c;
    me_default_cfg(&c);
    get_a(ID_HOST, c.host, sizeof(c.host));
    char tmp[32];
    get_a(ID_PORT, tmp, sizeof(tmp));
    c.port = (uint16_t)(atoi(tmp) ? atoi(tmp) : M17_PORT);
    c.module = (char)('A' + (int)SendMessageW(ctl(ID_MODULE), CB_GETCURSEL, 0, 0));
    get_a(ID_CALL, c.callsign, sizeof(c.callsign));
    CharUpperA(c.callsign);
    get_a(ID_DEST, c.dest, sizeof(c.dest));
    CharUpperA(c.dest);
    c.mic_device = (int)SendMessageW(ctl(ID_MIC), CB_GETCURSEL, 0, 0) - 1;
    c.spk_device = (int)SendMessageW(ctl(ID_SPK), CB_GETCURSEL, 0, 0) - 1;
    c.tx_gain_db = (float)GetPrivateProfileIntW(L"m17_pc", L"tx_gain_db", 0, s_ini);   /* gains: only in the ini */
    c.rx_gain_db = (float)GetPrivateProfileIntW(L"m17_pc", L"rx_gain_db", 0, s_ini);
    c.neural = tg_get(ctl(ID_NEURAL));
    if (tg_get(ctl(ID_SAVE))) {
        wchar_t d[MAX_PATH];
        swprintf(d, MAX_PATH, L"%ls\\recordings", s_dir);
        CreateDirectoryW(d, NULL);
        WideCharToMultiByte(CP_ACP, 0, d, -1, c.wav_dir, sizeof(c.wav_dir), NULL, NULL);
    }
    if (radio_mode()) {
        c.radio = true;
        radio_cfg_from_ini(&c.rc);
        c.gateway = mode_sel() == 2;
        c.gw_net_to_rf = rini(L"relay_to_radio", 0) != 0;
        c.gw_keep_src = rini(L"relay_keep_src", 0) != 0;
        c.gw_cushion_ms = (unsigned)rini(L"relay_cushion_ms", 200);
        c.gw_commands = c.gw_replies = rini(L"relay_commands", 1) != 0;
        c.busy_lock = rini(L"busy_lock", 0) != 0;
        {
            wchar_t hp[MAX_PATH];
            hosts_path(hp);
            WideCharToMultiByte(CP_ACP, 0, hp, -1, c.hosts_file, sizeof(c.hosts_file), NULL, NULL);
        }
        if (!c.gateway) {
            snprintf(c.host, sizeof(c.host), "radio");
        }
        if (c.rc.in_device == DEV_MISSING || c.rc.out_device == DEV_MISSING) {
            wchar_t name[128], msg[400];
            bool in = c.rc.in_device == DEV_MISSING;
            GetPrivateProfileStringW(L"radio", in ? L"in_name" : L"out_name", L"", name, 128, s_ini);
            swprintf(msg, 400, L"「無線機の設定」の「%ls」に選んだ機器が見つかりません。\n\n%ls\n\n"
                               L"つなぎ直すか、「無線機の設定」で選び直してください。",
                     in ? L"無線機から" : L"無線機へ", name);
            MessageBoxW(s_wnd, msg, L"m17_pc", MB_ICONINFORMATION);
            return;
        }
        if (c.gateway && (c.gw_net_to_rf || c.gw_replies) && c.rc.in_device != RADIO_DEV_LOOP &&
            c.rc.out_device != RADIO_DEV_LOOP) {
            const wchar_t *msg =
                c.gw_net_to_rf
                    ? L"中継モードで「リフレクターの通話を無線機から送信する」が入っています。\n"
                      L"リフレクターに誰かが話すたびに、あなたの無線機から自動で電波が出ます。\n\n"
                      L"・ほかの人の通話を自局の電波で送ることが、あなたの免許・運用の条件で認められているか確かめてください。\n"
                      L"・無人で動かさず、そばで監視してください。\n"
                      L"・調整のうちはダミーロードで。\n\n"
                      L"この設定で接続しますか？"
                    : L"中継モードで「無線機からの操作」が入っています。\n"
                      L"無線機から操作（宛先 M17-XXX A・UNLINK・ECHO・INFO）を受けると、返事として自動で短く電波が出ます。\n\n"
                      L"・無人で動かさず、そばで監視してください。\n"
                      L"・調整のうちはダミーロードで。\n\n"
                      L"この設定で接続しますか？";
            int a = MessageBoxW(s_wnd, msg, L"m17_pc  中継の確認", MB_OKCANCEL | MB_ICONWARNING);
            if (a != IDOK) {
                return;
            }
        }
        if (c.rc.ptt != RP_NONE && !c.rc.ptt_port[0]) {
            MessageBoxW(s_wnd, L"「無線機の設定」で PTT のポートを一覧から選んでください。", L"m17_pc",
                        MB_ICONINFORMATION);
            return;
        }
    }
    if ((!c.radio && !c.host[0]) || !c.callsign[0]) {
        MessageBoxW(s_wnd, L"リフレクター（ホスト）とコールサインを入れてください。", L"m17_pc", MB_ICONINFORMATION);
        return;
    }
    save_settings();
    if (!me_start(&c, engine_log)) {
        append_log("[E] cannot start (codec or audio)");
        return;
    }
    s_connected = true;
    SetWindowTextW(ctl(ID_CONNECT), L"切断");
    set_enabled_fields(false);
    license_check_open(c.callsign);
}

static unsigned parrot_port(void)
{
    unsigned p = (unsigned)GetPrivateProfileIntW(L"m17_pc", L"parrot_port", PARROT_PORT, s_ini);
    return p ? p : PARROT_PORT;
}

/* The built-in test reflector: start it and point host/port at it, or stop it. */
static void toggle_parrot(void)
{
    if (parrot_running()) {
        parrot_stop();
        SetWindowTextW(ctl(ID_PARROT), L"パロットで試す");
        InvalidateRect(ctl(ID_PARROT), NULL, FALSE);
        return;
    }
    if (!parrot_start((uint16_t)parrot_port(), engine_log)) {
        MessageBoxW(s_wnd, L"試験用リフレクターを起動できませんでした（ポートが使われています）。\n"
                           L"m17_pc.ini の parrot_port で別の番号にできます。", L"m17_pc", MB_ICONWARNING);
        return;
    }
    SetWindowTextW(ctl(ID_PARROT), L"パロットを止める");
    InvalidateRect(ctl(ID_PARROT), NULL, FALSE);
    if (!s_connected) {
        SetWindowTextW(ctl(ID_HOST), L"127.0.0.1");
        wchar_t p[12];
        swprintf(p, 12, L"%u", parrot_port());
        SetWindowTextW(ctl(ID_PORT), p);
        append_log("host and port now point at the parrot: connect, then talk with F2 (you hear yourself 1 s later)");
    }
}

static bool to_parrot(void)                       /* connected to our own test reflector? */
{
    char host[64], port[16];
    get_a(ID_HOST, host, sizeof(host));
    get_a(ID_PORT, port, sizeof(port));
    return parrot_running() && (!strcmp(host, "127.0.0.1") || !_stricmp(host, "localhost")) &&
           (unsigned)atoi(port) == parrot_port();
}

static void toggle_ptt(void)
{
    me_status_t st;
    me_get_status(&st);
    if (!s_connected || st.link != ML_UP) {
        return;
    }
    if (!st.tx && !s_warned && radio_mode()) {
        radio_cfg_t rc;
        radio_cfg_from_ini(&rc);
        if (rc.in_device != RADIO_DEV_LOOP && rc.out_device != RADIO_DEV_LOOP) {
            int a = MessageBoxW(s_wnd,
                                L"無線機から M17 の電波が出ます。\n"
                                L"M17（4値FSK）での送信が、あなたの無線局の免許の範囲に入っているか確かめてください。\n"
                                L"調整のうちは、アンテナの代わりにダミーロードをつないでください。\n\n"
                                L"送信しますか？（この確認は、このアプリを閉じるまで一度だけ出ます）",
                                L"m17_pc  送信の確認", MB_OKCANCEL | MB_ICONWARNING);
            if (a != IDOK) {
                return;
            }
        }
        s_warned = true;
    }
    if (!st.tx && !s_warned && !to_parrot()) {
        int a = MessageBoxW(s_wnd,
                            L"送信した声は、リフレクターにつながっている世界中の局に届きます。\n"
                            L"アマチュア無線の免許を持つ本人が、そのコールサインで送信してください。\n\n"
                            L"送信しますか？（この確認は、このアプリを閉じるまで一度だけ出ます）",
                            L"m17_pc  送信の確認", MB_OKCANCEL | MB_ICONWARNING);
        if (a != IDOK) {
            return;
        }
        s_warned = true;
    }
    me_set_ptt(!st.tx);
}

/* ---------------------------------------------------------------- main window: layout and what it shows
 * Logical layout (96 dpi units), 960 x 600, as dstar_pc:
 *   header  M17 m17_pc; パロット, 無線機の設定, 接続 / 切断
 *   left    the display panel (where we are linked, or the station being heard), two cards with the fields
 *           (where to / this station) and a hint line, the log, the PTT key with the status beside it
 *   right   the station card, the level card (meters, last heard, notes), the switch for recordings */
#define MAIN_W   960
#define MAIN_H   600
static const RECT HERO_R = { 18, 68, 657, 176 };
static const RECT FORM_R = { 18, 188, 357, 372 }, CONN_R = { 371, 188, 657, 372 };
static const RECT LOG_R = { 18, 398, 657, 492 };
static const RECT INFO_R = { 672, 68, 942, 172 }, LEVEL_R = { 672, 186, 942, 522 };
static const RECT METER_R = { 688, 224, 926, 276 };
static const RECT HEARD_R = { 672, 288, 942, 440 };   /* inside the level card, under the meters */
static card_set_t s_main_cards = {
    { { 18, 68, 657, 176 }, { 18, 188, 357, 372 }, { 371, 188, 657, 372 }, { 18, 398, 657, 492 },
      { 672, 68, 942, 172 }, { 672, 186, 942, 522 } },
    { NULL, L"接続先", L"自局", NULL, NULL, NULL }, 6, { true, false, false, true, false, false } };

typedef struct {
    bool live, rx, tx;                       /* the panel is lit while linked; RX / TX show the call */
    wchar_t label[40], title[80], sub[200];  /* the display panel */
    wchar_t row[3][80];                      /* station card: callsign, destination, microphone */
    wchar_t detail[3][220];                  /* level card: notes */
} summary_t;
static summary_t s_sum;
static int s_mic_pos, s_rx_pos;            /* meters, 0..60 */

static const refl_t *refl_by_host(const char *host, unsigned port)
{
    for (int i = 0; i < s_refl_n; ++i) {
        if (!_stricmp(s_refl[i].host, host) && s_refl[i].port == port) {
            return &s_refl[i];
        }
    }
    return NULL;
}

static void make_summary(summary_t *s, const me_status_t *st)
{
    memset(s, 0, sizeof(*s));
    int mode = mode_sel();
    char host[128], port_s[16], call[16], dest[16];
    get_a(ID_HOST, host, sizeof(host));
    get_a(ID_PORT, port_s, sizeof(port_s));
    get_a(ID_CALL, call, sizeof(call));
    get_a(ID_DEST, dest, sizeof(dest));
    unsigned port = (unsigned)atoi(port_s);
    if (!port) {
        port = M17_PORT;
    }
    wchar_t mod[4] = L"A", mic[128] = L"";
    GetWindowTextW(ctl(ID_MODULE), mod, 4);
    GetWindowTextW(ctl(ID_MIC), mic, 128);
    bool up = s_connected && st->link == ML_UP;
    s->live = up || (s_connected && st->radio_up);
    s->rx = s_connected && st->rx;
    s->tx = s_connected && st->tx;

    /* where to: the name the reflector gives, else the one in the list, else the host */
    char name[64];
    const refl_t *r = refl_by_host(host, port);
    if (s_connected && st->reflector[0] && strcmp(st->reflector, "RADIO") != 0) {
        snprintf(name, sizeof(name), "%s", st->reflector);
    } else if (r) {
        snprintf(name, sizeof(name), "%s", r->name);
    } else {
        snprintf(name, sizeof(name), "%s", host[0] ? host : "------");
    }
    const wchar_t *state = !s_connected ? L"未接続" : (up ? L"接続中" : (st->link == ML_REFUSED ? L"断られました" :
                                                                      (mode == 1 ? L"待受" : L"接続しています")));
    if (s->rx) {
        wcscpy(s->label, L"RX  受信中");
        swprintf(s->title, 80, L"%hs", st->rx_call);
        swprintf(s->sub, 200, L"→ %hs  ·  Codec 2 %hs  ·  欠落 %u %%", st->rx_dest, st->rx_type, st->rx_lost_pct);
    } else if (s->tx) {
        wcscpy(s->label, L"TX  送信中");
        swprintf(s->title, 80, L"%hs", call);
        swprintf(s->sub, 200, L"→ %hs  ·  Codec 2 3200  ·  %.1f 秒", dest[0] ? dest : "@ALL", st->tx_seconds);
    } else if (mode == 1) {
        wcscpy(s->label, L"RADIO");
        wcscpy(s->title, L"4FSK RF");
        swprintf(s->sub, 200, L"%ls  ·  サウンドカードの無線機%ls", state,
                 s_connected && st->busy ? L"  ·  他局が送信中" : L"");
    } else {
        wcscpy(s->label, mode == 2 ? L"RELAY  無線機 ⇔ リフレクター" : L"REFLECTOR");
        swprintf(s->title, 80, L"%hs %ls", name, mod);
        wchar_t whost[128];
        swprintf(whost, 128, host[0] ? L"%hs" : L"ホスト未設定", host);
        swprintf(s->sub, 200, L"%ls  ·  %ls:%u%ls", state, whost, port,
                 mode == 2 && s_connected ? (st->radio_up ? L"  ·  無線機 接続" : L"  ·  無線機 未接続") : L"");
    }

    swprintf(s->row[0], 80, call[0] ? L"%hs" : L"未設定", call);
    swprintf(s->row[1], 80, L"%hs", dest[0] ? dest : "@ALL");
    swprintf(s->row[2], 80, L"%ls", mic[0] ? mic : L"Windows の既定");

    wcscpy(s->detail[0], L"送信は Codec 2 3200。受信は 3200 と 1600（音声＋データ）を再生します。");
    if (parrot_running()) {
        swprintf(s->detail[1], 220, L"パロット動作中（127.0.0.1:%u）。自分の声が 1 秒後に返ります。", parrot_port());
    } else if (mode >= 1) {
        static radio_cfg_t rc;
        static unsigned tick;
        if (tick++ % 20 == 0) {                  /* the ini is read again every 2 s, not every 100 ms */
            radio_cfg_from_ini(&rc);
        }
        static const wchar_t *pn[4] = { L"なし", L"RTS", L"DTR", L"CI-V" };
        swprintf(s->detail[1], 220, L"無線機  PTT %ls%hs%hs%ls", pn[rc.ptt <= RP_CIV ? rc.ptt : 0],
                 rc.ptt != RP_NONE ? " " : "", rc.ptt != RP_NONE ? rc.ptt_port : "", rc.rx_if ? L"  ·  USB（IC-705）" : L"");
    }
    if (mode == 2 && s_connected) {
        swprintf(s->detail[2], 220, L"中継した通話  無線機→リフレクター %u  ·  リフレクター→無線機 %u",
                 (unsigned)st->gw_up_calls, (unsigned)st->gw_down_calls);
    }
}

/* Small capitals with wide letter spacing: the panel and card headings. */
static void caps_at(HDC dc, COLORREF c, int x, int y, int w, const wchar_t *t)
{
    int old = SetTextCharacterExtra(dc, S(3));
    text_at(dc, s_small, c, x, y, w, 18, t, 0);
    SetTextCharacterExtra(dc, old);
}

/* The display's big line: lit (with a halo) while linked, dark otherwise. The halo is the text drawn in three
 * darkening rings around its place; red while sending. */
static void hero_text(HDC dc, bool lit, bool tx, int x, int y, int w, int h, const wchar_t *t)
{
    static const signed char DIR[12][2] = { { 10, 0 }, { 9, 5 }, { 5, 9 }, { 0, 10 }, { -5, 9 }, { -9, 5 },
                                            { -10, 0 }, { -9, -5 }, { -5, -9 }, { 0, -10 }, { 5, -9 }, { 9, -5 } };
    static const COLORREF RING[3] = { RGB(0x08, 0x1c, 0x10), RGB(0x10, 0x36, 0x1d), RGB(0x1d, 0x5c, 0x32) };
    static const COLORREF RING_TX[3] = { RGB(0x1f, 0x08, 0x09), RGB(0x3a, 0x10, 0x12), RGB(0x63, 0x1d, 0x20) };
    static const int RADIUS[3] = { 50, 32, 15 };       /* tenths of a logical pixel */
    RECT r = rect_s(x, y, w, h);
    SelectObject(dc, s_hero);
    SetBkMode(dc, TRANSPARENT);
    UINT fmt = DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER;
    for (int ring = 0; lit && ring < 3; ++ring) {
        SetTextColor(dc, tx ? RING_TX[ring] : RING[ring]);
        for (int i = 0; i < 12; ++i) {
            RECT o = r;
            OffsetRect(&o, MulDiv(DIR[i][0] * RADIUS[ring], s_dpi, 9600), MulDiv(DIR[i][1] * RADIUS[ring], s_dpi, 9600));
            DrawTextW(dc, t, -1, &o, fmt);
        }
    }
    SetTextColor(dc, !lit ? C_MUTED : (tx ? C_TX_LABEL : C_GREEN));
    DrawTextW(dc, t, -1, &r, fmt);
}

/* A level bar in four segments (the gaps are marks on the scale), lit from the left up to pos (0..60). */
static void meter_bar(HDC dc, int x, int y, int w, int pos, COLORREF lit)
{
    static const int EDGE[5] = { 0, 36, 60, 73, 100 };
    int fill = w * pos / 60;
    for (int i = 0; i < 4; ++i) {
        int a = w * EDGE[i] / 100, b = w * EDGE[i + 1] / 100 - (i < 3 ? 2 : 0);
        fill_round(dc, rect_s(x + a, y, b - a, 6), S(2), C_LINE);
        if (fill > a + 2) {
            fill_round(dc, rect_s(x + a, y, (fill < b ? fill : b) - a, 6), S(2), lit);
        }
    }
}

static void main_extra(HDC dc)
{
    static const wchar_t *const LAB[3] = { L"自局", L"宛先", L"マイク" };
    /* header */
    caps_at(dc, C_LABEL, 18, 29, 50, L"M17");
    text_at(dc, s_val, C_TEXT, 62, 26, 80, 22, L"m17_pc", DT_VCENTER);
    text_at(dc, s_small, C_MUTED, 132, 29, 440, 18, L"Codec 2   ·   4FSK   ·   リフレクター／無線機／中継", 0);

    /* the display */
    bool lit = s_sum.live || s_sum.rx || s_sum.tx;
    COLORREF dim = s_sum.tx ? C_TX : C_GREEN_DIM;
    caps_at(dc, lit ? dim : C_MUTED, HERO_R.left + 21, HERO_R.top + 12, 400, s_sum.label);
    hero_text(dc, lit, s_sum.tx, HERO_R.left + 19, HERO_R.top + 28, HERO_R.right - HERO_R.left - 38, 48, s_sum.title);
    text_at(dc, s_mono, lit ? dim : C_MUTED, HERO_R.left + 21, HERO_R.top + 78, HERO_R.right - HERO_R.left - 42, 22,
            s_sum.sub, DT_VCENTER);

    /* the station */
    for (int i = 0; i < 3; ++i) {
        int y = INFO_R.top + 14 + i * 28;
        text_at(dc, s_font, C_LABEL, INFO_R.left + 16, y, 60, 22, LAB[i], DT_VCENTER);
        text_at(dc, i < 2 ? s_mono : s_font, i == 0 ? C_GREEN : C_TEXT, INFO_R.left + 78, y,
                INFO_R.right - INFO_R.left - 94, 22, s_sum.row[i], DT_VCENTER | DT_RIGHT);
    }

    /* levels, last heard, then notes */
    caps_at(dc, C_LABEL, LEVEL_R.left + 16, LEVEL_R.top + 14, 120, L"LEVEL");
    const wchar_t *ml[2] = { L"マイク", L"受信" };
    int pos[2] = { s_mic_pos, s_rx_pos };
    for (int i = 0; i < 2; ++i) {
        int y = METER_R.top + 4 + i * 30;
        text_at(dc, s_font, C_LABEL, METER_R.left, y, 52, 20, ml[i], DT_VCENTER);
        meter_bar(dc, METER_R.left + 56, y + 7, METER_R.right - METER_R.left - 56, pos[i], i == 0 ? C_PTT : C_GREEN);
    }
    caps_at(dc, C_LABEL, HEARD_R.left + 16, HEARD_R.top, 200, L"LAST HEARD");
    int dy = HEARD_R.bottom + 8;
    for (int i = 0; i < 3; ++i) {
        if (!s_sum.detail[i][0] || dy > LEVEL_R.bottom - 22) {
            continue;
        }
        RECT r = rect_s(LEVEL_R.left + 16, dy, LEVEL_R.right - LEVEL_R.left - 32, LEVEL_R.bottom - 6 - dy);
        SelectObject(dc, s_small);
        SetTextColor(dc, C_MUTED);
        SetBkMode(dc, TRANSPARENT);
        dy += MulDiv(DrawTextW(dc, s_sum.detail[i], -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS), 96, s_dpi) + 4;
    }

    caps_at(dc, C_LABEL, LOG_R.left + 16, LOG_R.top + 8, 200, L"LOG");
}

/* ---------------------------------------------------------------- status */
static COLORREF status_color(void)
{
    me_status_t st;
    me_get_status(&st);
    return !s_connected ? C_TEXT : (st.tx ? C_TX_LABEL : (st.rx ? C_GREEN : C_TEXT));
}

static int bar_pos(float dbfs)                   /* -60..0 dBFS -> 0..60 */
{
    int v = (int)(dbfs + 60.0f);
    return v < 0 ? 0 : (v > 60 ? 60 : v);
}

static int meter_fall(int shown, int now)        /* rise at once, fall gently (no flicker between syllables) */
{
    return now >= shown ? now : (shown - now > 6 ? shown - 6 : now);
}

static void set_text_if(HWND c, const wchar_t *t)
{
    wchar_t cur[300];
    GetWindowTextW(c, cur, 300);
    if (wcscmp(cur, t)) {
        SetWindowTextW(c, t);
        InvalidateRect(c, NULL, FALSE);
    }
}

static void invalidate_l(const RECT *l)          /* a logical rectangle of the main window */
{
    RECT r = rect_s(l->left, l->top, l->right - l->left, l->bottom - l->top);
    InvalidateRect(s_wnd, &r, FALSE);
}

static void update_status(void)
{
    me_status_t st;
    me_get_status(&st);
    if (s_connected && !me_running()) {          /* the engine stopped by itself (socket, codec) */
        s_connected = false;
        set_enabled_fields(true);
    }
    wchar_t t[300];
    if (!s_connected) {
        wcscpy(t, L"未接続");
    } else if (st.tx) {
        swprintf(t, 300, L"● 送信中  %.1f 秒", st.tx_seconds);
    } else if (st.link == ML_UP) {
        if (st.rx) {
            swprintf(t, 300, L"受信中  %hs", st.rx_call);
        } else if (st.busy) {
            wcscpy(t, L"他局が送信中");
        } else if (!strcmp(st.reflector, "RADIO")) {
            wcscpy(t, L"無線機  待受");
        } else if (st.radio_up) {
            swprintf(t, 300, L"中継中  %hs", st.reflector[0] ? st.reflector : "");
        } else if (st.reflector[0]) {
            swprintf(t, 300, L"接続中  %hs", st.reflector);
        } else {
            wcscpy(t, L"接続中（待受）");
        }
    } else if (st.link == ML_OFF && st.radio_up) {
        wcscpy(t, L"中継  リフレクター未接続");
    } else if (st.link == ML_REFUSED) {
        wcscpy(t, L"接続を断られました（コールサインかモジュールを確認）");
    } else {
        wcscpy(t, L"接続しています …");
    }
    set_text_if(ctl(ID_STATUS), t);
    set_text_if(ctl(ID_CONNECT), s_connected ? L"切断" : L"接続");
    if (st.rx) {
        swprintf(t, 300, L"%hs → %hs   Codec 2 %hs   欠落 %u %%", st.rx_call, st.rx_dest, st.rx_type, st.rx_lost_pct);
    } else if (s_connected && st.link == ML_UP) {
        wcscpy(t, L"F2 でも送信できます");
    } else {
        t[0] = 0;
    }
    set_text_if(ctl(ID_RXINFO), t);

    HWND ptt = ctl(ID_PTT);
    bool tx = s_connected && st.tx;
    if ((GetPropW(ptt, L"tx") != NULL) != tx) {
        if (tx) {
            SetPropW(ptt, L"tx", (HANDLE)1);
        } else {
            RemovePropW(ptt, L"tx");
        }
        InvalidateRect(ptt, NULL, FALSE);
        InvalidateRect(ctl(ID_STATUS), NULL, FALSE);
    }
    bool can = s_connected && st.link == ML_UP;
    if ((IsWindowEnabled(ptt) != 0) != can) {
        EnableWindow(ptt, can);
    }
    set_text_if(ptt, tx ? L"送信をやめる（F2）" : L"送信 PTT（F2）");

    int mp = meter_fall(s_mic_pos, tx ? bar_pos(st.mic_dbfs) : 0);   /* only what is sent / heard */
    int rp = meter_fall(s_rx_pos, s_connected && st.rx ? bar_pos(st.rx_dbfs) : 0);
    if (mp != s_mic_pos || rp != s_rx_pos) {
        s_mic_pos = mp;
        s_rx_pos = rp;
        invalidate_l(&METER_R);
    }

    char top[40] = "";
    if (st.heard_n) {
        snprintf(top, sizeof(top), "%s%s", st.heard[0].time, st.heard[0].call);
    }
    if (st.heard_n != s_heard_shown || strcmp(top, s_heard_top)) {
        HWND lb = ctl(ID_HEARD);
        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < st.heard_n; ++i) {
            const me_heard_t *h = &st.heard[i];
            swprintf(t, 300, L"%.5hs %-9hs %4.1f秒  → %hs  %hs", h->time, h->call, h->seconds, h->dest, h->type);
            SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)t);
        }
        SendMessageW(lb, LB_SETHORIZONTALEXTENT, st.heard_n ? S(400) : 0, 0);   /* destination and mode at the right */
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, NULL, TRUE);
        s_heard_shown = st.heard_n;
        snprintf(s_heard_top, sizeof(s_heard_top), "%s", top);
    }

    summary_t sum;
    make_summary(&sum, &st);
    if (memcmp(&sum, &s_sum, sizeof(sum)) != 0) {
        s_sum = sum;
        invalidate_l(&HERO_R);
        invalidate_l(&INFO_R);
        invalidate_l(&LEVEL_R);
    }
}

/* ---------------------------------------------------------------- main window: controls */
static void create_main(void)
{
    s_parent = s_wnd;
    s_cur_bg = C_BG;
    button(ID_PARROT, L"パロットで試す", K_BUTTON, 609, 18, 130, 36);
    button(ID_RADIOSET, L"無線機の設定", K_BUTTON, 749, 18, 110, 36);
    button(ID_CONNECT, L"接続", K_BUTTON, 869, 18, 73, 36);

    /* left card: where to */
    s_cur_bg = C_CARD;
    int y = FORM_R.top + 12 + 22;
    label(L"モード", 34, y, 78);
    HWND md = combo(ID_MODE, 114, y, 227, CBS_DROPDOWNLIST);
    SendMessageW(md, CB_ADDSTRING, 0, (LPARAM)L"リフレクター（インターネット）");
    SendMessageW(md, CB_ADDSTRING, 0, (LPARAM)L"無線機（サウンドカード）");
    SendMessageW(md, CB_ADDSTRING, 0, (LPARAM)L"中継（無線機 ⇔ リフレクター）");
    SendMessageW(md, CB_SETCURSEL, 0, 0);
    SendMessageW(md, CB_SETDROPPEDWIDTH, S(260), 0);
    y += 36;
    label(L"リフレクター", 34, y, 78);
    HWND rf = combo(ID_REFL, 114, y, 159, CBS_DROPDOWNLIST);
    SendMessageW(rf, CB_SETDROPPEDWIDTH, S(560), 0);
    HWND mo = combo(ID_MODULE, 279, y, 62, CBS_DROPDOWNLIST);   /* the module, right of the reflector */
    for (int i = 0; i < 26; ++i) {
        wchar_t m[2] = { (wchar_t)(L'A' + i), 0 };
        SendMessageW(mo, CB_ADDSTRING, 0, (LPARAM)m);
    }
    y += 36;
    HWND ad = button(ID_ADD, L"追加", K_BUTTON, 114, y + 3, 50, 26);
    HWND dl = button(ID_DEL, L"削除", K_BUTTON, 170, y + 3, 50, 26);
    note(L"一覧へ（hosts フォルダー）", 228, y + 9, 113, 18, -1);
    SendMessageW(ad, WM_SETFONT, (WPARAM)s_small, TRUE);
    SendMessageW(dl, WM_SETFONT, (WPARAM)s_small, TRUE);
    y += 36;
    label(L"ホスト", 34, y, 78);
    field(ID_HOST, 114, y, 153, 127, false, false);
    field(ID_PORT, 273, y, 68, 5, false, false);
    SetWindowTextW(ctl(ID_PORT), L"17000");

    /* middle card: this station */
    y = CONN_R.top + 12 + 22;
    label(L"コールサイン", 387, y, 74);
    field(ID_CALL, 463, y, 120, 9, true, false);
    y += 36;
    label(L"宛先", 387, y, 74);
    field(ID_DEST, 463, y, 120, 9, true, false);
    SetWindowTextW(ctl(ID_DEST), L"@ALL");
    y += 36;
    label(L"マイク", 387, y, 74);
    HWND mc = combo(ID_MIC, 463, y, 178, CBS_DROPDOWNLIST);
    SendMessageW(mc, CB_SETDROPPEDWIDTH, S(320), 0);
    y += 36;
    label(L"スピーカー", 387, y, 74);              /* where the received voice plays */
    HWND sp = combo(ID_SPK, 463, y, 178, CBS_DROPDOWNLIST);
    SendMessageW(sp, CB_SETDROPPEDWIDTH, S(320), 0);
    static const int MONO[] = { ID_HOST, ID_PORT, ID_CALL, ID_DEST };
    for (size_t i = 0; i < sizeof(MONO) / sizeof(MONO[0]); ++i) {
        SendMessageW(ctl(MONO[i]), WM_SETFONT, (WPARAM)s_mono, TRUE);
    }

    /* under the two cards: what the fields take */
    s_cur_bg = C_BG;
    HWND ch = add(L"STATIC", L"コールサイン・宛先は 9 文字まで", SS_RIGHT | SS_NOPREFIX, 440, FORM_R.bottom + 5, 214, 18, -1);
    SendMessageW(ch, WM_SETFONT, (WPARAM)s_small, TRUE);
    set_color(ch, L"fg", C_MUTED);

    /* last heard (green, as on the display; in the level card) and the log (a black panel) */
    s_cur_bg = C_CARD;
    HWND hd = add(L"LISTBOX", L"", WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOSEL, HEARD_R.left + 14,
                  HEARD_R.top + 24, HEARD_R.right - HEARD_R.left - 22, HEARD_R.bottom - HEARD_R.top - 24, ID_HEARD);
    set_color(hd, L"fg", C_GREEN);
    SendMessageW(hd, WM_SETFONT, (WPARAM)s_mono, TRUE);
    dark_control(hd, L"DarkMode_Explorer");
    s_cur_bg = C_PANEL;
    HWND lg = add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, LOG_R.left + 16, LOG_R.top + 30,
                  LOG_R.right - LOG_R.left - 24, LOG_R.bottom - LOG_R.top - 38, ID_LOG);
    SetPropW(lg, L"panel", (HANDLE)1);
    set_color(lg, L"fg", C_LABEL);
    SendMessageW(lg, WM_SETFONT, (WPARAM)s_mono, TRUE);
    dark_control(lg, L"DarkMode_Explorer");

    /* the PTT key, the state beside it; recordings at the right */
    s_cur_bg = C_BG;
    HWND ptt = button(ID_PTT, L"送信 PTT（F2）", K_PTT, 18, 502, 318, 88);
    SendMessageW(ptt, WM_SETFONT, (WPARAM)s_ptt, TRUE);
    EnableWindow(ptt, FALSE);
    HWND st = add(L"STATIC", L"未接続", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 358, 528, 300, 26, ID_STATUS);
    SendMessageW(st, WM_SETFONT, (WPARAM)s_big, TRUE);
    note(L"", 358, 558, 300, 34, ID_RXINFO);
    toggle(ID_SAVE, L"受信した通話を recordings に保存", 676, 534, 266);
    HWND nn = toggle(ID_NEURAL, L"ニューラル音声で受信（FARGAN）", 676, 564, 266);   /* switchable during a call */
    if (!me_neural_available()) {
        SetWindowTextW(nn, L"ニューラル音声（このビルドにはありません）");
        EnableWindow(nn, FALSE);
    }
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT res;
    if (theme_message(h, msg, wp, lp, &res)) {
        return res;
    }
    switch (msg) {
    case WM_PAINT:
        paint_buffered(h, &s_main_cards, main_extra);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_REFL:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                pick_reflector();
            }
            return 0;
        case ID_CONNECT:
            do_connect();
            update_status();
            return 0;
        case ID_PTT:
            toggle_ptt();
            return 0;
        case ID_PARROT:
            toggle_parrot();
            return 0;
        case ID_ADD:
            add_reflector();
            return 0;
        case ID_DEL:
            delete_reflector();
            return 0;
        case ID_RADIOSET:
            radio_settings();
            return 0;
        case ID_NEURAL:                          /* the switch has flipped already (theme_message) */
            me_set_neural(tg_get(ctl(ID_NEURAL)));
            append_logw(tg_get(ctl(ID_NEURAL)) ? L"受信音声: ニューラル（FARGAN）" : L"受信音声: 従来の Codec 2");
            return 0;
        }
        break;
    case WM_TIMER:
        update_status();
        return 0;
    case WM_LOGLINE:
        append_log((const char *)lp);
        free((void *)lp);
        return 0;
    case WM_CLOSE:
        if (s_connected) {
            me_stop();
        }
        parrot_stop();
        save_settings();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HFONT make_font(const LOGFONTW *base, int px, int weight)
{
    LOGFONTW f = *base;
    f.lfHeight = -S(px);
    f.lfWeight = weight;
    f.lfQuality = CLEARTYPE_QUALITY;
    return CreateFontIndirectW(&f);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)inst;
    (void)prev;
    (void)cmd;
    SetProcessDPIAware();
    HDC dc = GetDC(NULL);
    s_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    dark_init();
    gdiplus_init();

    GetModuleFileNameW(NULL, s_dir, MAX_PATH);
    wchar_t *slash = wcsrchr(s_dir, L'\\');
    if (slash) {
        *slash = 0;
    }
    swprintf(s_ini, MAX_PATH, L"%ls\\m17_pc.ini", s_dir);

    NONCLIENTMETRICSW ncm;
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    s_font = make_font(&ncm.lfMessageFont, 13, FW_NORMAL);
    s_small = make_font(&ncm.lfMessageFont, 12, FW_NORMAL);
    s_val = make_font(&ncm.lfMessageFont, 15, FW_MEDIUM);
    s_big = make_font(&ncm.lfMessageFont, 17, FW_SEMIBOLD);
    s_ptt = make_font(&ncm.lfMessageFont, 25, FW_BOLD);
    {   /* the display's own face: fixed pitch, the big line bold italic */
        LOGFONTW mono = ncm.lfMessageFont;
        wcscpy(mono.lfFaceName, L"Consolas");
        mono.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
        s_mono = make_font(&mono, 14, FW_NORMAL);
        mono.lfItalic = TRUE;
        s_hero = make_font(&mono, 44, FW_BOLD);
    }

    s_wnd = make_window(L"m17_pc", wnd_proc, L"m17_pc  -  M17（Codec 2）  リフレクター／無線機",
                        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, MAIN_W, MAIN_H, NULL, CW_USEDEFAULT,
                        CW_USEDEFAULT);
    create_main();
    load_reflectors();
    load_settings();
    fill_reflectors();
    if (!s_refl_n) {
        append_log("[W] no reflectors in hosts\\M17Hosts.txt: type the host yourself");
    } else {
        char line[96];
        snprintf(line, sizeof(line), "%d reflectors in hosts\\M17Hosts.txt", s_refl_n);
        append_log(line);
    }
    update_status();
    SetTimer(s_wnd, ID_TIMER, 100, NULL);
    ShowWindow(s_wnd, show);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_F2 && !(m.lParam & 0x40000000)) {
            toggle_ptt();                         /* F2 anywhere in the program (key repeat ignored) */
            continue;
        }
        if (!IsDialogMessageW(s_wnd, &m)) {       /* Tab between the controls */
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return 0;
}
