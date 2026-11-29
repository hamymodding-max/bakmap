/* statusbar.c - the shared tool-window status bar (Tool UI rework phase 1, 2026-10-29).

   One owner-drawn child window class "BakStatusBar", placed at the top of EVERY tool window
   (NPC Director, emote picker, map editor, mesh browser, usable browser). It draws the text Lua
   pushes into text slot 22 (bak.ToolStatusPush):
     line 1  DEV on | EDIT on (keys live) | EDIT STAGE x | STORY y (auto)
     line 2  PERSON p | HUB h > block | CAST c
     line 3  ARMED: ...   (only while something is armed; drawn RED, with a clickable [x] that sends
                           `bak_npc_linkprop off`)
   It polls the slot itself (200 ms), so a window only has to create it and give it a rectangle.
   bak_statusbar_busy() is called by every window's command helper when the queue is full: the bar
   then shows "busy - click again" for 2 s. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "bak_palette.h"
#include "bak_theme.h"

#define SB_TIMER 7701
static volatile DWORD g_busyUntil = 0;
static volatile DWORD g_noteUntil = 0;     /* C-side notice (e.g. "press again to ..."), 6 s */
static char g_note[120];
static int g_registered = 0;

void bak_statusbar_busy(void) { g_busyUntil = GetTickCount() + 2000; }
void bak_statusbar_notice(const char* msg)
{
    strncpy(g_note, msg ? msg : "", sizeof(g_note) - 1); g_note[sizeof(g_note) - 1] = 0;
    g_noteUntil = GetTickCount() + 6000;
}
/* line 3 starting with "! " is a Lua-side notice (confirm prompt): amber, no [x] */
static int SbArmed(const char* l3) { return l3 && l3[0] && l3[0] != '!'; }

typedef struct { int rev; int busy; int note; char text[1024]; HFONT font; HFONT fontB; } SBState;

static void SbLines(const char* t, char out[3][400])
{
    int n = 0;
    out[0][0] = out[1][0] = out[2][0] = 0;
    while (*t && n < 3) {
        int k = 0;
        while (*t && *t != '\n' && *t != '\r') { if (k < 399) out[n][k++] = *t; t++; }
        out[n][k] = 0;
        while (*t == '\n' || *t == '\r') t++;
        n++;
    }
}

/* Fit one status line into maxW pixels by ellipsizing the MIDDLE of its longest identifier-like word
   (hub / stage / cast names), so the tail of the line (CAST ..., 08-18, ...) stays readable. */
#define SB_ELL ((char)0x85)      /* cp1252 ellipsis */
static void SbFit(HDC dc, char* line, int maxW)
{
    for (int guard = 0; guard < 80; guard++) {
        SIZE sz;
        GetTextExtentPoint32A(dc, line, (int)strlen(line), &sz);
        if (sz.cx <= maxW) return;
        int best = -1, bestLen = 0, n = (int)strlen(line);
        for (int i = 0; i < n; ) {
            if (line[i] == ' ') { i++; continue; }
            int j = i; while (j < n && line[j] != ' ') j++;
            if (j - i > bestLen) { bestLen = j - i; best = i; }
            i = j;
        }
        if (best < 0 || bestLen < 9) return;                 /* nothing sensible left to shorten: caller end-ellipsizes */
        char* w = line + best;
        int mid = bestLen / 2;
        int hasEl = 0;
        for (int k = 0; k < bestLen; k++) if (w[k] == SB_ELL) hasEl = k;
        if (hasEl) mid = hasEl;                              /* keep shrinking around the existing marker */
        if (hasEl) {                                         /* drop one char on the longer side */
            if (hasEl >= bestLen - 1 - hasEl) { memmove(w + hasEl - 1, w + hasEl, strlen(w + hasEl) + 1); }
            else                              { memmove(w + hasEl + 1, w + hasEl + 2, strlen(w + hasEl + 2) + 1); }
        } else {
            w[mid] = SB_ELL;                                    /* first cut: put the marker in the middle */
            memmove(w + mid + 1, w + mid + 2, strlen(w + mid + 2) + 1);
        }
    }
}

static int SbDpi(HWND h)
{
    HDC dc = GetDC(h);
    int d = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(h, dc);
    return d > 0 ? d : 96;
}

static RECT SbXRect(HWND h)
{
    RECT rc; GetClientRect(h, &rc);
    int s = SbDpi(h);
    RECT r;
    int lh = (rc.bottom - rc.top) / 3;
    r.right = rc.right - 2; r.left = r.right - MulDiv(30, s, 96);
    r.top = rc.top + lh * 2 + 1; r.bottom = rc.top + lh * 3 - 1;
    return r;
}

/* row 1: the [story] button, shown while the edit stage is only a PREVIEW (line 1 contains "PREVIEW") */
static RECT SbSRect(HWND h)
{
    RECT rc; GetClientRect(h, &rc);
    int s = SbDpi(h);
    RECT r;
    int lh = (rc.bottom - rc.top) / 3;
    r.right = rc.right - 2; r.left = r.right - MulDiv(54, s, 96);
    r.top = rc.top + 1; r.bottom = rc.top + lh - 1;
    return r;
}

static int SbPreview(const char* line1) { return line1 && strstr(line1, "PREVIEW") != NULL; }

static LRESULT CALLBACK SbProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    SBState* st = (SBState*)GetWindowLongPtrA(h, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        st = (SBState*)calloc(1, sizeof(SBState));
        st->rev = -1;
        int s = SbDpi(h);
        st->font  = bt_font(BT_PX_STATUS, s, 0);
        st->fontB = bt_font(BT_PX_STATUS, s, 1);
        SetWindowLongPtrA(h, GWLP_USERDATA, (LONG_PTR)st);
        SetTimer(h, SB_TIMER, 200, NULL);
        return 0;
    }
    case WM_TIMER: {
        if (!st) return 0;
        int rev = 0;
        const char* t = bak_core_status_text(&rev);
        DWORD b = g_busyUntil;
        int busyNow = (b && (int)(b - GetTickCount()) > 0);
        DWORD nu = g_noteUntil;
        int noteNow = (nu && (int)(nu - GetTickCount()) > 0);
        if (rev != st->rev || busyNow != st->busy || noteNow != st->note) {
            st->rev = rev;
            st->busy = busyNow;
            st->note = noteNow;
            strncpy(st->text, t ? t : "", sizeof(st->text) - 1);
            st->text[sizeof(st->text) - 1] = 0;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        char ln[3][400];
        SbLines(st ? st->text : "", ln);
        int lh = (rc.bottom - rc.top) / 3;
        int pad = 6;
        HBRUSH bg = CreateSolidBrush(BT_PANEL);
        FillRect(dc, &rc, bg);
        DeleteObject(bg);
        SetBkMode(dc, TRANSPARENT);
        HFONT old = (HFONT)SelectObject(dc, st ? st->font : GetStockObject(DEFAULT_GUI_FONT));
        int prev = SbPreview(ln[0]);
        if (prev) {                               // edit stage != story stage: amber row + [story] button
            RECT r1 = { rc.left, rc.top, rc.right, rc.top + lh };
            HBRUSH pb = CreateSolidBrush(RGB(84, 56, 8));
            FillRect(dc, &r1, pb); DeleteObject(pb);
            RECT sr = SbSRect(h);
            HBRUSH sb = CreateSolidBrush(RGB(214, 140, 20));
            FillRect(dc, &sr, sb); DeleteObject(sb);
            SetTextColor(dc, RGB(30, 20, 0));
            if (st) SelectObject(dc, st->fontB);
            DrawTextA(dc, "[story]", -1, &sr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
            if (st) SelectObject(dc, st->font);
        }
        for (int i = 0; i < 2; i++) {
            RECT r = { rc.left + pad, rc.top + lh * i, rc.right - pad - ((prev && i == 0) ? MulDiv(58, SbDpi(h), 96) : 0), rc.top + lh * (i + 1) };
            SetTextColor(dc, (prev && i == 0) ? RGB(255, 190, 80) : (i == 0 ? BT_TEXT : RGB(232, 190, 96)));
            if (!ln[i][0]) { DrawTextA(dc, i == 0 ? "(waiting for the mod...)" : "", -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS); continue; }
            SbFit(dc, ln[i], r.right - r.left - 2);
            DrawTextA(dc, ln[i], -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        // row 3: ARMED (red) or the busy hint (amber)
        RECT r3 = { rc.left, rc.top + lh * 2, rc.right, rc.bottom };
        int busy = (g_busyUntil && (int)(g_busyUntil - GetTickCount()) > 0);
        DWORD nu = g_noteUntil;
        int noteC = (nu && (int)(nu - GetTickCount()) > 0);
        if (SbArmed(ln[2])) {
            HBRUSH rb = CreateSolidBrush(RGB(120, 20, 24));
            FillRect(dc, &r3, rb); DeleteObject(rb);
            if (st) SelectObject(dc, st->fontB);
            SetTextColor(dc, RGB(255, 235, 235));
            RECT t3 = { r3.left + pad, r3.top, r3.right - MulDiv(36, SbDpi(h), 96), r3.bottom };
            DrawTextA(dc, ln[2], -1, &t3, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            RECT xr = SbXRect(h);
            HBRUSH xb = CreateSolidBrush(RGB(200, 50, 50));
            FillRect(dc, &xr, xb); DeleteObject(xb);
            SetTextColor(dc, RGB(255, 255, 255));
            DrawTextA(dc, "[x]", -1, &xr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        } else if (busy || noteC || ln[2][0] == '!') {
            HBRUSH ab = CreateSolidBrush(RGB(110, 80, 10));
            FillRect(dc, &r3, ab); DeleteObject(ab);
            if (st) SelectObject(dc, st->fontB);
            SetTextColor(dc, RGB(255, 225, 140));
            RECT t3 = { r3.left + pad, r3.top, r3.right - pad, r3.bottom };
            const char* msg = busy ? "busy - click again" : (noteC ? g_note : (ln[2] + 1 + (ln[2][1] == ' ')));
            DrawTextA(dc, msg, -1, &t3, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (busy && SbArmed(ln[2])) {   // armed AND busy: hint on row 2's right edge
            RECT t2 = { rc.left + pad, rc.top + lh, rc.right - pad, rc.top + lh * 2 };
            if (st) SelectObject(dc, st->fontB);
            SetTextColor(dc, RGB(255, 225, 140));
            DrawTextA(dc, "busy - click again", -1, &t2, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
        }
        SelectObject(dc, old);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!st) return 0;
        char ln[3][400]; SbLines(st->text, ln);
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        if (SbPreview(ln[0])) {
            RECT sr = SbSRect(h);
            if (PtInRect(&sr, p)) {
                if (!bak_core_enqueue_cmd("bak_npc_stage_back")) bak_statusbar_busy();
                st->rev = -1;
                return 0;
            }
        }
        if (!SbArmed(ln[2])) return 0;
        RECT xr = SbXRect(h);
        if (PtInRect(&xr, p)) {
            if (!bak_core_enqueue_cmd("bak_npc_linkprop off")) bak_statusbar_busy();
            st->rev = -1;   // repaint with fresh text soon
        }
        return 0;
    }
    case WM_NCHITTEST: {
        // only the [x] pill is clickable; the rest lets the parent decide (drag by the top strip)
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        ScreenToClient(h, &p);
        char ln[3][400]; SbLines(st ? st->text : "", ln);
        RECT xr = SbXRect(h);
        RECT sr = SbSRect(h);
        if (SbPreview(ln[0]) && PtInRect(&sr, p)) return HTCLIENT;
        return (SbArmed(ln[2]) && PtInRect(&xr, p)) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_DESTROY:
        KillTimer(h, SB_TIMER);
        if (st) {
            if (st->font) DeleteObject(st->font);
            if (st->fontB) DeleteObject(st->fontB);
            free(st);
            SetWindowLongPtrA(h, GWLP_USERDATA, 0);
        }
        return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

HWND bak_statusbar_create(HWND parent, HINSTANCE hi, int id)
{
    if (!g_registered) {
        WNDCLASSA wc; memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = SbProc; wc.hInstance = hi; wc.lpszClassName = "BakStatusBar";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        g_registered = 1;
    }
    return CreateWindowExA(0, "BakStatusBar", "", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, hi, NULL);
}

/* height of the bar for a DPI-scaled window: three 17 px rows */
int bak_statusbar_height(HWND any)
{
    return MulDiv(51, SbDpi(any), 96);
}
