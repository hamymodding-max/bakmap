/* bakMap USABLE BROWSER - every vanilla prefab NPCs (or the player) can interact with, by category,
   with a picture of the whole set, what each activity needs, and WHAT ELSE TO PLACE (companions mined
   from how the game's own levels wire these prefabs together).

   Data: usable_info.txt next to the plugin (tools/npc/gen_usables.py):
     U|id|category|label|parts|needs|summary|main mesh
     T|id|detail line
     C|id|companion id|title|why|pct|dist
   Pictures: thumbs/usable__<id>.png (the prefab) and thumbs/usableset__<id>.png (prefab + companions),
   from tools/npc/make_usable_thumbs.py; a missing picture falls back to the main mesh's thumbnail.

   Talks to the editor through the command queue: usable|<id> (ghost), place, usable_set, usable_check,
   usable_proc|auto|live|static.
*/
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bak_palette.h"
#include "bak_image.h"
#include "bak_theme.h"

#define UB_W           1060
#define UB_H           660
#define UB_ID_SEARCH   401
#define UB_ID_CAT      402
#define UB_ID_GRID     403
#define UB_ID_INFO     404
#define UB_ID_DETAIL   405
#define UB_ID_COMP     406
#define UB_ID_PLACE    407
#define UB_ID_SET      408
#define UB_ID_CHECK    409
#define UB_ID_CLOSE    410
#define UB_ID_PROC     411
#define UB_ID_PICK     412
#define UB_ID_SETPIC   413
#define UB_ID_GHOSTC   414
#define UB_MAX         3000
#define UB_MAXCAT      96
#define UB_MAXCOMP     8

typedef struct { char id[160]; char title[48]; char why[200]; int pct; float dist; } UComp;
typedef struct {
    char id[160], cat[48], label[96], summary[160], mainMesh[200];
    int parts, needs;
    char* detail;              /* \r\n joined T lines (malloc) */
    int nComp;
    UComp comp[UB_MAXCOMP];
} Usable;
typedef struct { char name[64]; int count; } UCat;

static Usable* g_u = NULL;
static int     g_nu = 0;
static UCat    g_cat[UB_MAXCAT];
static int     g_ncat = 0;
static int     g_rows[UB_MAX];
static int     g_nrows = 0;
static int     g_sel = -1;              /* index into g_rows */
static int     g_scroll = 0, g_cols = 1;
static int     g_proc = 0;               /* 0 auto, 1 live, 2 static */

static HWND g_ub = NULL, g_search = NULL, g_catl = NULL, g_grid = NULL, g_info = NULL, g_detail = NULL,
            g_comp = NULL, g_setpic = NULL, g_title = NULL, g_lblComp = NULL;
static HWND g_btn[8];
static HFONT g_font = NULL, g_fontSmall = NULL, g_fontB = NULL;
static float g_sc = 1.0f;
static int   g_dpi = 96;
static HINSTANCE g_hi = NULL;
static HBRUSH g_bg = NULL, g_bgEdit = NULL;
static void GridSync(void);
#define S(v)  ((int)((v) * g_sc + 0.5f))

/* ------------------------------------------------------------------ data -- */
static const char* PlugPath(char* buf, size_t n, const char* file)
{
    char dir[MAX_PATH] = { 0 };
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&PlugPath, &self);
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\');
    if (s) s[1] = 0;
    _snprintf(buf, n, "%s%s", dir, file);
    return buf;
}

static Usable* FindU(const char* id)
{
    for (int i = 0; i < g_nu; i++) if (!strcmp(g_u[i].id, id)) return &g_u[i];
    return NULL;
}

static char* Field(char** p)            /* split on '|' in place */
{
    char* s = *p;
    if (!s) return (char*)"";
    char* bar = strchr(s, '|');
    if (bar) { *bar = 0; *p = bar + 1; } else *p = NULL;
    return s;
}

static void AppendDetail(Usable* u, const char* line)
{
    size_t old = u->detail ? strlen(u->detail) : 0, add = strlen(line);
    char* d = (char*)realloc(u->detail, old + add + 3);
    if (!d) return;
    memcpy(d + old, line, add);
    d[old + add] = '\r'; d[old + add + 1] = '\n'; d[old + add + 2] = 0;
    u->detail = d;
}

static void LoadInfo(void)
{
    if (g_u) return;
    char path[MAX_PATH];
    FILE* f = fopen(PlugPath(path, sizeof(path), "usable_info.txt"), "rb");
    if (!f) { bak_core_note("usable browser: no usable_info.txt at %s (run tools/npc/gen_usables.py)", path); return; }
    g_u = (Usable*)calloc(UB_MAX, sizeof(Usable));
    if (!g_u) { fclose(f); return; }
    static char line[4096];
    Usable* cur = NULL;
    while (fgets(line, sizeof(line), f)) {
        char* nl = strpbrk(line, "\r\n");
        if (nl) *nl = 0;
        if (!line[0] || line[0] == '#') continue;
        char* p = line;
        char* kind = Field(&p);
        char* id = Field(&p);
        if (!strcmp(kind, "U") && g_nu < UB_MAX) {
            cur = &g_u[g_nu++];
            _snprintf(cur->id, sizeof(cur->id), "%s", id);
            _snprintf(cur->cat, sizeof(cur->cat), "%s", Field(&p));
            _snprintf(cur->label, sizeof(cur->label), "%s", Field(&p));
            cur->parts = atoi(Field(&p));
            cur->needs = atoi(Field(&p));
            _snprintf(cur->summary, sizeof(cur->summary), "%s", Field(&p));
            _snprintf(cur->mainMesh, sizeof(cur->mainMesh), "%s", Field(&p));
        } else if (!strcmp(kind, "T")) {
            Usable* u = (cur && !strcmp(cur->id, id)) ? cur : FindU(id);
            if (u) AppendDetail(u, p ? p : "");
        } else if (!strcmp(kind, "C")) {
            Usable* u = (cur && !strcmp(cur->id, id)) ? cur : FindU(id);
            if (u && u->nComp < UB_MAXCOMP) {
                UComp* c = &u->comp[u->nComp++];
                _snprintf(c->id, sizeof(c->id), "%s", Field(&p));
                _snprintf(c->title, sizeof(c->title), "%s", Field(&p));
                _snprintf(c->why, sizeof(c->why), "%s", Field(&p));
                c->pct = atoi(Field(&p));
                c->dist = (float)atof(Field(&p));
            }
        }
    }
    fclose(f);
    /* categories in file order (the generator sorts by category) */
    g_ncat = 0;
    for (int i = 0; i < g_nu; i++) {
        int k = 0;
        while (k < g_ncat && strcmp(g_cat[k].name, g_u[i].cat)) k++;
        if (k == g_ncat && g_ncat < UB_MAXCAT) { _snprintf(g_cat[k].name, sizeof(g_cat[k].name), "%s", g_u[i].cat); g_cat[k].count = 0; g_ncat++; }
        if (k < g_ncat) g_cat[k].count++;
    }
    int withNeeds = 0;
    for (int i = 0; i < g_nu; i++) if (g_u[i].needs) withNeeds++;
    bak_core_note("usable browser: %d usable prefabs in %d categories, %d with companions to place", g_nu, g_ncat, withNeeds);
}

/* ---------------------------------------------------------------- images -- */
#define UCACHE 160
typedef struct { char key[300]; void* img; int miss; } USlot;
static USlot g_cache[UCACHE];
static int   g_cacheNext = 0;

static void Slug(const char* s, char* out, size_t n)
{
    size_t j = 0;
    for (; *s && j + 1 < n; ++s) out[j++] = (*s == '/' || *s == '\\') ? '_' : (char)((*s >= 'A' && *s <= 'Z') ? *s + 32 : *s);
    out[j] = 0;
    if (j > 4 && !strcmp(out + j - 4, ".cgf")) out[j - 4] = 0;
}

static void* LoadPng(const char* file)
{
    for (int i = 0; i < UCACHE; i++)
        if (g_cache[i].key[0] && !strcmp(g_cache[i].key, file)) return g_cache[i].miss ? NULL : g_cache[i].img;
    int slot = g_cacheNext; g_cacheNext = (g_cacheNext + 1) % UCACHE;
    if (g_cache[slot].img) { bakimg_free(g_cache[slot].img); g_cache[slot].img = NULL; }
    void* img = bakimg_load(file);
    _snprintf(g_cache[slot].key, sizeof(g_cache[slot].key), "%s", file);
    g_cache[slot].img = img;
    g_cache[slot].miss = img ? 0 : 1;
    return img;
}

static void* ThumbFor(const Usable* u, int set)
{
    char slug[200], rel[260], path[MAX_PATH];
    Slug(u->id, slug, sizeof(slug));
    _snprintf(rel, sizeof(rel), "thumbs\\%s__%s.png", set ? "usableset" : "usable", slug);
    void* img = LoadPng(PlugPath(path, sizeof(path), rel));
    if (img || set) return img;
    if (!u->mainMesh[0]) return NULL;
    Slug(u->mainMesh, slug, sizeof(slug));
    _snprintf(rel, sizeof(rel), "thumbs\\%s.png", slug);
    return LoadPng(PlugPath(path, sizeof(path), rel));
}

/* ---------------------------------------------------------------- filter -- */
static Usable* SelU(void) { return (g_sel >= 0 && g_sel < g_nrows) ? &g_u[g_rows[g_sel]] : NULL; }

static void ShowSelection(void);

static void RebuildRows(void)
{
    char q[128] = { 0 };
    GetWindowTextA(g_search, q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
    int ci = (int)SendMessageA(g_catl, LB_GETCURSEL, 0, 0);
    const char* cat = (ci >= 2 && ci - 2 < g_ncat) ? g_cat[ci - 2].name : NULL;    /* row 0 all, row 1 needs */
    int onlyNeeds = (ci == 1);
    g_nrows = 0;
    for (int i = 0; i < g_nu && g_nrows < UB_MAX; i++) {
        Usable* u = &g_u[i];
        if (cat && strcmp(u->cat, cat)) continue;
        if (onlyNeeds && !u->needs) continue;
        if (q[0]) {
            char hay[600];
            _snprintf(hay, sizeof(hay), "%s %s %s %s", u->id, u->label, u->summary, u->cat);
            for (char* p = hay; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
            if (!strstr(hay, q)) continue;
        }
        g_rows[g_nrows++] = i;
    }
    g_scroll = 0;
    if (g_sel >= g_nrows) g_sel = -1;
    char info[200];
    _snprintf(info, sizeof(info), "%d of %d usable prefabs shown  -  click a picture: it becomes your ghost in the world; PLACE puts it down",
              g_nrows, g_nu);
    SetWindowTextA(g_info, info);
    if (g_grid) { GridSync(); InvalidateRect(g_grid, NULL, FALSE); }
    ShowSelection();
}

static void FillCats(void)
{
    char row[96];
    SendMessageA(g_catl, LB_RESETCONTENT, 0, 0);
    _snprintf(row, sizeof(row), "(all)  (%d)", g_nu);
    SendMessageA(g_catl, LB_ADDSTRING, 0, (LPARAM)row);
    int withNeeds = 0;
    for (int i = 0; i < g_nu; i++) if (g_u[i].needs) withNeeds++;
    _snprintf(row, sizeof(row), "Needs companions  (%d)", withNeeds);
    SendMessageA(g_catl, LB_ADDSTRING, 0, (LPARAM)row);
    for (int i = 0; i < g_ncat; i++) {
        _snprintf(row, sizeof(row), "%s  (%d)", g_cat[i].name, g_cat[i].count);
        SendMessageA(g_catl, LB_ADDSTRING, 0, (LPARAM)row);
    }
    SendMessageA(g_catl, LB_SETCURSEL, 0, 0);
}

static void ShowSelection(void)
{
    Usable* u = SelU();
    if (g_detail) SetWindowTextA(g_detail, u ? (u->detail ? u->detail : "") :
        "Pick a usable prop on the left.\r\n\r\n"
        "Every entry is a vanilla prefab: its mesh plus the hidden smart objects (seat / bed / work spot entities,\r\n"
        "triggers, item slots, the fire and cauldron the game switches on) that make NPCs use it.\r\n\r\n"
        "Orange 'needs' badge = vanilla never uses it alone: the list under the picture says what else to place\r\n"
        "(bowls for a fireplace, a chest for a bed ...). Placed close enough, the editor links them the vanilla way.\r\n"
        "PLACE WITH COMPANIONS puts all of them down at once, where the game's own levels put them.");
    if (g_comp) {
        SendMessageA(g_comp, LB_RESETCONTENT, 0, 0);
        if (u) {
            for (int i = 0; i < u->nComp; i++) {
                char row[300];
                const char* base = strrchr(u->comp[i].id, '/');
                base = base ? base + 1 : u->comp[i].id;
                if (u->comp[i].pct > 0)
                    _snprintf(row, sizeof(row), "%s:  %s   (%d%% of vanilla ones, < %.0f m)", u->comp[i].title, base, u->comp[i].pct, u->comp[i].dist);
                else
                    _snprintf(row, sizeof(row), "%s:  %s   (< %.0f m)", u->comp[i].title, base, u->comp[i].dist);
                SendMessageA(g_comp, LB_ADDSTRING, 0, (LPARAM)row);
            }
            if (!u->nComp) SendMessageA(g_comp, LB_ADDSTRING, 0, (LPARAM)"(nothing else needed - works on its own)");
        }
    }
    if (g_setpic) InvalidateRect(g_setpic, NULL, TRUE);
    if (g_grid) InvalidateRect(g_grid, NULL, FALSE);
}

static void PickSelected(void)
{
    Usable* u = SelU();
    if (!u) return;
    char line[300];
    _snprintf(line, sizeof(line), "usable|%s", u->id);
    bak_enq(line);
}

/* ------------------------------------------------------------------ grid -- */
#define TILE_W 132
#define TILE_H 162
static int GridRows(void) { return g_nrows > 0 ? (g_nrows + g_cols - 1) / g_cols : 0; }

/* real vertical scrollbar on the grid; scroll never passes the end */
static void GridSync(void)
{
    if (!g_grid) return;
    RECT rc; GetClientRect(g_grid, &rc);
    int cw = S(TILE_W), ch = S(TILE_H);
    g_cols = rc.right / cw; if (g_cols < 1) g_cols = 1;
    int rows = GridRows(), vis = rc.bottom / ch; if (vis < 1) vis = 1;
    int maxs = rows > vis ? rows - vis : 0;
    if (g_scroll > maxs) g_scroll = maxs;
    if (g_scroll < 0) g_scroll = 0;
    SCROLLINFO si; memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    si.nMin = 0; si.nMax = rows > 0 ? rows - 1 : 0; si.nPage = vis; si.nPos = g_scroll;
    SetScrollInfo(g_grid, SB_VERT, &si, TRUE);
}

static void DrawGrid(HWND h, HDC dcIn)
{
    RECT rc; GetClientRect(h, &rc);
    int W = rc.right, H = rc.bottom;
    int cw = S(TILE_W), ch = S(TILE_H);
    g_cols = W / cw; if (g_cols < 1) g_cols = 1;
    HDC mem = CreateCompatibleDC(dcIn);
    HBITMAP bmp = CreateCompatibleBitmap(dcIn, W, H);
    HBITMAP ob = (HBITMAP)SelectObject(mem, bmp);
    SelectObject(mem, GetStockObject(NULL_BRUSH));
    HBRUSH bg = CreateSolidBrush(BT_PANEL); FillRect(mem, &rc, bg); DeleteObject(bg);
    SetBkMode(mem, TRANSPARENT);
    if (g_fontSmall) SelectObject(mem, g_fontSmall);
    if (!g_nrows) {
        SetTextColor(mem, RGB(200, 200, 210));
        DrawTextA(mem, g_nu ? "nothing matches - clear the search or pick another category"
                            : "usable_info.txt missing - run tools/npc/gen_usables.py and rebuild", -1, &rc,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    }
    int rows = GridRows();
    if (g_scroll > rows - 1) g_scroll = rows > 0 ? rows - 1 : 0;
    for (int r = g_scroll; r < g_scroll + H / ch + 2; r++) {
        for (int c = 0; c < g_cols; c++) {
            int idx = r * g_cols + c;
            if (idx >= g_nrows) break;
            Usable* u = &g_u[g_rows[idx]];
            int x = c * cw + S(3), y = (r - g_scroll) * ch + S(3);
            int bw = cw - S(6), bh = S(124);
            void* img = ThumbFor(u, 0);
            if (img) bakimg_draw(img, mem, x, y, bw, bh);
            else {
                SetTextColor(mem, RGB(110, 120, 130));
                RECT t = { x, y + bh / 2 - S(8), x + bw, y + bh / 2 + S(8) };
                DrawTextA(mem, u->mainMesh[0] ? "no picture" : "spot (no mesh)", -1, &t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }
            int sel = (idx == g_sel);
            HPEN pen = CreatePen(PS_SOLID, sel ? 3 : 1, sel ? BT_GOLD : RGB(60, 62, 72));
            HPEN op = (HPEN)SelectObject(mem, pen);
            Rectangle(mem, x - 1, y - 1, x + bw + 1, y + bh + 1);
            SelectObject(mem, op); DeleteObject(pen);
            /* badge */
            {
                char b[32];
                COLORREF col;
                if (u->needs) { _snprintf(b, sizeof(b), "needs %d", u->needs); col = RGB(235, 150, 60); }
                else { _snprintf(b, sizeof(b), "ready"); col = RGB(110, 200, 130); }
                RECT br = { x + S(3), y + S(2), x + bw - S(3), y + S(16) };
                SetTextColor(mem, col);
                DrawTextA(mem, b, -1, &br, DT_SINGLELINE | DT_RIGHT);
            }
            char lab[64];
            _snprintf(lab, sizeof(lab), "%s", u->label);
            SetTextColor(mem, sel ? BT_GOLD_HI : RGB(196, 202, 210));
            RECT lr = { x, y + bh + S(2), x + bw, y + bh + S(17) };
            DrawTextA(mem, lab, -1, &lr, DT_SINGLELINE | DT_CENTER | DT_END_ELLIPSIS);
            SetTextColor(mem, RGB(130, 140, 150));
            RECT sr = { x, y + bh + S(17), x + bw, y + bh + S(32) };
            DrawTextA(mem, u->summary, -1, &sr, DT_SINGLELINE | DT_CENTER | DT_END_ELLIPSIS);
        }
    }
    BitBlt(dcIn, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
}

static LRESULT CALLBACK UGridProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); DrawGrid(h, ps.hdc); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        int cw = S(TILE_W), ch = S(TILE_H);
        int c = GET_X_LPARAM(l) / cw, r = GET_Y_LPARAM(l) / ch + g_scroll;
        int idx = (c >= 0 && c < g_cols) ? r * g_cols + c : -1;
        if (idx >= 0 && idx < g_nrows) {
            g_sel = idx;
            ShowSelection();
            PickSelected();
            if (m == WM_LBUTTONDBLCLK) bak_enq("place");
        }
        SetFocus(h);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA;
        g_scroll -= d * 2;
        GridSync();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si; memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = g_scroll;
        switch (LOWORD(w)) {
        case SB_LINEUP: p--; break;          case SB_LINEDOWN: p++; break;
        case SB_PAGEUP: p -= (int)si.nPage; break;  case SB_PAGEDOWN: p += (int)si.nPage; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: p = si.nTrackPos; break;
        case SB_TOP: p = 0; break;           case SB_BOTTOM: p = 1 << 20; break;
        }
        g_scroll = p;
        GridSync();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN: {
        if (w == VK_DOWN) g_scroll++; else if (w == VK_UP) g_scroll--;
        else if (w == VK_NEXT) g_scroll += 4; else if (w == VK_PRIOR) g_scroll -= 4;
        else return DefWindowProcA(h, m, w, l);
        GridSync();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    }
    return DefWindowProcA(h, m, w, l);
}

/* the set picture: prefab (green) + where its companions go (orange) */
static LRESULT CALLBACK USetProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HBRUSH bg = CreateSolidBrush(BT_PANEL); FillRect(dc, &rc, bg); DeleteObject(bg);
        Usable* u = SelU();
        SetBkMode(dc, TRANSPARENT);
        if (g_fontSmall) SelectObject(dc, g_fontSmall);
        if (u) {
            void* img = u->nComp ? ThumbFor(u, 1) : NULL;
            if (!img) img = ThumbFor(u, 0);
            int side = rc.right < rc.bottom - S(18) ? rc.right : rc.bottom - S(18);
            if (img) bakimg_draw(img, dc, (rc.right - side) / 2, 0, side, side);
            SetTextColor(dc, RGB(170, 180, 190));
            RECT t = { 0, rc.bottom - S(16), rc.right, rc.bottom };
            DrawTextA(dc, u->nComp ? "green = this prefab   orange = companions (vanilla spots)" : "this prefab", -1, &t,
                      DT_SINGLELINE | DT_CENTER);
        } else {
            SetTextColor(dc, RGB(120, 130, 140));
            DrawTextA(dc, "picture of the selected set", -1, &rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcA(h, m, w, l);
}

/* ---------------------------------------------------------------- window -- */
static void Layout(int cx, int cy)
{
    if (!g_ub || cx <= 0 || cy <= 0) return;
    int pad = S(8), gap = S(6), rowH = S(26);
    int catW = S(200);
    int rightW = cx > S(1100) ? S(420) : S(340);
    int y = pad;
    { HWND sb = GetDlgItem(g_ub, BAK_ID_STATUSBAR); if (sb) MoveWindow(sb, pad, y, cx - 2 * pad, bak_statusbar_height(g_ub), TRUE); }
    y += bak_statusbar_height(g_ub) + gap;
    if (g_title) MoveWindow(g_title, pad, y, cx - 2 * pad, rowH, TRUE);          // title row = drag strip
    y += rowH + gap;
    /* search + buttons row */
    int x = cx - pad;
    int order[6] = { UB_ID_CLOSE, UB_ID_PROC, UB_ID_CHECK, UB_ID_SET, UB_ID_PLACE, 0 };
    for (int i = 0; order[i]; i++) {
        HWND b = GetDlgItem(g_ub, order[i]);
        int ww = (order[i] == UB_ID_SET) ? S(190) : (order[i] == UB_ID_CLOSE ? S(64) : (order[i] == UB_ID_PROC ? S(124) : S(112)));
        x -= ww;
        if (b) MoveWindow(b, x, y, ww, rowH, TRUE);
        x -= gap;
    }
    if (g_search) MoveWindow(g_search, pad, y, x - pad + gap - gap, rowH, TRUE);
    y += rowH + gap;
    int infoH = S(18);
    int h = cy - y - infoH - gap - pad;
    if (h < S(100)) h = S(100);
    if (g_catl) bt_move(g_catl, pad, y, catW, h);
    int gx = pad + catW + gap, gw = cx - gx - gap - rightW - pad;
    if (gw < S(140)) gw = S(140);
    if (g_grid) { MoveWindow(g_grid, gx, y, gw, h, TRUE); GridSync(); }
    int rx = cx - pad - rightW;
    int picH = rightW < h * 45 / 100 ? rightW : h * 45 / 100;           /* picture: square if it fits, else 45 % of the height */
    if (picH < S(120)) picH = S(120);
    if (g_setpic) MoveWindow(g_setpic, rx, y, rightW, picH, TRUE);
    int ly = y + picH + gap;
    if (g_lblComp) MoveWindow(g_lblComp, rx, ly, rightW, S(20), TRUE);
    HWND gc = GetDlgItem(g_ub, UB_ID_GHOSTC);
    int compH = S(24) + (h - picH) * 22 / 100; if (compH < S(70)) compH = S(70);
    if (g_comp) bt_move(g_comp, rx, ly + S(22), rightW, compH);
    if (gc) MoveWindow(gc, rx, ly + S(22) + compH + gap, rightW, rowH, TRUE);
    int dy = ly + S(22) + compH + gap + rowH + gap;
    if (g_detail) MoveWindow(g_detail, rx, dy, rightW, y + h - dy > S(40) ? y + h - dy : S(40), TRUE);
    if (g_info) MoveWindow(g_info, pad, cy - infoH - pad, cx - 2 * pad, infoH, TRUE);
}

static void UpdateProcBtn(void)
{
    static const char* names[3] = { "fire/pot: AUTO", "fire/pot: LIVE", "fire/pot: STATIC" };
    HWND b = GetDlgItem(g_ub, UB_ID_PROC);
    if (b) SetWindowTextA(b, names[g_proc]);
}

static HWND MkBtn(HWND parent, const char* t, int id)
{
    HWND b = CreateWindowExA(0, "BUTTON", t, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_CLIPSIBLINGS, 0, 0, S(100), S(24), parent, (HMENU)(INT_PTR)id, g_hi, NULL);
    if (!b) bak_core_note("usable browser: button '%s' FAILED (gle=%d)", t, (int)GetLastError());
    else { if (g_font) SendMessageA(b, WM_SETFONT, (WPARAM)g_font, TRUE); bt_btn_attach(b, 0); }
    return b;
}

static void SetF(HWND c, HFONT f) { if (c && f) SendMessageA(c, WM_SETFONT, (WPARAM)f, TRUE); }

static LRESULT CALLBACK UbProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE: {
        bak_statusbar_create(h, g_hi, BAK_ID_STATUSBAR);
        g_title = CreateWindowExA(0, "STATIC",
            "NPC USABLE PROPS  -  click = ghost in the world, double-click = place it",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, NULL, g_hi, NULL);
        g_search = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_SEARCH, g_hi, NULL);
        bt_dark(g_search, 1);
        SendMessageA(g_search, EM_SETCUEBANNER, TRUE, (LPARAM)L"search usable props");
        g_btn[0] = MkBtn(h, "PLACE", UB_ID_PLACE);
        g_btn[1] = MkBtn(h, "PLACE WITH COMPANIONS", UB_ID_SET);
        g_btn[2] = MkBtn(h, "CHECK PLACED", UB_ID_CHECK);
        g_btn[3] = MkBtn(h, "fire/pot: AUTO", UB_ID_PROC);
        g_btn[4] = MkBtn(h, "close", UB_ID_CLOSE);
        g_catl = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT |
                                 LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_CAT, g_hi, NULL);
        bt_dark(g_catl, 0);
        g_grid = CreateWindowExA(0, "bakUsableGrid", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_GRID, g_hi, NULL);
        bt_dark(g_grid, 0);
        g_setpic = CreateWindowExA(0, "bakUsableSet", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_SETPIC, g_hi, NULL);
        g_lblComp = CreateWindowExA(0, "STATIC", "What else to place (double-click = ghost it)", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | WS_CLIPSIBLINGS,
                                    0, 0, 10, 10, h, NULL, g_hi, NULL);
        g_comp = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT |
                                 LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_COMP, g_hi, NULL);
        bt_dark(g_comp, 0);
        MkBtn(h, "ghost the selected companion", UB_ID_GHOSTC);
        g_detail = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_CLIPSIBLINGS,
                                   0, 0, 10, 10, h, (HMENU)UB_ID_DETAIL, g_hi, NULL);
        bt_dark(g_detail, 0);
        g_info = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)UB_ID_INFO, g_hi, NULL);
        SetF(g_title, g_fontB); SetF(g_search, g_font); SetF(g_catl, g_font); SetF(g_lblComp, g_font);
        SetF(g_comp, g_font); SetF(g_detail, g_font); SetF(g_info, g_font);
        { HWND gc = GetDlgItem(h, UB_ID_GHOSTC); SetWindowLongPtrA(gc, GWLP_ID, UB_ID_GHOSTC); }
        if (!g_grid) bak_core_note("usable browser: grid FAILED (gle=%d)", (int)GetLastError());
        FillCats();
        bt_list_extent(g_catl, g_font, g_fontB);
        RebuildRows();
        UpdateProcBtn();
        RECT rc; GetClientRect(h, &rc);
        Layout(rc.right, rc.bottom);
        return 0;
    }
    case WM_GETMINMAXINFO: bt_minmax((MINMAXINFO*)l, S(820), S(480) + bak_statusbar_height(h)); return 0;
    case WM_EXITSIZEMOVE: bt_ui_save("usable", h); return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)l;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(20)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)l;
        if (di->CtlType == ODT_BUTTON) { bt_draw_button(di, g_font, g_fontB); return TRUE; }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontB); return TRUE; }
        if (di->CtlType == ODT_STATIC) { bt_draw_caption(di, g_font); return TRUE; }
        break;
    }
    case WM_SIZE: if (w != SIZE_MINIMIZED) { Layout(LOWORD(l), HIWORD(l)); if (g_grid) InvalidateRect(g_grid, NULL, FALSE); } return 0;
    case WM_NCHITTEST: {
        LRESULT r = DefWindowProcA(h, m, w, l);
        if (r != HTCLIENT) return r;
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        return (p.y < S(8) + bak_statusbar_height(h) + S(6) + S(26)) ? HTCAPTION : HTCLIENT;
    }
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (id == UB_ID_SEARCH && code == EN_CHANGE) { RebuildRows(); return 0; }
        if (id == UB_ID_CAT && code == LBN_SELCHANGE) { g_sel = -1; RebuildRows(); return 0; }
        if (id == UB_ID_PLACE) { if (SelU()) bak_enq("place"); return 0; }
        if (id == UB_ID_SET) { bak_enq("usable_set"); return 0; }
        if (id == UB_ID_CHECK) { bak_enq("usable_check"); return 0; }
        if (id == UB_ID_PROC) {
            static const char* cmd[3] = { "usable_proc|auto", "usable_proc|live", "usable_proc|static" };
            g_proc = (g_proc + 1) % 3;
            bak_enq(cmd[g_proc]);
            UpdateProcBtn();
            return 0;
        }
        if (id == UB_ID_CLOSE) { bt_ui_save("usable", h); ShowWindow(h, SW_HIDE); return 0; }
        if ((id == UB_ID_COMP && code == LBN_DBLCLK) || id == UB_ID_GHOSTC) {
            Usable* u = SelU();
            int i = (int)SendMessageA(g_comp, LB_GETCURSEL, 0, 0);
            if (u && i >= 0 && i < u->nComp) {
                char line[300];
                _snprintf(line, sizeof(line), "usable|%s", u->comp[i].id);
                bak_enq(line);
                char info[300];
                _snprintf(info, sizeof(info), "ghost: %s - %s. Put it within %.0f m and press PLACE; it links itself.",
                          u->comp[i].id, u->comp[i].why, u->comp[i].dist);
                SetWindowTextA(g_info, info);
            }
            return 0;
        }
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w;
        if ((HWND)l == g_detail) { SetTextColor(dc, BT_TEXT); SetBkColor(dc, BT_PANEL); return (LRESULT)g_bgEdit; }
        SetTextColor(dc, (HWND)l == g_title ? BT_GOLD_HI : (HWND)l == g_info ? BT_DIM : BT_TEXT); SetBkColor(dc, BT_BG);
        return (LRESULT)g_bg;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = (HDC)w;
        SetTextColor(dc, BT_TEXT); SetBkColor(dc, BT_PANEL);
        return (LRESULT)g_bgEdit;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        HWND c = ChildWindowFromPoint(h, pt);
        if (c == h || c == g_title || c == g_info || c == g_lblComp) { ReleaseCapture(); SendMessageA(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); }
        return 0;
    }
    case WM_CLOSE: bt_ui_save("usable", h); ShowWindow(h, SW_HIDE); return 0;
    case WM_DESTROY: g_ub = NULL; return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

void bak_usable_browser_toggle(void)
{
    if (g_ub && IsWindow(g_ub)) {
        if (IsWindowVisible(g_ub)) ShowWindow(g_ub, SW_HIDE);
        else { ShowWindow(g_ub, SW_SHOW); SetWindowPos(g_ub, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); }
        return;
    }
    if (!g_hi) { bak_core_note("usable browser: toggle before init, ignoring"); return; }
    LoadInfo();
    RECT wa; SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int W = S(UB_W), H = S(UB_H) + S(56);
    if (W > wa.right - wa.left - 40) W = wa.right - wa.left - 40;
    if (H > wa.bottom - wa.top - 40) H = wa.bottom - wa.top - 40;
    int X = wa.left + 30, Y = wa.top + 30;
    bt_ui_load("usable", &X, &Y, &W, &H);          // size + position of the last session
    g_ub = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "bakUsableBrowser", "bakMap usable props",
                           WS_POPUP | WS_THICKFRAME | WS_VISIBLE, X, Y, W, H, NULL, NULL, g_hi, NULL);
    if (!g_ub) { bak_core_note("usable browser: window FAILED (gle=%d)", (int)GetLastError()); return; }
    SetWindowPos(g_ub, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void bak_usable_browser_init(HINSTANCE hi, HFONT font, int dpi)
{
    g_hi = hi; g_font = font; g_dpi = dpi; g_sc = (float)dpi / 96.0f;
    g_fontSmall = CreateFontA(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    g_fontB = CreateFontA(-MulDiv(10, dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    if (!g_bg) g_bg = CreateSolidBrush(BT_BG);
    if (!g_bgEdit) g_bgEdit = CreateSolidBrush(BT_PANEL);
    WNDCLASSA wc = { 0 };
    wc.hInstance = hi; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = g_bg;
    wc.lpfnWndProc = UbProc; wc.lpszClassName = "bakUsableBrowser"; RegisterClassA(&wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = UGridProc; wc.lpszClassName = "bakUsableGrid"; RegisterClassA(&wc);
    wc.style = 0;
    wc.lpfnWndProc = USetProc; wc.lpszClassName = "bakUsableSet"; RegisterClassA(&wc);
}

void bak_usable_browser_close(void)
{
    if (g_ub && IsWindow(g_ub)) ShowWindow(g_ub, SW_HIDE);
}
