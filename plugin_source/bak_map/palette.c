// bakMap palette — a real tool window floating over the game (authoring UI).
//
// Why a Win32 window instead of in-game rendering: ReShade + Streamline own the
// DXGI path in this install (measured: creating a swapchain inside the process
// returns DXGI_ERROR_INVALID_CALL), and ReShade overlays are what you rejected.
// So the menu is its own topmost, NON-ACTIVATING window: clicks land here,
// keyboard stays with the game, and every action is queued for the game thread.
//
// GDI-drawn (no GPU, no swapchain, cannot fail the way the hook did).
#include <windows.h>
#include <windowsx.h>
#include <stdarg.h>          // C header (the <cstdarg> C++ wrapper breaks C TUs)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>            // stage-file backups are stamped with the local clock

#include "bak_palette.h"      // imports from the core + this TU's own exports
#include "bak_theme.h"        // shared dark/gold look

// ---- ids ----
#define IDC_STATUS   101
#define IDC_LIST     102
#define IDC_LISTAIM  105
#define IDC_BTN_DELIST 119
#define IDC_BTN_SWEEP  122
#define IDC_BTN_CLEARP 123
#define IDC_BTN_USE    124
#define IDC_BTN_STAGEOFF 125
#define IDC_STAGEEDIT  126
#define IDC_STAGELIST  127
#define IDC_SEARCH   103
#define IDC_MESHPATH 104
#define IDC_BTN_SCAN   110
#define IDC_BTN_DEL    111
#define IDC_BTN_RESTORE 112
#define IDC_BTN_PLACE  113
#define IDC_BTN_UNDO   114
#define IDC_BTN_COMMIT 115
#define IDC_BTN_SAVE   116
#define IDC_BTN_MESHSET 117
#define IDC_BTN_EDITMODE 118
#define IDC_TITLE      120
#define IDC_HINT       121
#define IDC_BTN_MODEPLACE 128
#define IDC_BTN_MODEDEL   129
#define IDC_BTN_UNDODEL   130
#define IDC_STATUS2       131
#define IDC_BTN_BROWSER   132
#define IDC_BTN_NPCDIR    133
#define IDC_BTN_USABLE    134
#define IDC_BTN_GRAB      135
#define IDC_BTN_EYEDROP   136
#define PALETTE_TIMER  1

// ---- state ----
static HINSTANCE g_hi = NULL;
static HWND      g_wnd = NULL, g_status = NULL, g_status2 = NULL, g_list = NULL, g_search = NULL, g_meshpath = NULL;
static HWND      g_listaim = NULL;
static HWND      g_stageedit = NULL;
static HWND      g_stagelist = NULL;
static HWND      g_lbl_title = NULL, g_lbl_browser = NULL, g_lbl_commit = NULL;
static HWND      g_lbl_stages = NULL, g_lbl_ataim = NULL, g_lbl_meshlib = NULL;
static HWND      g_lbl_stagename = NULL;
static HWND      g_cap_edit = NULL, g_cap_clean = NULL, g_cap_stage = NULL, g_cap_tools = NULL;
static BtFlt     g_fltStage;                // stage list + its filter box
static HWND      g_stagefilter = NULL;
#define IDC_STAGEFILTER 140
static HFONT     g_fontB = NULL, g_fontTitle = NULL;
static char      g_stage_rows[256][128];    // "name|label" of committed stages
static int       g_stage_rows_n = 0;
static char      g_aimrows[40][300];      // last "at aim" listing, for row selection
static int       g_aimrows_n = 0;
static char      g_aim_mesh[40][256];
static float     g_aim_xyz[40][3];
static int       g_aim_ok[40];
static char      g_lastlisting[8] = { 0 };  // cheap change-detect (first bytes)
static char      g_catalog[12000][256];      // full mesh library
static int       g_catalog_n = 0;
static char      g_filtered[600][256];       // what the listbox shows
static int       g_filtered_n = 0;
static HBRUSH    g_bg = NULL, g_fg_btn = NULL;
static HFONT     g_font = NULL;
static float     g_sc = 1.0f;          // DPI scale: the game is per-monitor aware,
                                       // so unscaled 9-pt GDI is unreadable on 4K
static int       g_dpi = 96;
#define S(v)       ((int)((v) * g_sc + 0.5f))

static HWND Scaled(HWND c)
{
    if (c && g_font) SendMessageA(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}
static int       g_st_edit = 0, g_st_del = 0, g_st_hidden = 0, g_st_aim = 0, g_st_player = 0, g_st_meshes = 0;   // compact status line
static int       g_show_hidden = 0;           // show the 58 curated favourites first

static void PutCmd(const char* line) { bak_enq(line); }
static void PutNCmd(const char* line) { bak_core_enqueue_ncmd(line); }

// variadic command builder (buttons compose "op|arg" lines)
static void PutCmdF(const char* fmt, ...)
{
    char line[512];
    va_list ap; va_start(ap, fmt);
    _vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    line[sizeof(line) - 1] = 0;
    bak_enq(line);
}

// the stage name drives both COMMIT and USE
static char g_stage_name[64] = "ruins_a";
static void ReadStageName(void)
{
    if (!g_stageedit) return;
    GetWindowTextA(g_stageedit, g_stage_name, sizeof(g_stage_name) - 1);
    g_stage_name[sizeof(g_stage_name) - 1] = 0;
    if (!g_stage_name[0]) strcpy(g_stage_name, "stage1");
}

static void RebuildFilter(void)
{
    char q[128] = { 0 };
    GetWindowTextA(g_search, q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
    g_filtered_n = 0;
    int wantAll = q[0] != 0;                  // typed text -> search everything
    int totalMatch = 0;
    for (int i = 0; i < g_catalog_n; i++) {
        if (!wantAll && i >= 58) break;       // empty search -> curated head of list
        if (q[0] && !strstr(g_catalog[i], q)) continue;
        totalMatch++;
        if (g_filtered_n < 580) strcpy(g_filtered[g_filtered_n++], g_catalog[i]);
    }
    SendMessageA(g_list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_filtered_n; i++) {
        // Full paths share long prefixes, so raw paths render as a wall of
        // identical-looking rows (measured in the screenshot: five rows all
        // reading ".../hlods/ma"). Show the FILE NAME first, then the last two
        // directory components for context.
        const char* full = g_filtered[i];
        const char* base = strrchr(full, '/');
        base = base ? base + 1 : full;
        char tail[120] = "";
        if (base != full) {
            const char* p1 = full + (base - full) - 1;           // the '/' before base
            // walk back to the start of the last two directory components
            int seen = 0; const char* q = p1;
            for (; q > full; --q) { if (q[-1] == '/') { if (++seen == 2) break; } }
            if ((size_t)(p1 - q) < sizeof(tail)) {
                memcpy(tail, q, (size_t)(p1 - q)); tail[p1 - q] = 0;
                if (tail[0] == '/') memmove(tail, tail + 1, strlen(tail));
            }
        }
        char label[300];
        if (tail[0]) _snprintf(label, sizeof(label), "%s   [%s]", base, tail);
        else         _snprintf(label, sizeof(label), "%s", base);
        SendMessageA(g_list, LB_ADDSTRING, 0, (LPARAM)label);
    }
    if (!g_filtered_n)
        SendMessageA(g_list, LB_ADDSTRING, 0, (LPARAM)"(no mesh matches that text - clear the box to browse)");
    else if (totalMatch > g_filtered_n) {            // never cut silently: say how many are not shown
        char more[120];
        _snprintf(more, sizeof(more), "(... %d more matches not shown - type more to narrow the search)", totalMatch - g_filtered_n);
        SendMessageA(g_list, LB_ADDSTRING, 0, (LPARAM)more);
    }
    if (g_filtered_n) SendMessageA(g_list, LB_SETCURSEL, 0, 0);
    bt_list_extent(g_list, g_font, g_fontB);
}

// rebuild the AT AIM list from the core's last listing ("[EXCL] mesh|cx cy cz")
static void RefreshAimList(void)
{
    static char copy[4096];
    static char cacheline[4096];
    const char* lst = bak_core_last_listing();
    if (!lst || !lst[0]) {
        // An empty list box reads as "broken" rather than "nothing scanned yet",
        // so say what to do instead of leaving it blank.
        if (g_aimrows_n != -1) {
            SendMessageA(g_listaim, LB_RESETCONTENT, 0, 0);
            SendMessageA(g_listaim, LB_ADDSTRING, 0, (LPARAM)"(empty) press 'scan aim' to list the nodes at the cursor");
            g_aimrows_n = -1;
        }
        return;
    }
    strncpy(copy, lst, sizeof(copy) - 1); copy[sizeof(copy) - 1] = 0;
    if (strcmp(copy, cacheline) == 0 && g_aimrows_n > 0) return;   // unchanged
    strcpy(cacheline, copy);

    SendMessageA(g_listaim, LB_RESETCONTENT, 0, 0);
    g_aimrows_n = 0;
    char* p = strchr(copy, '\n');                                   // skip the header line
    if (!p) return;
    p++;
    while (*p && g_aimrows_n < 40) {
        char* nl = strchr(p, '\n');
        if (!nl) nl = p + strlen(p);
        size_t len = (size_t)(nl - p);
        char row[320];
        if (len && len < sizeof(row)) {
            memcpy(row, p, len); row[len] = 0;
            char* bar = strchr(row, '|');
            if (bar) {
                *bar = 0;
                float x = 0, y = 0, z = 0;
                if (sscanf(bar + 1, "%f %f %f", &x, &y, &z) == 3) {
                    const char* mesh = row;
                    int excluded = 0;
                    if (!strncmp(row, "[EXCL]", 6) || !strncmp(row, "[SKIP]", 6)) {
                        excluded = 1;
                        mesh = strrchr(row, ' ');
                        mesh = mesh ? mesh + 1 : row;
                    }
                    int idx = g_aimrows_n++;
                    strncpy(g_aim_mesh[idx], mesh, 255);
                    g_aim_mesh[idx][255] = 0;
                    g_aim_xyz[idx][0] = x; g_aim_xyz[idx][1] = y; g_aim_xyz[idx][2] = z;
                    g_aim_ok[idx] = !excluded;
                    const char* shortn = strrchr(mesh, '/');
                    shortn = shortn ? shortn + 1 : mesh;
                    char label[300];
                    _snprintf(label, sizeof(label), "%s%s  @ %.1f %.1f %.1f",
                              excluded ? "- " : "", shortn, x, y, z);
                    SendMessageA(g_listaim, LB_ADDSTRING, 0, (LPARAM)label);
                }
            }
        }
        if (!*nl) break;
        p = nl + 1;
    }
    bt_list_extent(g_listaim, g_font, g_fontB);
}

// every copy of the stage file is this big (2026-11-01: the list's own 128 KiB copy hid every stage after
// stage07_kitchen_finished although the loader read all 24) - the loader's g_stages_text below uses it too
#define BAK_STAGE_TEXT_MAX (2 * 1024 * 1024)

// rebuild the STAGES list from the stage file ("stage|name|label" lines)
static void RefreshStageList(void)
{
    const char* txt = bak_core_load_stages();
    static char cache[BAK_STAGE_TEXT_MAX];
    if (!txt) return;
    strncpy(cache, txt, sizeof(cache) - 1); cache[sizeof(cache) - 1] = 0;
    // active EDIT stage: live from Lua through the shared status bar text ("... | EDIT STAGE <name> | ..."),
    // else the `active|name` line of the stage file
    char active[128] = { 0 }, story[128] = { 0 };
    {
        int srev = 0; const char* st = bak_core_status_text(&srev);
        const char* k = st ? strstr(st, "| EDIT ") : NULL;
        const char* q = st ? strstr(st, "| STORY ") : NULL;
        if (q) {
            q += 8;
            size_t n = 0;
            while (q[n] && q[n] != ' ' && q[n] != '|' && q[n] != '\n' && n < sizeof(story) - 1) n++;
            memcpy(story, q, n); story[n] = 0;
            if (!strcmp(story, "none")) story[0] = 0;
        }
        if (k) {
            k += 7;
            size_t n = 0;
            while (k[n] && k[n] != ' ' && k[n] != '|' && k[n] != '\n' && n < sizeof(active) - 1) n++;
            memcpy(active, k, n); active[n] = 0;
            if (!strcmp(active, "none")) active[0] = 0;
        } else {
            const char* a = strstr(cache, "active|");
            if (a && (a == cache || a[-1] == '\n')) {
                a += 7;
                size_t n = 0;
                while (a[n] && a[n] != '\n' && a[n] != '\r' && n < sizeof(active) - 1) n++;
                memcpy(active, a, n); active[n] = 0;
            }
        }
    }
    static char prev[BAK_STAGE_TEXT_MAX + 400] = { 0 };
    static char sig[BAK_STAGE_TEXT_MAX + 400];             // static: 2 MiB does not belong on the stack
    _snprintf(sig, sizeof(sig), "%s\n#active=%s\n#story=%s", cache, active, story);
    sig[sizeof(sig) - 1] = 0;
    if (strcmp(sig, prev) == 0 && g_stage_rows_n >= 0) return;
    strcpy(prev, sig);

    // remember the selected stage by NAME so a refresh does not jump back to row 0
    char keep[128] = { 0 };
    {
        int cs = bt_flt_orig(&g_fltStage, (int)SendMessageA(g_stagelist, LB_GETCURSEL, 0, 0));
        if (cs >= 0 && cs < g_stage_rows_n) strncpy(keep, g_stage_rows[cs], sizeof(keep) - 1);
    }

    static char rowsTxt[256 * 330];
    rowsTxt[0] = 0;
    g_stage_rows_n = 0;
    char* p = cache;
    while (p && *p && g_stage_rows_n < 256) {
        if (!strncmp(p, "stage|", 6)) {
            char* nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            char line[256];
            if (len < sizeof(line)) {
                memcpy(line, p, len); line[len] = 0;
                char* bar1 = strchr(line, '|');
                char* bar2 = bar1 ? strchr(bar1 + 1, '|') : NULL;
                if (bar1) {
                    *bar1 = 0;
                    if (bar2) *bar2 = 0;
                    int idx = g_stage_rows_n++;
                    _snprintf(g_stage_rows[idx], sizeof(g_stage_rows[idx]), "%s", bar1 + 1);
                    char label[330];
                    _snprintf(label, sizeof(label), "%s%s%s%s%s\n",
                              (active[0] && !strcmp(active, bar1 + 1)) ? "[EDIT] " : "",
                              (story[0] && !strcmp(story, bar1 + 1)) ? "[STORY] " : "", bar1 + 1,
                              (bar2 && bar2[1]) ? "   -   " : "", (bar2 && bar2[1]) ? bar2 + 1 : "");
                    label[sizeof(label) - 1] = 0;
                    strcat(rowsTxt, label);
                }
            }
            p = nl ? nl + 1 : NULL;
        } else {
            p = strchr(p, '\n');
            if (p) p++;
        }
    }
    if (!g_stage_rows_n) strcpy(rowsTxt, "(no stages yet) build something, name it below, press 'commit stage'\n");
    g_fltStage.lb = g_stagelist; g_fltStage.ed = g_stagefilter; g_fltStage.f = g_font; g_fltStage.fb = g_fontB;
    bt_flt_set(&g_fltStage, rowsTxt);
    if (g_stage_rows_n) {
        int sel = 0;
        for (int i = 0; i < g_stage_rows_n; i++) if (keep[0] && !strcmp(g_stage_rows[i], keep)) { sel = i; break; }
        for (int k = 0; k < g_fltStage.mapn; k++) if (g_fltStage.map[k] == sel) { SendMessageA(g_stagelist, LB_SETCURSEL, k, 0); break; }
    }
}

// the selected stage row as an index into g_stage_rows (the filter box may hide rows)
static int StageSelIdx(void)
{
    int i = bt_flt_orig(&g_fltStage, (int)SendMessageA(g_stagelist, LB_GETCURSEL, 0, 0));
    return (i >= 0 && i < g_stage_rows_n) ? i : -1;
}

static void LoadCatalog(void)
{
    if (g_catalog_n) return;
    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(GetModuleHandleA("bak_map_kcse.dll"), dir, MAX_PATH);
    char* s = strrchr(dir, '\\'); if (s) *s = 0;
    char path[MAX_PATH];
    _snprintf(path, sizeof(path), "%s\\mesh_catalog.txt", dir);
    FILE* f = fopen(path, "rb");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f) && g_catalog_n < 12000) {
        size_t n = strlen(line);
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        if (n) { strncpy(g_catalog[g_catalog_n], line, 255); g_catalog[g_catalog_n][255] = 0; g_catalog_n++; }
    }
    fclose(f);
    // NPC usable props ("usable:<prefab>", tools/npc/gen_usables.py): vanilla furniture prefabs whose
    // seats / beds / work spots NPCs can use. Appended, so the curated head of the list is unchanged;
    // the "NPC USABLE" button filters the list to them.
    _snprintf(path, sizeof(path), "%s\\usable_catalog.txt", dir);
    f = fopen(path, "rb");
    if (!f) return;
    while (fgets(line, sizeof(line), f) && g_catalog_n < 12000) {
        size_t n = strlen(line);
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        if (n) { strncpy(g_catalog[g_catalog_n], line, 255); g_catalog[g_catalog_n][255] = 0; g_catalog_n++; }
    }
    fclose(f);
}

// Create a child button. The parent MUST be the WM_CREATE hwnd: g_wnd is only
// assigned after CreateWindowExA returns, so parenting to g_wnd here produced a
// NULL-parent WS_CHILD window, the call failed, and every button in the panel was
// silently missing (verified from a screenshot: three empty rows where 13 buttons
// should be). Failures are now logged instead of swallowed.
static void MakeButton(const char* text, int id, int x, int y, int w, int h, HWND parent)
{
    (void)x; (void)y; (void)w; (void)h;                    // positions come from LayoutPalette
    HWND c = CreateWindowExA(0, "BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_CLIPSIBLINGS,
                             0, 0, S(80), S(26), parent, (HMENU)(INT_PTR)id, g_hi, NULL);
    if (!c) { bak_core_note("palette: button '%s' FAILED to create (gle=%d)", text, (int)GetLastError()); return; }
    Scaled(c);
    int danger = id == IDC_BTN_DEL || id == IDC_BTN_CLEARP || id == IDC_BTN_DELIST || id == IDC_BTN_STAGEOFF || id == IDC_BTN_RESTORE;
    bt_btn_attach(c, danger);
}

// delete the exact node on the selected AT AIM row (button + double-click share it)
static void DeleteAimRow(void)
{
    int i = (int)SendMessageA(g_listaim, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= g_aimrows_n) { SetWindowTextA(g_status2, "select a row in AT AIM first (or press 'scan aim')"); return; }
    if (!g_aim_ok[i]) { SetWindowTextA(g_status2, "that row is protected (ground / merged / entity)"); return; }
    char line[512];
    // route through Lua (not a native ncmd) so this delete lands on the
    // undo-delete stack like every other deletion
    _snprintf(line, sizeof(line), "delone|%s|%.2f %.2f %.2f",
              g_aim_mesh[i], g_aim_xyz[i][0], g_aim_xyz[i][1], g_aim_xyz[i][2]);
    PutCmd(line);
    SetWindowTextA(g_status2, "deleting that exact node (undo-delete to reverse)...");
}

#define PGAP  S(6)
#define PBH   S(26)
#define PCAPR S(22)
static int g_pdry = 0;
static void PMove(HWND c, int x, int y, int w, int h) { if (c && !g_pdry) bt_move(c, x, y, w, h); }
static void PMoveId(int id, int x, int y, int w, int h) { PMove(GetDlgItem(g_wnd, id), x, y, w, h); }
static int PTextH(HWND c, int w)
{
    char buf[512] = { 0 };
    GetWindowTextA(c, buf, sizeof(buf) - 1);
    HDC dc = GetDC(c); HFONT old = (HFONT)SelectObject(dc, g_font);
    RECT r = { 0, 0, w, 0 };
    DrawTextA(dc, buf, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old); ReleaseDC(c, dc);
    return r.bottom - r.top + S(2);
}
// caption row: dim UPPERCASE label + line, optional filter edit at the right; returns the row height
static int PCap(HWND cap, HWND flt, int x, int y, int w)
{
    if (cap) { SetPropA(cap, "bt_fw", (HANDLE)(INT_PTR)(flt ? 1 : 0)); }
    int fw = flt ? (w < S(360) ? S(110) : S(150)) : 0;
    PMove(cap, x, y, flt ? w - fw - PGAP : w, PCAPR - S(2));
    if (flt) PMove(flt, x + w - fw, y - 1, fw, PCAPR);
    return PCAPR + S(2);
}
// n equal buttons in a row
static void PRow(const int* ids, int n, int x, int y, int w)
{
    int bw = (w - PGAP * (n - 1)) / n;
    for (int i = 0; i < n; i++) PMoveId(ids[i], x + (bw + PGAP) * i, y, bw, PBH);
}

// dry = measure the height the window needs with every list at its minimum; returns that height
static int LayoutPaletteEx(int cx, int cy, int dry)
{
    if (!g_wnd || cx <= 0) return 0;
    g_pdry = dry;
    int pad = S(8), x = pad, w = cx - pad * 2, y = pad;
    int H = dry ? 0 : cy;
    PMoveId(BAK_ID_STATUSBAR, x, y, w, bak_statusbar_height(g_wnd));
    y += bak_statusbar_height(g_wnd) + PGAP;
    PMove(g_lbl_title, x, y, w, PBH);                    // title row = drag strip
    y += PBH + S(2);
    PMove(g_status, x, y, w, S(20)); y += S(20);
    PMove(g_status2, x, y, w, S(18)); y += S(18) + PGAP;

    // EDIT (modes / actions / clean up)
    y += PCap(g_cap_edit, NULL, x, y, w);
    { int ids[4] = { IDC_BTN_EDITMODE, IDC_BTN_MODEPLACE, IDC_BTN_MODEDEL, IDC_BTN_SCAN }; PRow(ids, 4, x, y, w); } y += PBH + PGAP;
    { int ids[4] = { IDC_BTN_PLACE, IDC_BTN_DEL, IDC_BTN_UNDO, IDC_BTN_UNDODEL }; PRow(ids, 4, x, y, w); } y += PBH + PGAP;
    { int ids[4] = { IDC_BTN_RESTORE, IDC_BTN_SWEEP, IDC_BTN_CLEARP, IDC_BTN_DELIST }; PRow(ids, 4, x, y, w); } y += PBH + PGAP;
    // STAGES
    y += PCap(g_cap_stage, NULL, x, y, w);
    { int bw = (w - PGAP * 3) / 4;
      PMoveId(IDC_BTN_COMMIT, x, y, bw * 2 + PGAP, PBH);
      PMoveId(IDC_BTN_USE, x + (bw + PGAP) * 2, y, bw, PBH);
      PMoveId(IDC_BTN_STAGEOFF, x + (bw + PGAP) * 3, y, bw, PBH); }
    y += PBH + PGAP;
    // TOOLS: five buttons in one row + one hint paragraph
    y += PCap(g_cap_tools, NULL, x, y, w);
    { int ids[5] = { IDC_BTN_BROWSER, IDC_BTN_NPCDIR, IDC_BTN_USABLE, IDC_BTN_GRAB, IDC_BTN_EYEDROP };
      static const int wt[5] = { 23, 21, 23, 18, 15 };            // percent of the row: the longer labels get more
      int avail = w - PGAP * 4, xx = x;
      for (int i = 0; i < 5; i++) { int bw = avail * wt[i] / 100; if (i == 4) bw = x + w - xx; PMoveId(ids[i], xx, y, bw, PBH); xx += bw + PGAP; } }
    y += PBH + S(2);
    PMove(g_lbl_commit, x, y, w, S(18)); y += S(18) + PGAP;                         // one-line hint

    // lists: STAGES (left, with filter) | AT AIM (right); then MESH LIBRARY; then path + stage name
    int halfW = (w - PGAP) / 2;
    int tail = PCAPR + S(2) + PBH + PGAP + (PCAPR + S(2)) + PBH;          // mesh caption, path row, stage-name caption + edit
    int hh1 = PCAPR + S(2);
    int flex = H - y - hh1 - PGAP - tail - PGAP * 2 - pad;
    // lists are whole rows: STAGES (biggest share: 25+ expected) | AT AIM side by side, then MESH LIBRARY
    int rowH = S(20), hsr = bt_list_h(0, 0, g_dpi);
    int rows = (flex - 2 * hsr) / rowH;
    if (rows < 8) rows = 8;                              // dry run (H = 0) lands here = the minimum window
    int upRows = rows * 55 / 100; if (upRows < 4) upRows = 4;
    int meshRows = rows - upRows; if (meshRows < 4) meshRows = 4;
    int upH = bt_list_h(rowH, upRows, g_dpi), meshH = bt_list_h(rowH, meshRows, g_dpi);
    int stW = halfW + S(40), aimW = w - PGAP - stW;      // stage names are the long ones
    PCap(g_lbl_stages, g_stagefilter, x, y, stW);
    PCap(g_lbl_ataim, NULL, x + stW + PGAP, y, aimW);
    y += hh1;
    PMove(g_stagelist, x, y, stW, upH);
    PMove(g_listaim, x + stW + PGAP, y, aimW, upH);
    y += upH + PGAP;
    y += PCap(g_lbl_meshlib, g_search, x, y, w);
    PMove(g_list, x, y, w, meshH); y += meshH + PGAP;
    { int bw = S(140);
      PMove(g_meshpath, x, y, w - bw - PGAP, PBH);
      PMoveId(IDC_BTN_MESHSET, x + w - bw, y, bw, PBH); }
    y += PBH + PGAP;
    y += PCap(g_lbl_stagename, NULL, x, y, w);
    PMove(g_stageedit, x, y, w, PBH);
    y += PBH + pad;
    g_pdry = 0;
    return y;
}
static void LayoutPalette(int cx, int cy)
{
    if (!g_wnd || cx <= 0 || cy <= 0) return;
    LayoutPaletteEx(cx, cy, 0);
}

// ---- typing: the window is non-activating (the game keeps the keyboard) except while one of its edit
// fields is being typed into. Click a field = keyboard here; Enter / Esc / clicking anything else = back
// to the game. Same scheme as the NPC Director (palette_npc.c TypingOn/TypingOff).
static HWND g_typing = NULL;
static HWND g_prevFg = NULL;

static void TypingOff(HWND h)
{
    if (!g_typing) return;
    g_typing = NULL;
    SetWindowLongA(h, GWL_EXSTYLE, GetWindowLongA(h, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    if (g_prevFg && IsWindow(g_prevFg)) SetForegroundWindow(g_prevFg);
    g_prevFg = NULL;
}

static void TypingOn(HWND h, HWND edit)
{
    if (g_typing == edit) return;
    HWND fg = GetForegroundWindow();
    if (fg && fg != h) g_prevFg = fg;
    SetWindowLongA(h, GWL_EXSTYLE, GetWindowLongA(h, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
    SetForegroundWindow(h);
    SetActiveWindow(h);
    SetFocus(edit);
    g_typing = edit;
}

static int IsEditCtl(HWND c)
{
    char cls[16] = { 0 };
    return c && GetClassNameA(c, cls, sizeof(cls)) && !lstrcmpiA(cls, "Edit");
}

// one compact styled status line:  EDIT ON . PLACE . hidden 3 . aim . player            12000 meshes
static void DrawStatusLine(const DRAWITEMSTRUCT* di)
{
    HDC dc = di->hDC; RECT r = di->rcItem;
    bt_fill(dc, &r, BT_BG);
    SetBkMode(dc, TRANSPARENT);
    int x = r.left, gap = S(10);
    struct { char t[40]; COLORREF c; int b; } seg[6];
    int n = 0;
    #define SEG(txt, col, bold) do { _snprintf(seg[n].t, sizeof(seg[n].t), "%s", txt); seg[n].c = col; seg[n].b = bold; n++; } while (0)
    SEG(g_st_edit ? "EDIT ON" : "edit off", g_st_edit ? BT_GOLD_HI : BT_DIM, g_st_edit);
    SEG(g_st_del ? "DELETE" : "PLACE", g_st_del ? BT_RED : BT_GOLD_HI, 1);
    { char b[32]; _snprintf(b, sizeof(b), "hidden %d", g_st_hidden); SEG(b, g_st_hidden ? BT_TEXT : BT_DIM, 0); }
    SEG(g_st_aim ? "aim" : "no aim", g_st_aim ? BT_GREEN : BT_DIM, 0);
    SEG(g_st_player ? "player" : "no player", g_st_player ? BT_GREEN : BT_DIM, 0);
    #undef SEG
    for (int i = 0; i < n; i++) {
        HFONT old = (HFONT)SelectObject(dc, seg[i].b ? g_fontB : g_font);
        SIZE sz; GetTextExtentPoint32A(dc, seg[i].t, (int)strlen(seg[i].t), &sz);
        SetTextColor(dc, seg[i].c);
        RECT tr = { x, r.top, r.right, r.bottom };
        DrawTextA(dc, seg[i].t, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old);
        x += sz.cx + gap;
        if (i + 1 < n) { RECT dot = { x - gap / 2 - 1, r.top + (r.bottom - r.top) / 2 - 1, x - gap / 2 + 1, r.top + (r.bottom - r.top) / 2 + 1 }; bt_fill(dc, &dot, BT_LINE); }
    }
    char mb[32]; _snprintf(mb, sizeof(mb), "%d meshes", g_st_meshes);
    HFONT old = (HFONT)SelectObject(dc, g_font);
    SetTextColor(dc, BT_DIM);
    DrawTextA(dc, mb, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    SelectObject(dc, old);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PARENTNOTIFY:
        if (LOWORD(w) == WM_LBUTTONDOWN) {
            POINT pt; pt.x = GET_X_LPARAM(l); pt.y = GET_Y_LPARAM(l);
            HWND c = ChildWindowFromPointEx(h, pt, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
            if (IsEditCtl(c)) TypingOn(h, c);
            else if (g_typing) TypingOff(h);
        }
        break;
    case WM_LBUTTONDOWN:
        if (g_typing) TypingOff(h);
        break;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && g_typing) {
            g_typing = NULL;
            SetWindowLongA(h, GWL_EXSTYLE, GetWindowLongA(h, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
            g_prevFg = NULL;
        }
        break;
    case WM_CREATE: {
        g_wnd = h;                           // layout needs it (CreateWindowExA has not returned yet)
        #define STAT(txt, ss) Scaled(CreateWindowExA(0, "STATIC", txt, WS_CHILD | WS_VISIBLE | (ss) | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, NULL, g_hi, NULL))
        #define CAPS(txt) STAT(txt, SS_OWNERDRAW)
        bak_statusbar_create(h, g_hi, BAK_ID_STATUSBAR);
        g_lbl_title = STAT("bakMap editor", SS_LEFT | SS_CENTERYIMAGE);
        if (g_lbl_title && g_fontTitle) SendMessageA(g_lbl_title, WM_SETFONT, (WPARAM)g_fontTitle, TRUE);
        g_status  = STAT("", SS_OWNERDRAW);                       // painted in WM_DRAWITEM (compact coloured line)
        g_status2 = STAT("", SS_LEFT | SS_PATHELLIPSIS | SS_NOPREFIX | SS_CENTERYIMAGE);   // path text: ellipsis in the middle
        g_cap_edit  = CAPS("Edit (modes / actions / clean up)");
        g_cap_stage = CAPS("Stage actions");
        g_cap_tools = CAPS("Tools");
        // row 1: mode control (PLACE / DELETE are separate modes now)
        MakeButton("EDIT MODE",       IDC_BTN_EDITMODE,  0, 0, 0, 0, h);
        MakeButton("PLACE mode",      IDC_BTN_MODEPLACE, 0, 0, 0, 0, h);
        MakeButton("DELETE mode",     IDC_BTN_MODEDEL,   0, 0, 0, 0, h);
        MakeButton("scan aim",        IDC_BTN_SCAN,      0, 0, 0, 0, h);
        // row 2: the four actions, with undo for BOTH kinds of delete
        MakeButton("place prop",      IDC_BTN_PLACE,     0, 0, 0, 0, h);
        MakeButton("delete at cursor", IDC_BTN_DEL,      0, 0, 0, 0, h);
        MakeButton("undo place",      IDC_BTN_UNDO,      0, 0, 0, 0, h);
        MakeButton("UNDO DELETE",     IDC_BTN_UNDODEL,   0, 0, 0, 0, h);
        // row 3: cleanup
        MakeButton("restore all",     IDC_BTN_RESTORE,   0, 0, 0, 0, h);
        MakeButton("sweep ghosts",    IDC_BTN_SWEEP,     0, 0, 0, 0, h);
        MakeButton("clear props",     IDC_BTN_CLEARP,    0, 0, 0, 0, h);
        MakeButton("delete SELECTED row", IDC_BTN_DELIST, 0, 0, 0, 0, h);
        // row 4: stages
        MakeButton("commit stage (saves it)", IDC_BTN_COMMIT, 0, 0, 0, 0, h);
        MakeButton("use SELECTED",    IDC_BTN_USE,       0, 0, 0, 0, h);
        MakeButton("stage OFF",       IDC_BTN_STAGEOFF,  0, 0, 0, 0, h);
        // row 5: the mesh browser (separate window with sizes + proportions) + NPC Director
        MakeButton("MESH BROWSER",    IDC_BTN_BROWSER,   0, 0, 0, 0, h);
        MakeButton("NPC DIRECTOR",    IDC_BTN_NPCDIR,    0, 0, 0, 0, h);
        MakeButton("USABLE PROPS...", IDC_BTN_USABLE,    0, 0, 0, 0, h);
        MakeButton("GRAB / MOVE",     IDC_BTN_GRAB,      0, 0, 0, 0, h);
        MakeButton("COPY MESH",       IDC_BTN_EYEDROP,   0, 0, 0, 0, h);
        g_lbl_commit = STAT("Crosshair = red box.  GRAB moves a prop, COPY MESH copies it, USABLE = NPC seats / beds.", SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX | SS_CENTERYIMAGE);
        g_lbl_stages = CAPS("Stages");
        g_lbl_ataim = CAPS("At aim (dbl-click = delete)");
        g_stagelist = Scaled(CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_STAGELIST, g_hi, NULL));
        g_listaim   = Scaled(CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_LISTAIM, g_hi, NULL));
        bt_dark(g_stagelist, 0); bt_dark(g_listaim, 0);
        g_lbl_meshlib = CAPS("Mesh library (dbl-click = use)");
        g_list   = Scaled(CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_LIST, g_hi, NULL));
        bt_dark(g_list, 0);
        g_meshpath = Scaled(CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_MESHPATH, g_hi, NULL));
        MakeButton("use mesh", IDC_BTN_MESHSET, 0, 0, 0, 0, h);
        g_lbl_stagename = CAPS("Stage name (commit / use selected)");
        g_stageedit = Scaled(CreateWindowExA(0, "EDIT", "ruins_a", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_STAGEEDIT, g_hi, NULL));
        // filter boxes are created last so they sit on top of their caption rows
        g_search = Scaled(CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_SEARCH, g_hi, NULL));
        g_stagefilter = Scaled(CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, (HMENU)IDC_STAGEFILTER, g_hi, NULL));
        bt_dark(g_meshpath, 1); bt_dark(g_stageedit, 1); bt_dark(g_search, 1); bt_dark(g_stagefilter, 1);
        g_fltStage.lb = g_stagelist; g_fltStage.ed = g_stagefilter; g_fltStage.f = g_font; g_fltStage.fb = g_fontB;
        #undef CAPS
        #undef STAT
        SetTimer(h, PALETTE_TIMER, 200, NULL);
        LoadCatalog();
        RebuildFilter();
        RefreshStageList();

        RECT rc; GetClientRect(h, &rc);
        LayoutPalette(rc.right - rc.left, rc.bottom - rc.top);
        return 0;
    }
    case WM_TIMER: {
        {   // the gold ACTIVE state of the mode buttons follows the core (hotkeys change it too)
            static int lm = -1, le = -1;
            int m2 = bak_core_get_mode(), e2 = bak_core_edit_mode();
            if (m2 != lm || e2 != le) {
                lm = m2; le = e2;
                InvalidateRect(GetDlgItem(h, IDC_BTN_MODEPLACE), NULL, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_BTN_MODEDEL), NULL, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_BTN_EDITMODE), NULL, FALSE);
            }
        }
        int valid = 0; const char* hit = "";
        const float* aim = bak_core_get_aim(&valid, &hit);
        const float* pp = NULL; int pv = 0;
        pp = bak_core_get_player(&pv);
        char buf[400];
        {   // line 1: compact coloured line (WM_DRAWITEM); repaint only when something changed
            int e = bak_core_edit_mode(), d = bak_core_get_mode(), hd = bak_core_hidden_count(), am = (valid && aim) ? 1 : 0, pl = pv ? 1 : 0;
            if (e != g_st_edit || d != g_st_del || hd != g_st_hidden || am != g_st_aim || pl != g_st_player || g_catalog_n != g_st_meshes) {
                g_st_edit = e; g_st_del = d; g_st_hidden = hd; g_st_aim = am; g_st_player = pl; g_st_meshes = g_catalog_n;
                InvalidateRect(g_status, NULL, FALSE);
            }
        }
        // line 2: the selected mesh / the delete-mode hint (only touched when the text changes)
        {
            int isDel = bak_core_get_mode();
            const char* sel = "";
            int i = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            static char selbuf[256];
            if (i >= 0 && i < g_filtered_n) { strcpy(selbuf, g_filtered[i]); sel = selbuf; }
            if (isDel) _snprintf(buf, sizeof(buf), "DELETE mode: +/- or Tab cycle the target, 2 deletes");
            else       _snprintf(buf, sizeof(buf), "mesh: %s", sel[0] ? sel : "(none)");
            buf[sizeof(buf) - 1] = 0;
            static char lastb[400];
            if (strcmp(buf, lastb)) { strcpy(lastb, buf); SetWindowTextA(g_status2, buf); }
        }
        RefreshAimList();
        RefreshStageList();
        // keep it above the game (ReShade/DLSS overlays re-assert themselves)
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)l;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(20)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)l;
        if (di->CtlType == ODT_BUTTON) {
            // the live mode buttons carry the gold ACTIVE state (read from the core, so it cannot lie)
            int active = 0;
            if (di->CtlID == IDC_BTN_MODEPLACE) active = (bak_core_get_mode() == 0);
            else if (di->CtlID == IDC_BTN_MODEDEL) active = (bak_core_get_mode() == 1);
            else if (di->CtlID == IDC_BTN_EDITMODE) active = bak_core_edit_mode();
            bt_btn_active(di->hwndItem, active);
            bt_draw_button(di, g_font, g_fontB);
            return TRUE;
        }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontB); return TRUE; }
        if (di->CtlType == ODT_STATIC && di->hwndItem == g_status) { DrawStatusLine(di); return TRUE; }
        if (di->CtlType == ODT_STATIC) { bt_draw_caption(di, g_font); return TRUE; }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w;
        HWND c = (HWND)l;
        SetBkColor(dc, BT_BG);
        SetTextColor(dc, c == g_lbl_title ? BT_GOLD_HI : c == g_status ? BT_TEXT : c == g_status2 ? RGB(232, 190, 96) : BT_DIM);
        return (LRESULT)g_bg;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = (HDC)w; SetTextColor(dc, BT_TEXT); SetBkColor(dc, BT_PANEL);
        return (LRESULT)g_fg_btn;
    }
    case WM_ERASEBKGND: {
        RECT rc; GetClientRect(h, &rc); FillRect((HDC)w, &rc, g_bg); return 1;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        char mesh[256] = { 0 };
        switch (id) {
        case IDC_BTN_EDITMODE: PutCmd("edmode"); break;
        case IDC_BTN_SCAN:     PutNCmd("scan_aim"); break;
        case IDC_BTN_DEL:      PutCmd("del"); break;
        case IDC_BTN_RESTORE: {              // destructive: second press within 6 s
            static DWORD ask = 0;
            DWORD now = GetTickCount();
            if (ask && (now - ask) < 6000) { ask = 0; PutNCmd("restore_all"); }
            else { ask = now ? now : 1; bak_statusbar_notice("press again to RESTORE ALL hidden objects (6 s)"); }
            break;
        }
        case IDC_BTN_PLACE:    PutCmd("place"); break;
        case IDC_BTN_UNDO:     PutCmd("undo"); break;
        case IDC_BTN_MODEPLACE: PutCmd("mode|place"); break;
        case IDC_BTN_MODEDEL:   PutCmd("mode|delete"); break;
        case IDC_BTN_UNDODEL:   PutCmd("undodel"); break;
        case IDC_BTN_BROWSER:   bak_browser_toggle(); break;
        case IDC_BTN_NPCDIR:    bak_npc_palette_start(); break;
        case IDC_BTN_DELIST:    DeleteAimRow(); break;
        case IDC_BTN_COMMIT:
            ReadStageName();
            PutCmdF("commit|%s", g_stage_name);
            break;
        case IDC_BTN_SWEEP:   PutCmd("clearghosts"); break;
        case IDC_BTN_CLEARP:  PutCmd("clearprops"); break;
        case IDC_BTN_USE:     {
            int i = StageSelIdx();
            if (i >= 0) {
                PutCmdF("use|%s", g_stage_rows[i]);
                SetWindowTextA(g_stageedit, g_stage_rows[i]);
                strncpy(g_stage_name, g_stage_rows[i], sizeof(g_stage_name) - 1);
            } else {
                SetWindowTextA(g_status, "select a stage in the STAGES list first");
            }
            break;
        }
        case IDC_BTN_STAGEOFF: PutCmd("off"); break;
        case IDC_BTN_USABLE:   bak_usable_browser_toggle(); break;          // NPC usable props: own browser window
        case IDC_BTN_GRAB:     PutCmd("grab"); break;
        case IDC_BTN_EYEDROP:  PutCmd("eyedrop"); break;
        case IDC_BTN_MESHSET:
            GetWindowTextA(g_meshpath, mesh, sizeof(mesh) - 1);
            if (mesh[0]) { char line[300]; _snprintf(line, sizeof(line), "meshset|%s", mesh); PutCmd(line); }
            break;
        case IDC_SEARCH:
            if (HIWORD(w) == EN_CHANGE) RebuildFilter();
            break;
        }
        if (id == IDC_STAGEFILTER && HIWORD(w) == EN_CHANGE) bt_flt_edit_changed(&g_fltStage);
        if (id == IDC_LISTAIM && HIWORD(w) == LBN_DBLCLK) DeleteAimRow();
        if (id == IDC_STAGELIST && (HIWORD(w) == LBN_SELCHANGE || HIWORD(w) == LBN_DBLCLK)) {
            int i = StageSelIdx();
            if (i >= 0) {
                SetWindowTextA(g_stageedit, g_stage_rows[i]);
                strncpy(g_stage_name, g_stage_rows[i], sizeof(g_stage_name) - 1);
                g_stage_name[sizeof(g_stage_name) - 1] = 0;
                if (HIWORD(w) == LBN_DBLCLK) {
                    PutCmdF("use|%s", g_stage_rows[i]);
                }
            } else {
                SetWindowTextA(g_status, "no stage selected");
            }
        }
        if (id == IDC_LIST && (HIWORD(w) == LBN_SELCHANGE || HIWORD(w) == LBN_DBLCLK)) {
            int i = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            if (i >= 0 && i < g_filtered_n) {
                SetWindowTextA(g_meshpath, g_filtered[i]);
                if (HIWORD(w) == LBN_DBLCLK) {         // double-click = use it now
                    char line[300];
                    _snprintf(line, sizeof(line), "meshset|%s", g_filtered[i]);
                    PutCmd(line);
                }
            }
        }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        int minH = S(500);
        if (g_stagelist && g_wnd) {                       // minimum height = what the layout needs with the lists at their minimum
            RECT wr, cr; GetWindowRect(h, &wr); GetClientRect(h, &cr);
            minH = LayoutPaletteEx(cr.right - cr.left, 0, 1) + (wr.bottom - wr.top) - (cr.bottom - cr.top);
        }
        bt_minmax((MINMAXINFO*)l, S(560), minH);
        return 0;
    }
    case WM_EXITSIZEMOVE:
        bt_ui_save("map", h);
        return 0;
    case WM_SIZE: {
        if (w != SIZE_MINIMIZED) {
            LayoutPalette(LOWORD(l), HIWORD(l));
        }
        return 0;
    }
    case WM_NCHITTEST: {
        // drag only by the 26 px title strip; everything else is normal UI
        LRESULT r = DefWindowProcA(h, m, w, l);
        if (r != HTCLIENT) return r;
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        return (p.y < S(8) + bak_statusbar_height(h) + PGAP + PBH) ? HTCAPTION : HTCLIENT;
    }
    case WM_CLOSE:
        bt_ui_save("map", h);
        ShowWindow(h, SW_HIDE);                // hide, don't destroy (game session keeps it)
        return 0;
    case WM_DESTROY:
        KillTimer(h, PALETTE_TIMER); g_wnd = NULL;
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static DWORD WINAPI PaletteThread(LPVOID arg)
{
    (void)arg;
    // The game process is per-monitor DPI aware, so GetDpiForSystem() can lie:
    // take the DPI of the monitor the GAME (foreground window) is actually on.
    HWND fg = GetForegroundWindow();
    int d = (int)(fg ? GetDpiForWindow(fg) : 0);
    int ds = (int)GetDpiForSystem();
    {   // same dpi source as the Director + status bar (device caps), so all three windows use identical pixel fonts
        HDC sdc = GetDC(NULL); int dc2 = sdc ? GetDeviceCaps(sdc, LOGPIXELSY) : 0; if (sdc) ReleaseDC(NULL, sdc);
        g_dpi = dc2 >= 96 ? dc2 : ((d >= 96) ? d : ds);
    }
    if (g_dpi < 96) g_dpi = 96;
    g_sc = (float)g_dpi / 96.0f;
    bak_core_note("palette: dpi window=%d system=%d -> scale %.2f", d, ds, g_sc);
    g_font = bt_font(BT_PX_BODY, g_dpi, 0);
    g_fontB = bt_font(BT_PX_BODY, g_dpi, 1);
    g_fontTitle = bt_font(BT_PX_TITLE, g_dpi, 1);
    g_bg = CreateSolidBrush(BT_BG);
    g_fg_btn = CreateSolidBrush(BT_PANEL);
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_bg;
    wc.lpszClassName = "bakMapPalette";
    RegisterClassA(&wc);
    bak_browser_init(g_hi, g_font, g_dpi);   // loads mesh_meta.txt + registers its classes
    bak_usable_browser_init(g_hi, g_font, g_dpi);   // usable props browser (usable_info.txt)

    RECT wa = { 0 };
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int W = S(680), H = S(1000);
    if (W > wa.right - wa.left - S(20)) W = wa.right - wa.left - S(20);
    if (H > wa.bottom - wa.top - S(20)) H = wa.bottom - wa.top - S(20);
    int X = wa.right - W - S(24), Y = wa.top + S(10);
    bt_ui_load("map", &X, &Y, &W, &H);             // size + position of the last session
    g_wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, "bakMap editor",
                            WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                            X, Y, W, H,
                            NULL, NULL, g_hi, NULL);
    if (!g_wnd) {
        bak_core_note("palette: CreateWindow FAILED err=%lu", GetLastError());
        return 0;
    }
    RECT r; GetWindowRect(g_wnd, &r);
    bak_core_note("palette: window up hwnd=%p visible=%d dpi=%d scale=%.2f rect=%ld,%ld..%ld,%ld work=%ld,%ld..%ld,%ld catalog=%d",
                  (void *)g_wnd, IsWindowVisible(g_wnd) ? 1 : 0, g_dpi, g_sc,
                  r.left, r.top, r.right, r.bottom,
                  wa.left, wa.top, wa.right, wa.bottom, g_catalog_n);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        // Enter / Esc in a text field: keyboard back to the game (same hand-back as the NPC Director)
        if (msg.message == WM_KEYDOWN && g_typing && msg.hwnd == g_typing &&
            (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE)) {
            TypingOff(g_wnd);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}

// ---- stage persistence (next to the plugin DLL, written/read natively) -----
// Lua has no file IO, so the editor hands its stage text here and reads it back
// on load. Line format (trivially parseable from Lua, human-readable):
//   stage|<name>|<label>
//   rem|<mesh>|<x> <y> <z>
//   prop|<mesh>|<x> <y> <z>|<yaw>|<scale>
static char g_stages_path[MAX_PATH] = { 0 };
// 2 MiB (2026-11-01: the 128 KiB buffer cut a 138,701-byte stage file to 15 of 24 stages, and the editor saved the cut
// copy back over the real one). A file that still does not fit is refused for saving (g_stages_cut), never written back.
static char g_stages_text[BAK_STAGE_TEXT_MAX];
static int  g_stages_read = 0;
static int  g_stages_cut = 0;

static const char *StagesPath(void)
{
    if (g_stages_path[0]) return g_stages_path;
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&StagesPath, &self);
    char dir[MAX_PATH] = { 0 };
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\');
    if (s) s[1] = 0;
    _snprintf(g_stages_path, sizeof(g_stages_path), "%s\\bak_stages.txt", dir);
    return g_stages_path;
}

// A save rewrites the whole stage file in place, so re-targeting a save at the wrong stage id
// silently replaces another stage's work (lost gatehouse_construction on 2026-10-28 that way). Keep
// the text we are about to overwrite, stamped, and hold the newest 20 per file.
static void BakStageBackupPath(const char* path, char* out, size_t outSize)
{
    const char* slash = strrchr(path, '\\');
    const char* file = slash ? slash + 1 : path;
    const char* dot = strrchr(file, '.');
    char stamp[32];
    time_t now = time(NULL);
    struct tm* lt = localtime(&now);
    size_t dirlen = (size_t)(file - path);
    if (lt) strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", lt);
    else    _snprintf(stamp, sizeof(stamp), "unknown");
    if (dot)
        _snprintf(out, outSize, "%.*s%.*s_autobak_%s%s", (int)dirlen, path, (int)(dot - file), file, stamp, dot);
    else
        _snprintf(out, outSize, "%.*s%s_autobak_%s.txt", (int)dirlen, path, file, stamp);
    out[outSize - 1] = 0;
}

static void BakStageBackupPrune(const char* path, int keep)
{
    const char* slash = strrchr(path, '\\');
    const char* file = slash ? slash + 1 : path;
    const char* dot = strrchr(file, '.');
    char pattern[MAX_PATH + 64], dir[MAX_PATH + 8];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int n = 0, i;
    char names[64][MAX_PATH + 64];
    size_t dirlen = (size_t)(file - path);
    if (dot)
        _snprintf(pattern, sizeof(pattern), "%.*s%.*s_autobak_*.%s", (int)dirlen, path, (int)(dot - file), file, dot + 1);
    else
        _snprintf(pattern, sizeof(pattern), "%.*s%s_autobak_*.txt", (int)dirlen, path, file);
    _snprintf(dir, sizeof(dir), "%.*s", (int)dirlen, path);
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < 64)
            _snprintf(names[n++], sizeof(names[0]), "%s%s", dir, fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (n <= keep) return;
    // names carry the timestamp, so a descending sort puts the newest first
    for (i = 0; i < n - 1; i++) {
        int j;
        for (j = i + 1; j < n; j++) {
            if (strcmp(names[j], names[i]) > 0) {
                char tmp[MAX_PATH + 64];
                strcpy(tmp, names[i]); strcpy(names[i], names[j]); strcpy(names[j], tmp);
            }
        }
    }
    for (i = keep; i < n; i++) DeleteFileA(names[i]);
}

static void BakStageBackupFile(const char* path)
{
    FILE* src = fopen(path, "rb");
    char bak[MAX_PATH + 64];
    char buf[8192];
    size_t got;
    FILE* dst;
    if (!src) return;
    BakStageBackupPath(path, bak, sizeof(bak));
    dst = fopen(bak, "wb");
    if (!dst) { fclose(src); return; }
    while ((got = fread(buf, 1, sizeof(buf), src)) > 0) fwrite(buf, 1, got, dst);
    fclose(dst);
    fclose(src);
    BakStageBackupPrune(path, 20);
}

__declspec(dllexport) int bak_core_save_stages(const char *text)
{
#ifdef BAK_RUNTIME_ONLY
    // Public build: the shipped bak_stages.txt is read-only content. The stage the story wants is derived
    // from the quest state on every load (bak_stage.lua StageReapplyTick: storyWants() before the saved
    // "active|" line), so nothing player-visible is lost by not rewriting it. Returns 0 = "not written".
    (void)text;
    return 0;
#endif
    if (!text || !text[0]) return 0;
    if (g_stages_cut) { bak_core_note("save_stages: REFUSED - the stage file was larger than the buffer on load, saving would cut it"); return 0; }
    BakStageBackupFile(StagesPath());
    FILE* f = fopen(StagesPath(), "w");
    if (!f) { bak_core_note("save_stages: cannot write %s", StagesPath()); return 0; }
    fputs(text, f);
    fclose(f);
    // Double-write backups to workspace saved_stages and mod plugins directory (paths derived from the DLL location)
    char p_ws[MAX_PATH], p_mod[MAX_PATH];
    bak_ws_path(p_ws, sizeof(p_ws), "saved_stages\\bak_stages.txt");
    bak_ws_path(p_mod, sizeof(p_mod), "mod\\KCSE\\Plugins\\bak_stages.txt");
    BakStageBackupFile(p_ws);
    FILE* f_ws = fopen(p_ws, "w");
    if (f_ws) { fputs(text, f_ws); fclose(f_ws); }
    BakStageBackupFile(p_mod);
    FILE* f_mod = fopen(p_mod, "w");
    if (f_mod) { fputs(text, f_mod); fclose(f_mod); }

    // keep the in-memory copy in sync so the palette list refreshes at once
    strncpy(g_stages_text, text, sizeof(g_stages_text) - 1);
    g_stages_text[sizeof(g_stages_text) - 1] = 0;
    g_stages_read = 1;
    bak_core_note("stages saved to %s (%d bytes)", StagesPath(), (int)strlen(text));
    return 1;
}

// read once, then cached (the palette reads it again via the file after a commit)
__declspec(dllexport) const char *bak_core_load_stages(void)
{
    if (g_stages_read) return g_stages_text;
    g_stages_read = 1;
    g_stages_text[0] = 0;
    FILE* f = fopen(StagesPath(), "rb");
    if (!f) {
        char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "saved_stages\\bak_stages.txt");
        f = fopen(p, "rb");
    }
    if (!f) {
        char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "mod\\KCSE\\Plugins\\bak_stages.txt");
        f = fopen(p, "rb");
    }
    if (!f) { bak_core_note("load_stages: no file at %s", StagesPath()); return g_stages_text; }
    size_t n = fread(g_stages_text, 1, sizeof(g_stages_text) - 1, f);
    g_stages_cut = (n == sizeof(g_stages_text) - 1 && fgetc(f) != EOF);
    fclose(f);
    g_stages_text[n] = 0;
    bak_core_note("load_stages: %d bytes read%s", (int)n, g_stages_cut ? " - FILE LARGER THAN THE BUFFER: saving is OFF" : "");
    return g_stages_text;
}

// the palette re-reads the file after a commit instead of trusting the cache
__declspec(dllexport) void bak_core_stages_reload(void) { g_stages_read = 0; g_stages_text[0] = 0; }

// ---- catalogue exposed to mod Lua (the editor cycles ALL meshes) ----------
__declspec(dllexport) int bak_core_mesh_count(void)
{
    if (!g_catalog_n) LoadCatalog();
    return g_catalog_n;
}

__declspec(dllexport) const char *bak_core_mesh_at(int index)
{
    if (!g_catalog_n) LoadCatalog();
    if (index < 1 || index > g_catalog_n) return "";
    return g_catalog[index - 1];
}

void bak_palette_start(void)
{
    bak_core_note("palette: start called (existing hwnd=%p)", (void *)g_wnd);
    if (g_wnd) { ShowWindow(g_wnd, SW_SHOW); SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); return; }
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&PaletteThread, &self);
    g_hi = (HINSTANCE)self;
    HANDLE th = CreateThread(NULL, 0, PaletteThread, NULL, 0, NULL);
    if (th) CloseHandle(th);
}

__declspec(dllexport) void bak_palette_close(void)
{
    if (g_wnd && IsWindow(g_wnd)) {
        ShowWindow(g_wnd, SW_HIDE);
    }
}
