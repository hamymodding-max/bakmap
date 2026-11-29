/* bak_theme.h - one dark/gold look for all five bakMap tool windows (visual pass 2026-10-29).

   Header-only (static functions), included by palette_npc.c, palette.c, browser.c, browser_usable.c,
   statusbar.c. Provides:
     colours            BT_*
     owner-drawn button bt_btn_attach() + bt_draw_button()     (hover / pressed / ACTIVE = gold / danger = red border)
     owner-drawn list   bt_draw_list() + bt_measure() + bt_list_extent()
                        rows starting "> " or "* " (Lua-selected item) are drawn highlighted, text otherwise unchanged;
                        horizontal scrollbar only appears when a row really overflows
     captions           bt_draw_caption()  dim UPPERCASE label + thin line (+ right-aligned "filter" tag when the row has a filter box)
     list filter        BtFlt: substring filter that keeps the real (Lua) row index
     persistence        bt_ui_load()/bt_ui_save()  size + position in bak_ui.ini next to the DLL
     scrollbars         bt_dark()  DarkMode_Explorer theme                                             */
#pragma once
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comctl32.lib")

#ifndef SS_CENTERYIMAGE
#define SS_CENTERYIMAGE 0x00000200L
#endif
#ifndef SS_ENDELLIPSIS
#define SS_ENDELLIPSIS 0x00004000L
#endif
#define BT_BG        RGB(32, 33, 39)     /* window                                   */
#define BT_PANEL     RGB(20, 21, 25)     /* lists, edits, cards                      */
#define BT_PANEL2    RGB(27, 28, 33)     /* zebra row                                */
#define BT_BTN       RGB(54, 56, 66)
#define BT_BTN_HOT   RGB(72, 75, 88)
#define BT_BTN_DOWN  RGB(40, 41, 49)
#define BT_BORDER    RGB(90, 93, 106)
#define BT_GOLD      RGB(222, 168, 44)   /* accent: active workspace / sub-page / mode */
#define BT_GOLD_HI   RGB(246, 200, 92)
#define BT_GOLD_DK   RGB(26, 19, 4)      /* text on gold                             */
#define BT_SEL       RGB(132, 98, 26)    /* selected list row                        */
#define BT_MARKBG    RGB(52, 44, 22)     /* Lua-selected row                         */
#define BT_TEXT      RGB(226, 228, 236)
#define BT_DIM       RGB(142, 146, 160)
#define BT_RED       RGB(214, 76, 76)
#define BT_GREEN     RGB(140, 220, 160)
#define BT_LINE      RGB(62, 64, 74)

/* ---- one type scale for every tool window (px at 96 dpi; scale with the window's dpi) ------------------- */
#define BT_PX_BODY    13      /* buttons, lists, edits, captions */
#define BT_PX_TITLE   16      /* window title strip              */
#define BT_PX_STATUS  12      /* shared status bar               */
static __inline HFONT bt_font(int px, int dpi, int bold)
{
    return CreateFontA(-MulDiv(px, dpi > 0 ? dpi : 96, 96), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
}

static __inline void bt_fill(HDC dc, const RECT* r, COLORREF c)
{
    SetBkColor(dc, c);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, r, NULL, 0, NULL);
}
static __inline void bt_frame(HDC dc, const RECT* r, COLORREF c)
{
    RECT t;
    t = *r; t.bottom = t.top + 1;    bt_fill(dc, &t, c);
    t = *r; t.top = t.bottom - 1;    bt_fill(dc, &t, c);
    t = *r; t.right = t.left + 1;    bt_fill(dc, &t, c);
    t = *r; t.left = t.right - 1;    bt_fill(dc, &t, c);
}
static __inline int bt_dpiX(HWND h)
{
    HDC dc = GetDC(h); int d = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(h, dc);
    return d > 0 ? d : 96;
}

/* ---- scrollbars / edit borders ------------------------------------------------------------------ */
static __inline void bt_dark(HWND c, int edit)
{
    if (c) SetWindowTheme(c, edit ? L"DarkMode_CFD" : L"DarkMode_Explorer", NULL);
}

/* ---- buttons -------------------------------------------------------------------------------------- */
static LRESULT CALLBACK bt_btn_sub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id; (void)ref;
    switch (m) {
    case WM_MOUSEMOVE:
        if (!GetPropA(h, "bt_hot")) {
            TRACKMOUSEEVENT t; t.cbSize = sizeof(t); t.dwFlags = TME_LEAVE; t.hwndTrack = h; t.dwHoverTime = 0;
            SetPropA(h, "bt_hot", (HANDLE)1);
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        RemovePropA(h, "bt_hot");
        InvalidateRect(h, NULL, FALSE);
        break;
    case WM_NCDESTROY:
        RemovePropA(h, "bt_hot"); RemovePropA(h, "bt_red"); RemovePropA(h, "bt_act");
        RemoveWindowSubclass(h, bt_btn_sub, 1);
        break;
    }
    return DefSubclassProc(h, m, w, l);
}
/* make an existing BUTTON owner-drawn (+hover); danger = red border */
static __inline void bt_btn_attach(HWND b, int danger)
{
    if (!b) return;
    SetWindowLongA(b, GWL_STYLE, (GetWindowLongA(b, GWL_STYLE) & ~0xF) | BS_OWNERDRAW | WS_CLIPSIBLINGS);
    if (danger) SetPropA(b, "bt_red", (HANDLE)1);
    SetWindowSubclass(b, bt_btn_sub, 1, 0);
}
/* explicit ACTIVE state (workspace / sub-page / mode buttons) */
static __inline void bt_btn_active(HWND b, int on)
{
    if (!b) return;
    int cur = GetPropA(b, "bt_act") != NULL;
    if (on == cur) return;
    if (on) SetPropA(b, "bt_act", (HANDLE)1); else RemovePropA(b, "bt_act");
    InvalidateRect(b, NULL, FALSE);
}

static void bt_draw_button(const DRAWITEMSTRUCT* di, HFONT f, HFONT fb)
{
    HDC dc = di->hDC; RECT r = di->rcItem;
    char t[256] = { 0 }, tmp[256];
    GetWindowTextA(di->hwndItem, t, sizeof(t) - 1);
    const char* s = t; int active = GetPropA(di->hwndItem, "bt_act") != NULL;
    size_t n = strlen(t);
    if (n > 4 && t[0] == '>' && t[1] == ' ' && t[n - 1] == '<' && t[n - 2] == ' ') {   /* "> text <" marker from Lua / C */
        memcpy(tmp, t + 2, n - 4); tmp[n - 4] = 0; s = tmp; active = 1;
    } else if (n > 2 && t[0] == '*' && t[1] == ' ') { s = t + 2; active = 1; }
    while (*s == ' ') s++;
    int down = (di->itemState & ODS_SELECTED) != 0, dis = (di->itemState & ODS_DISABLED) != 0;
    int hot = GetPropA(di->hwndItem, "bt_hot") != NULL, red = GetPropA(di->hwndItem, "bt_red") != NULL;
    COLORREF bg = active ? (down ? BT_GOLD_HI : BT_GOLD) : down ? BT_BTN_DOWN : hot ? BT_BTN_HOT : BT_BTN;
    COLORREF bd = active ? BT_GOLD_HI : red ? BT_RED : hot ? RGB(130, 134, 150) : BT_BORDER;
    COLORREF fg = active ? BT_GOLD_DK : dis ? BT_DIM : red ? RGB(255, 190, 190) : BT_TEXT;
    bt_fill(dc, &r, bg);
    bt_frame(dc, &r, bd);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fg);
    HFONT old = (HFONT)SelectObject(dc, active && fb ? fb : f);
    RECT tr = r; tr.left += 5; tr.right -= 5;
    if (down) OffsetRect(&tr, 1, 1);
    DrawTextA(dc, s, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}

/* ---- captions (SS_OWNERDRAW statics) --------------------------------------------------------------- */
static void bt_draw_caption(const DRAWITEMSTRUCT* di, HFONT f)
{
    HDC dc = di->hDC; RECT r = di->rcItem;
    char t[200] = { 0 };
    GetWindowTextA(di->hwndItem, t, sizeof(t) - 1);
    for (char* q = t; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
    bt_fill(dc, &r, BT_BG);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, BT_DIM);
    HFONT old = (HFONT)SelectObject(dc, f);
    int fw = (int)(INT_PTR)GetPropA(di->hwndItem, "bt_fw");          /* the filter edit sits right of this caption: draw the "FILTER" tag */
    RECT lim = r;
    int tagw = 0;
    if (fw) {
        SIZE sz; GetTextExtentPoint32A(dc, "FILTER", 6, &sz); tagw = sz.cx + 10;
    }
    RECT tr = lim; tr.right -= tagw;
    RECT calc = tr; DrawTextA(dc, t, -1, &calc, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    int tw = calc.right - calc.left; if (tw > tr.right - tr.left) tw = tr.right - tr.left;
    DrawTextA(dc, t, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    int my = (r.top + r.bottom) / 2;
    RECT ln = { r.left + tw + 8, my, lim.right - tagw, my + 1 };
    if (ln.right > ln.left + 4) bt_fill(dc, &ln, BT_LINE);
    if (fw) {
        RECT tg = { lim.right - tagw + 4, r.top, lim.right, r.bottom };
        DrawTextA(dc, "FILTER", -1, &tg, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }
    SelectObject(dc, old);
}

/* ---- lists ------------------------------------------------------------------------------------------ */
/* row text -> displayed text (skips the 2-char "> " / "* " / "  " Lua prefix); *mark = Lua-selected row */
static __inline const char* bt_row_text(const char* t, int* mark)
{
    *mark = 0;
    if ((t[0] == '>' || t[0] == '*') && t[1] == ' ') { *mark = 1; return t + 2; }
    if (t[0] == ' ' && t[1] == ' ') return t + 2;
    return t;
}
static __inline void bt_measure(MEASUREITEMSTRUCT* m, int h) { m->itemHeight = h; }

/* Move/size a child; a LISTBOX gets its height snapped DOWN to whole rows (+ room for the horizontal scrollbar,
   so it can never hide the last row). Returns the height actually used. */
static __inline int bt_move(HWND c, int x, int y, int w, int h)
{
    if (!c) return h;
    char cls[16] = { 0 };
    GetClassNameA(c, cls, sizeof(cls));
    if (!lstrcmpiA(cls, "ListBox")) {
        int rh = (int)SendMessageA(c, LB_GETITEMHEIGHT, 0, 0);
        if (rh > 0) {
            int hs = GetSystemMetricsForDpi(SM_CYHSCROLL, bt_dpiX(c));
            int fixed = hs + 2;
            int n = (h - fixed) / rh;
            if (n < 1) n = 1;
            h = n * rh + fixed;
        }
    }
    MoveWindow(c, x, y, w, h, TRUE);
    return h;
}
/* the height bt_move() would use for `rows` whole rows */
static __inline int bt_list_h(int rowh, int rows, int dpi) { return rows * rowh + GetSystemMetricsForDpi(SM_CYHSCROLL, dpi) + 2; }


static void bt_draw_list(const DRAWITEMSTRUCT* di, HFONT f, HFONT fb)
{
    if ((int)di->itemID < 0) { bt_fill(di->hDC, &di->rcItem, BT_PANEL); return; }
    HDC dc = di->hDC; RECT r = di->rcItem;
    char t[640] = { 0 };
    LRESULT n = SendMessageA(di->hwndItem, LB_GETTEXTLEN, di->itemID, 0);
    if (n < 0 || n >= (LRESULT)sizeof(t)) n = 0;
    if (n > 0) SendMessageA(di->hwndItem, LB_GETTEXT, di->itemID, (LPARAM)t);
    int mark; const char* s = bt_row_text(t, &mark);
    int sel = (di->itemState & ODS_SELECTED) != 0;
    COLORREF bg = sel ? BT_SEL : mark ? BT_MARKBG : (di->itemID & 1) ? BT_PANEL2 : BT_PANEL;
    bt_fill(dc, &r, bg);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, sel ? RGB(255, 250, 235) : mark ? BT_GOLD_HI : BT_TEXT);
    HFONT old = (HFONT)SelectObject(dc, mark && fb ? fb : f);
    int pad = MulDiv(8, bt_dpiX(di->hwndItem), 96);
    int hs = GetScrollPos(di->hwndItem, SB_HORZ);
    RECT tr = r; tr.left = r.left + pad - hs; tr.right = tr.left + 4000;
    DrawTextA(dc, s, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
    if (mark) { RECT bar = { r.left, r.top, r.left + MulDiv(3, bt_dpiX(di->hwndItem), 96), r.bottom }; bt_fill(dc, &bar, BT_GOLD); }
    SelectObject(dc, old);
}

/* horizontal extent = widest row; the scrollbar then shows only when a row really overflows */
static void bt_list_extent(HWND lb, HFONT f, HFONT fb)
{
    HDC dc = GetDC(lb); if (!dc) return;
    int pad = MulDiv(14, GetDeviceCaps(dc, LOGPIXELSX), 96), mx = 0;
    int cnt = (int)SendMessageA(lb, LB_GETCOUNT, 0, 0);
    char t[640];
    for (int i = 0; i < cnt; i++) {
        LRESULT n = SendMessageA(lb, LB_GETTEXTLEN, i, 0);
        if (n <= 0 || n >= (LRESULT)sizeof(t)) continue;
        SendMessageA(lb, LB_GETTEXT, i, (LPARAM)t);
        int mark; const char* s = bt_row_text(t, &mark);
        HFONT old = (HFONT)SelectObject(dc, mark && fb ? fb : f);
        SIZE sz; GetTextExtentPoint32A(dc, s, (int)strlen(s), &sz);
        SelectObject(dc, old);
        if (sz.cx > mx) mx = sz.cx;
    }
    ReleaseDC(lb, dc);
    SendMessageA(lb, LB_SETHORIZONTALEXTENT, (WPARAM)(mx + pad + pad / 2 + 2), 0);
}

/* ---- list filter: substring over the full row text; keeps the original (Lua) row index ----------------- */
typedef struct {
    HWND lb, ed;
    char* buf; char** line; int n;       /* all rows of the last text, empty lines skipped (same as the old FillList) */
    int* map; int mapn;                  /* displayed row -> original row */
    char q[96];
    HFONT f, fb;
} BtFlt;

static void bt_flt_apply(BtFlt* F)
{
    if (!F->lb) return;
    int cur = (int)SendMessageA(F->lb, LB_GETCURSEL, 0, 0);
    int selOrig = (cur >= 0 && cur < F->mapn) ? F->map[cur] : -1;
    int top = (int)SendMessageA(F->lb, LB_GETTOPINDEX, 0, 0);
    SendMessageA(F->lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(F->lb, LB_RESETCONTENT, 0, 0);
    free(F->map); F->map = (int*)malloc(sizeof(int) * (F->n + 1)); F->mapn = 0;
    char lq[96]; int ql = 0;
    for (; F->q[ql] && ql < 95; ql++) lq[ql] = (F->q[ql] >= 'A' && F->q[ql] <= 'Z') ? F->q[ql] + 32 : F->q[ql];
    lq[ql] = 0;
    for (int i = 0; i < F->n; i++) {
        if (ql) {
            char low[640]; int k = 0;
            for (; F->line[i][k] && k < 639; k++) { char c = F->line[i][k]; low[k] = (c >= 'A' && c <= 'Z') ? c + 32 : c; }
            low[k] = 0;
            if (!strstr(low, lq)) continue;
        }
        SendMessageA(F->lb, LB_ADDSTRING, 0, (LPARAM)F->line[i]);
        F->map[F->mapn++] = i;
    }
    if (ql && !F->mapn) SendMessageA(F->lb, LB_ADDSTRING, 0, (LPARAM)"(no row matches the filter)");
    int cnt = (int)SendMessageA(F->lb, LB_GETCOUNT, 0, 0);
    if (selOrig >= 0) for (int k = 0; k < F->mapn; k++) if (F->map[k] == selOrig) { SendMessageA(F->lb, LB_SETCURSEL, k, 0); break; }
    if (top >= 0 && top < cnt) SendMessageA(F->lb, LB_SETTOPINDEX, top, 0);
    bt_list_extent(F->lb, F->f, F->fb);
    SendMessageA(F->lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(F->lb, NULL, TRUE);
}
static void bt_flt_set(BtFlt* F, const char* text)
{
    free(F->buf); free(F->line); F->buf = NULL; F->line = NULL; F->n = 0;
    size_t len = strlen(text);
    F->buf = (char*)malloc(len + 2); memcpy(F->buf, text, len + 1);
    int cap = 16; F->line = (char**)malloc(sizeof(char*) * cap);
    char* p = F->buf;
    while (*p) {
        char* nl = strchr(p, '\n');
        if (nl) *nl = 0;
        size_t L = strlen(p); while (L && p[L - 1] == '\r') p[--L] = 0;
        if (p[0]) {
            if (F->n == cap) { cap *= 2; F->line = (char**)realloc(F->line, sizeof(char*) * cap); }
            F->line[F->n++] = p;
        }
        if (!nl) break;
        p = nl + 1;
    }
    bt_flt_apply(F);
}
static void bt_flt_edit_changed(BtFlt* F)
{
    char q[96] = { 0 };
    GetWindowTextA(F->ed, q, sizeof(q) - 1);
    if (!strcmp(q, F->q)) return;
    strcpy(F->q, q);
    bt_flt_apply(F);
}
/* displayed row -> original row index (-1 = nothing / placeholder row) */
static __inline int bt_flt_orig(const BtFlt* F, int sel) { return (sel >= 0 && sel < F->mapn) ? F->map[sel] : -1; }

/* ---- size + position persistence: bak_ui.ini next to the DLL ------------------------------------------- */
static const char* bt_ini_path(void)
{
    static char p[MAX_PATH] = { 0 };
    if (p[0]) return p;
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&bt_ini_path, &self);
    char dir[MAX_PATH] = { 0 };
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\'); if (s) s[1] = 0;
    _snprintf(p, MAX_PATH - 1, "%sbak_ui.ini", dir);
    return p;
}
/* returns 1 and fills x,y,w,h (pixels) when a sane saved rectangle exists */
static __inline int bt_ui_load(const char* name, int* x, int* y, int* w, int* h)
{
    const char* ini = bt_ini_path();
    int W = GetPrivateProfileIntA(name, "w", 0, ini), H = GetPrivateProfileIntA(name, "h", 0, ini);
    int X = GetPrivateProfileIntA(name, "x", -32000, ini), Y = GetPrivateProfileIntA(name, "y", -32000, ini);
    if (W < 200 || H < 200 || X == -32000) return 0;
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (W > vw) W = vw;
    if (H > vh) H = vh;
    if (X < vx) X = vx;
    if (Y < vy) Y = vy;
    if (X > vx + vw - 120) X = vx + vw - W;
    if (Y > vy + vh - 80) Y = vy + vh - H;
    *x = X; *y = Y; *w = W; *h = H;
    return 1;
}
static __inline void bt_ui_save(const char* name, HWND wnd)
{
    if (!wnd || IsIconic(wnd)) return;
    RECT r; GetWindowRect(wnd, &r);
    const char* ini = bt_ini_path();
    char v[24];
    _snprintf(v, sizeof(v), "%ld", r.left);             WritePrivateProfileStringA(name, "x", v, ini);
    _snprintf(v, sizeof(v), "%ld", r.top);              WritePrivateProfileStringA(name, "y", v, ini);
    _snprintf(v, sizeof(v), "%ld", r.right - r.left);   WritePrivateProfileStringA(name, "w", v, ini);
    _snprintf(v, sizeof(v), "%ld", r.bottom - r.top);   WritePrivateProfileStringA(name, "h", v, ini);
}
/* WM_GETMINMAXINFO: sensible minimum, maximum = the whole virtual desktop */
static __inline void bt_minmax(MINMAXINFO* m, int minw, int minh)
{
    m->ptMinTrackSize.x = minw; m->ptMinTrackSize.y = minh;
    m->ptMaxTrackSize.x = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    m->ptMaxTrackSize.y = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    m->ptMaxSize.x = m->ptMaxTrackSize.x; m->ptMaxSize.y = m->ptMaxTrackSize.y;
}
