/* bakMap MESH BROWSER - a second floating window: searchable mesh list grouped by
   folder, real per-mesh dimensions read from the CGF container, a to-scale preview
   pane, and one-click handoff to the in-world ghost (the game renders the true
   shape; the pane shows proportions and size).

   Preview honesty: the pane draws a scaled box from the bounds extents. A rendered
   silhouette would need the compacted (quantised) vertex streams decoded, which is
   not done yet - so the box says "proportions", never "this is the shape".
*/
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bak_palette.h"
#include "bak_image.h"
#include "bak_theme.h"

static void PushToEditor(void);          /* defined below, used by the grid */
static void GridSync(void);

#define BR_W            900
#define BR_H            616
#define BR_ID_SEARCH    201
#define BR_ID_CAT       202
#define BR_ID_LIST      203
#define BR_ID_INFO      204
#define BR_ID_PREVIEW   205
#define BR_ID_USE       206
#define BR_ID_CLOSE     207
#define BR_MAX_ROWS     1200

typedef struct { char path[256]; float dx, dy, dz; int has; } Mesh;
typedef struct { char name[72]; int start, count; } Cat;

static HWND   g_br = NULL, g_search = NULL, g_cat = NULL, g_list = NULL,
              g_info = NULL, g_preview = NULL;
static HWND   g_title_lbl = NULL, g_btn_use = NULL, g_btn_close = NULL;
static HFONT  g_font = NULL, g_fontB = NULL;
static float  g_sc = 1.0f;
static int    g_dpi = 96;
#define S(v)  ((int)((v) * g_sc + 0.5f))

static Mesh*  g_mesh = NULL;          // sorted by (category, basename)
static int    g_n = 0;
static Cat    g_cats[200];
static int    g_nCat = 0;
static int*   g_rows = NULL;          // indices into g_mesh for the current filter
static int    g_nRows = 0;
static int    g_sel = -1;             // selected row
static char   g_title[96] = "";

static HINSTANCE g_hi = NULL;
static HBRUSH    g_panelBrush = NULL;
static HBRUSH    g_bgBrush = NULL;     /* dark, like the palette: the system
                                          BTNFACE brush is near-white and made the
                                          light label text unreadable */

/* ---------------------------------------------------------------- data ---- */
static const char* FilePath(char* buf, size_t n, const char* file)
{
    char dir[MAX_PATH] = { 0 };
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&FilePath, &self);
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\');
    if (s) s[1] = 0;
    _snprintf(buf, n, "%s\\%s", dir, file);
    return buf;
}

/* The browser lists EVERY catalogue mesh; sizes come from mesh_meta.txt where the
   mesh's CGF has bounds chunks, and are shown as "(size n/a)" where it has none.
   Listing only the meta file would hide ~three quarters of the library. */
static int cmpmesh(const void* a, const void* b)
{
    return strcmp(((const Mesh*)a)->path, ((const Mesh*)b)->path);
}

static Mesh* find_mesh(const char* path)
{
    int lo = 0, hi = g_n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(path, g_mesh[mid].path);
        if (c == 0) return &g_mesh[mid];
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return NULL;
}

static void LoadCatalogMeshes(void)
{
    char path[MAX_PATH];
    FILE* f = fopen(FilePath(path, sizeof(path), "mesh_catalog.txt"), "rb");
    if (!f) { bak_core_note("browser: no mesh_catalog.txt at %s", path); return; }
    int cap = 12000, n = 0;
    Mesh* m = (Mesh*)malloc(sizeof(Mesh) * cap);
    char line[512];
    while (fgets(line, sizeof(line), f) && n < cap) {
        char* nl = strpbrk(line, "\r\n");
        if (nl) *nl = 0;
        if (!line[0]) continue;
        _snprintf(m[n].path, sizeof(m[n].path), "%s", line);
        m[n].dx = m[n].dy = m[n].dz = 0.0f;
        m[n].has = 0;
        n++;
    }
    fclose(f);
    qsort(m, n, sizeof(Mesh), cmpmesh);
    g_mesh = m; g_n = n;
    g_rows = (int*)malloc(sizeof(int) * (n > 0 ? n : 1));
    bak_core_note("browser: %d meshes from the catalogue", n);
}

static void LoadDims(void)
{
    char path[MAX_PATH];
    FILE* f = fopen(FilePath(path, sizeof(path), "mesh_meta.txt"), "rb");
    if (!f) { bak_core_note("browser: no mesh_meta.txt (sizes unavailable)"); return; }
    char line[512];
    int filled = 0;
    while (fgets(line, sizeof(line), f)) {
        char* bar = strchr(line, '|');
        if (!bar) continue;
        *bar = 0;
        float dx = 0, dy = 0, dz = 0;
        // mesh_meta.txt is PIPE-separated (path|dx|dy|dz|...), so the format string
        // must expect '|': with a space separator sscanf stopped after field 1 and
        // every lookup failed ("dimensions for 0 of 11510 meshes" in the log).
        if (sscanf(bar + 1, "%f|%f|%f", &dx, &dy, &dz) >= 3) {
            Mesh* m = find_mesh(line);
            if (m) { m->dx = dx; m->dy = dy; m->dz = dz; m->has = 1; filled++; }
        }
    }
    fclose(f);
    bak_core_note("browser: dimensions for %d of %d meshes", filled, g_n);
}

/* category = path prefix after "objects/". A fixed depth is wrong at 11.5k meshes
   (measured): 2 levels leaves a 6,007-mesh bucket, 3 levels makes 1,256 buckets with
   median size 1. So buckets are split ONLY while they exceed CAT_LIMIT, down to
   CAT_MAXDEPTH. Measured on the real catalogue with the headless harness
   (build_cats.bat + test_cats.exe): 175 categories, largest 1,875, no filename
   labels. Depth 5 gives 178 but its 39-char labels are clipped by the list box. */
#define CAT_LIMIT     700
#define CAT_MAXDEPTH  4
#define CAT_MAX       200

static int g_catRows = 0;

/* First `depth` directory components AFTER the leading "objects/". Clamped so the
   file name is NEVER part of a label: without the clamp, shallow paths produced
   1,973 buckets labelled "…/scabbardforcs.cgf" instead of 93 directory groups. */
static void prefix_of(const char* path, int depth, char* out, size_t n)
{
    const char* base = strchr(path, '/');
    base = base ? base + 1 : path;
    char comps[8][48];
    int nc = 0;
    const char* p = base;
    while (*p && nc < 8) {
        const char* e = strchr(p, '/');
        if (!e) break;                                   /* final segment = filename */
        size_t len = (size_t)(e - p);
        if (len && len < sizeof(comps[0])) {
            memcpy(comps[nc], p, len);
            comps[nc][len] = 0;
            nc++;
        }
        p = e + 1;
    }
    int use = (depth < nc) ? depth : nc;
    out[0] = 0;
    for (int i = 0; i < use; i++) {
        if (out[0]) strncat(out, "/", n - strlen(out) - 1);
        strncat(out, comps[i], n - strlen(out) - 1);
    }
    if (!out[0]) strcpy(out, "(shallow)");
}

static void add_cat(const char* label, int start, int count)
{
    if (g_catRows >= CAT_MAX) return;
    _snprintf(g_cats[g_catRows].name, sizeof(g_cats[g_catRows].name), "%s  (%d)", label, count);
    g_cats[g_catRows].start = start;
    g_cats[g_catRows].count = count;
    g_catRows++;
}

/* g_mesh is sorted by full path, so every prefix group is contiguous */
static void build_cats(int start, int end, int depth)
{
    int n = end - start;
    if (n <= 0) return;
    char lab[96];
    prefix_of(g_mesh[start].path, depth, lab, sizeof(lab));
    if (n <= CAT_LIMIT || depth >= CAT_MAXDEPTH) { add_cat(lab, start, n); return; }
    int i = start;
    while (i < end) {
        char key[96], cur[96];
        prefix_of(g_mesh[i].path, depth + 1, key, sizeof(key));
        int j = i + 1;
        while (j < end) {
            prefix_of(g_mesh[j].path, depth + 1, cur, sizeof(cur));
            if (strcmp(cur, key) != 0) break;
            j++;
        }
        build_cats(i, j, depth + 1);
        i = j;
    }
}

static void LoadMeta(void)
{
    LoadCatalogMeshes();
    if (!g_mesh) return;
    LoadDims();

    /* adaptive buckets: split a group only while it is bigger than CAT_LIMIT */
    g_catRows = 0;
    build_cats(0, g_n, 2);
    g_nCat = g_catRows;
    int biggest = 0, bigAt = 0;
    for (int i = 0; i < g_nCat; i++) if (g_cats[i].count > biggest) { biggest = g_cats[i].count; bigAt = i; }
    /* the largest bucket's label is logged so a filename-as-category regression is
       visible in the log instead of only in the UI */
    bak_core_note("browser: %d meshes in %d categories (largest %d = %s)",
                  g_n, g_nCat, biggest, g_cats[bigAt].name);
}

/* ------------------------------------------------------------------ grid --
   Image grid replacing the text list: one tile per mesh, drawn from the PNG
   thumbnails generated by make_mesh_thumbs.py. Decoded lazily through GDI+
   (img.cpp) into a small ring cache, so scrolling 11k meshes stays cheap and a
   missing thumbnail degrades to a labelled placeholder rather than a blank cell. */
#define GRID_COLS_MAX 8
#define CACHE_N       256

typedef struct { char key[260]; void* img; } CacheSlot;
static CacheSlot g_cache[CACHE_N];
static int       g_cacheNext = 0;
static HWND      g_grid = NULL;
static int       g_scroll = 0;         /* first visible row */
static int       g_gridCols = 1;
static int       g_thumbOk = 0, g_thumbFail = 0;
static int       g_paintLogged = 0;

static void ThumbPath(const char* meshPath, char* out, size_t n)
{
    char dir[MAX_PATH] = { 0 };
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&ThumbPath, &self);
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\');
    if (s) s[1] = 0;
    char slug[256];
    int j = 0;
    for (const char* p = meshPath; *p && j < (int)sizeof(slug) - 8; ++p)
        slug[j++] = (*p == '/') ? '_' : (char)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
    slug[j] = 0;
    size_t L = strlen(slug);
    if (L > 4 && !strcmp(slug + L - 4, ".cgf")) slug[L - 4] = 0;
    _snprintf(out, n, "%s\\thumbs\\%s.png", dir, slug);
}

static void* ThumbImage(const char* meshPath)
{
    char key[260];
    ThumbPath(meshPath, key, sizeof(key));
    for (int i = 0; i < CACHE_N; i++) {
        if (g_cache[i].img && !strcmp(g_cache[i].key, key)) return g_cache[i].img;
    }
    int slot = g_cacheNext;
    g_cacheNext = (g_cacheNext + 1) % CACHE_N;         /* ring eviction */
    if (g_cache[slot].img) { bakimg_free(g_cache[slot].img); g_cache[slot].img = NULL; }
    void* img = bakimg_load(key);
    if (!img) { g_thumbFail++; if (g_thumbFail <= 3) bak_core_note("thumb load FAILED: %s", key); return NULL; }
    g_thumbOk++;
    _snprintf(g_cache[slot].key, sizeof(g_cache[slot].key), "%s", key);
    g_cache[slot].img = img;
    return img;
}

static int GridRows(void) { return g_nRows > 0 ? (g_nRows + g_gridCols - 1) / g_gridCols : 0; }

/* the grid has a real vertical scrollbar (11k meshes): range = rows, page = rows visible; scroll never passes the end */
static void GridSync(void)
{
    if (!g_grid) return;
    RECT rc; GetClientRect(g_grid, &rc);
    int cw = S(128), ch = S(146);
    g_gridCols = rc.right / cw; if (g_gridCols < 1) g_gridCols = 1;
    if (g_gridCols > GRID_COLS_MAX) g_gridCols = GRID_COLS_MAX;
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
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    int cw = S(128), ch = S(146);
    g_gridCols = W / cw; if (g_gridCols < 1) g_gridCols = 1;
    if (g_gridCols > GRID_COLS_MAX) g_gridCols = GRID_COLS_MAX;

    /* double buffer: the grid redraws on every scroll, and GDI+ blits would flicker */
    HDC mem = CreateCompatibleDC(dcIn);
    HBITMAP bmp = CreateCompatibleBitmap(dcIn, W, H);
    HBITMAP oldb = (HBITMAP)SelectObject(mem, bmp);
    /* A fresh memory DC comes with the stock WHITE_BRUSH selected, and Rectangle()
       FILLS with the selected brush: the per-tile selection outline was painting a
       solid white rectangle over every image. That is the "previews are just white"
       bug. Outlines only from here on. */
    SelectObject(mem, GetStockObject(NULL_BRUSH));

    HBRUSH bg = CreateSolidBrush(BT_PANEL);
    FillRect(mem, &rc, bg); DeleteObject(bg);

    if (!g_nRows) {
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(200, 200, 210));
        if (g_font) SelectObject(mem, g_font);
        RECT t = rc;
        DrawTextA(mem, "nothing matches - clear the search box or pick another category",
                  -1, &t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    }

    int first = g_scroll;
    int rows = GridRows();
    if (rows && first > rows - 1) first = rows - 1;
    if (first < 0) first = 0;
    SetBkMode(mem, TRANSPARENT);
    if (g_font) SelectObject(mem, g_font);

    for (int r = first; r < first + H / ch + 2; r++) {
        for (int c = 0; c < g_gridCols; c++) {
            int idx = r * g_gridCols + c;
            if (idx >= g_nRows) break;
            Mesh* m = &g_mesh[g_rows[idx]];
            int x = c * cw + S(2), y = (r - first) * ch + S(2);
            int boxW = cw - S(4), boxH = S(128);

            void* img = ThumbImage(m->path);
            if (img) {
                bakimg_draw(img, mem, x, y, boxW, boxH);
            } else {
                Rectangle(mem, x, y, x + boxW, y + boxH);   /* outline only */
                SetTextColor(mem, RGB(120, 130, 140));
                RECT tr = { x, y + boxH / 2 - S(8), x + boxW, y + boxH / 2 + S(8) };
                DrawTextA(mem, "no preview", -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }

            int sel = (idx == g_sel);
            HPEN pen = CreatePen(PS_SOLID, sel ? 3 : 1,
                                 sel ? BT_GOLD : RGB(60, 62, 72));
            HPEN op = (HPEN)SelectObject(mem, pen);
            SetBkMode(mem, TRANSPARENT);
            Rectangle(mem, x - 1, y - 1, x + boxW + 1, y + boxH + 1);
            SelectObject(mem, op);
            DeleteObject(pen);

            const char* base = strrchr(m->path, '/');
            base = base ? base + 1 : m->path;
            char lab[64];
            _snprintf(lab, sizeof(lab), "%s", base);
            if (strlen(lab) > 18) { lab[17] = 0; strcat(lab, "..."); }
            SetTextColor(mem, sel ? BT_GOLD_HI : RGB(190, 196, 205));
            RECT lr = { x, y + boxH + S(1), x + boxW, y + boxH + S(15) };
            DrawTextA(mem, lab, -1, &lr, DT_SINGLELINE | DT_CENTER | DT_PATH_ELLIPSIS);
            if (m->has) {
                char dim[48];
                _snprintf(dim, sizeof(dim), "%.1f x %.1f m", m->dx, m->dz);
                SetTextColor(mem, RGB(130, 140, 150));
                RECT dr = { x, y + boxH + S(14), x + boxW, y + boxH + S(27) };
                DrawTextA(mem, dim, -1, &dr, DT_SINGLELINE | DT_CENTER);
            }
        }
    }

    if (!g_paintLogged) {
        g_paintLogged = 1;
        bak_core_note("grid paint: %dx%d px, cols=%d rows=%d shown=%d of %d | thumbs ok=%d failed=%d",
                      W, H, g_gridCols, H / ch + 2, g_nRows, g_n, g_thumbOk, g_thumbFail);
    }
    BitBlt(dcIn, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldb);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static void GridHitTest(LPARAM l, int* outIdx)
{
    *outIdx = -1;
    POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    RECT rc; GetClientRect(g_grid, &rc);
    int W = rc.right - rc.left;
    int cw = S(128), ch = S(146);
    int c = pt.x / cw, r = pt.y / ch + g_scroll;
    if (c < 0 || c >= g_gridCols) return;
    int idx = r * g_gridCols + c;
    if (idx >= 0 && idx < g_nRows) *outIdx = idx;
}

static LRESULT CALLBACK GridProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h, &ps);
        DrawGrid(h, ps.hdc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;                                   /* DrawGrid fills every pixel */
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        int idx; GridHitTest(l, &idx);
        if (idx >= 0) {
            g_sel = idx;
            PushToEditor();
            SetFocus(h);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA;          /* +3 rows notches */
        g_scroll -= d * 3;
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
        if (w == VK_DOWN)      g_scroll += 1;
        else if (w == VK_UP)   g_scroll -= 1;
        else if (w == VK_NEXT) g_scroll += 6;
        else if (w == VK_PRIOR) g_scroll -= 6;
        else return DefWindowProcA(h, m, w, l);
        GridSync();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---------------------------------------------------------------- filter -- */
static void RebuildRows(void)
{
    char q[128] = { 0 };
    GetWindowTextA(g_search, q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += (char)32;

    int ci = (int)SendMessageA(g_cat, LB_GETCURSEL, 0, 0);
    int start = 0, end = g_n;
    if (ci > 0 && ci - 1 < g_nCat) {           /* row 0 = (all) */
        start = g_cats[ci - 1].start;
        end = start + g_cats[ci - 1].count;
    }

    g_nRows = 0;
    for (int i = start; i < end && g_nRows < g_n; i++) {
        if (q[0]) {
            const char* base = strrchr(g_mesh[i].path, '/');
            base = base ? base + 1 : g_mesh[i].path;
            if (!strstr(base, q) && !strstr(g_mesh[i].path, q)) continue;
        }
        g_rows[g_nRows++] = i;
    }

    /* the grid paints itself; the old text list is gone */
    g_scroll = 0;
    if (g_sel >= g_nRows) g_sel = g_nRows ? 0 : -1;
    char info[128];
    _snprintf(info, sizeof(info), "%d of %d meshes shown - click a tile to preview it in the world",
              g_nRows, g_n);
    SetWindowTextA(g_info, info);
    if (g_grid) { GridSync(); InvalidateRect(g_grid, NULL, FALSE); UpdateWindow(g_grid); }
    if (g_preview) InvalidateRect(g_preview, NULL, TRUE);
}

/* send the selection to the editor: the in-world ghost is the true-shape preview */
static void PushToEditor(void)
{
    if (g_sel < 0 || g_sel >= g_nRows) return;
    Mesh* m = &g_mesh[g_rows[g_sel]];
    strcpy(g_title, m->path);
    char line[320];
    _snprintf(line, sizeof(line), "meshset|%s", m->path);
    bak_enq(line);
    if (g_grid) InvalidateRect(g_grid, NULL, FALSE);      /* repaint the selection */
    if (g_preview) InvalidateRect(g_preview, NULL, TRUE);
}

/* -------------------------------------------------------------- preview --- */
/* Draw a to-scale wireframe box (isometric) + size text. Proportions only: the
   rendered silhouette needs the quantised vertex streams (not decoded yet). */
static void DrawPreviewBox(HWND h, HDC dc)
{
    RECT rc; GetClientRect(h, &rc);
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    int w = rc.right - rc.left, hh = rc.bottom - rc.top;

    HBRUSH bg = CreateSolidBrush(RGB(18, 20, 24));
    FillRect(dc, &rc, bg); DeleteObject(bg);

    Mesh* m = (g_sel >= 0 && g_sel < g_nRows) ? &g_mesh[g_rows[g_sel]] : NULL;
    SetBkMode(dc, TRANSPARENT);
    HFONT old = g_font ? (HFONT)SelectObject(dc, g_font) : NULL;
    SetTextColor(dc, RGB(226, 229, 236));

    if (!m) {
        DrawTextA(dc, "select a mesh - the box below shows its real proportions,"
                      " the game shows the shape", -1, &rc,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (old) SelectObject(dc, old);
        return;
    }
    /* name always shown */
    {
        char nm[256];
        _snprintf(nm, sizeof(nm), "%s", strrchr(m->path, '/') ? strrchr(m->path, '/') + 1 : m->path);
        RECT t1 = rc; t1.top = rc.top + 2;
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextA(dc, nm, -1, &t1, DT_SINGLELINE | DT_CENTER);
    }
    if (!m->has) {
        RECT t2 = rc; t2.top = rc.top + 24; t2.bottom = rc.bottom - 4;
        SetTextColor(dc, RGB(190, 190, 200));
        DrawTextA(dc, "this mesh's CGF carries no bounds chunk, so its size is unknown -"
                      " the in-world ghost still shows it", -1, &t2,
                  DT_WORDBREAK | DT_CENTER | DT_TOP);
        if (old) SelectObject(dc, old);
        return;
    }
    float big = m->dx; if (m->dy > big) big = m->dy; if (m->dz > big) big = m->dz;
    if (big <= 0.0f) big = 1.0f;
    float px = (float)(w * 0.42) / big;               /* scale: metres to pixels */
    float dxs = m->dx * px, dys = m->dy * px, dzs = m->dz * px;

    /* isometric box: front face offset by half depth */
    float ox = dzs * 0.42f, oy = dzs * 0.26f;
    POINT a[8] = {
        { (int)(cx - dxs/2),      (int)(cy + dys/2) },
        { (int)(cx + dxs/2),      (int)(cy + dys/2) },
        { (int)(cx + dxs/2),      (int)(cy - dys/2) },
        { (int)(cx - dxs/2),      (int)(cy - dys/2) },
        { (int)(cx - dxs/2 + ox), (int)(cy + dys/2 - oy) },
        { (int)(cx + dxs/2 + ox), (int)(cy + dys/2 - oy) },
        { (int)(cx + dxs/2 + ox), (int)(cy - dys/2 - oy) },
        { (int)(cx - dxs/2 + ox), (int)(cy - dys/2 - oy) },
    };
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(120, 200, 140));
    HPEN thin = CreatePen(PS_SOLID, 1, RGB(70, 120, 84));
    HPEN op = (HPEN)SelectObject(dc, pen);
    Polygon(dc, a, 4);
    SelectObject(dc, thin);
    for (int i = 0; i < 4; i++) { MoveToEx(dc, a[i].x, a[i].y, NULL); LineTo(dc, a[i+4].x, a[i+4].y); }
    Polygon(dc, &a[4], 4);
    SelectObject(dc, op);
    DeleteObject(pen); DeleteObject(thin);

    char txt[256];
    _snprintf(txt, sizeof(txt), "%s", strrchr(m->path, '/') ? strrchr(m->path, '/') + 1 : m->path);
    RECT t1 = rc; t1.top = rc.top + 2;
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextA(dc, txt, -1, &t1, DT_SINGLELINE | DT_CENTER);
    _snprintf(txt, sizeof(txt), "%.2f x %.2f x %.2f m   (proportions only)", m->dx, m->dy, m->dz);
    RECT t2 = rc; t2.bottom = rc.bottom - 2; t2.top = rc.bottom - 20;
    SetTextColor(dc, RGB(160, 200, 170));
    DrawTextA(dc, txt, -1, &t2, DT_SINGLELINE | DT_CENTER);
    if (old) SelectObject(dc, old);
}

static LRESULT CALLBACK PrevProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; BeginPaint(h, &ps);
        DrawPreviewBox(h, ps.hdc);
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

/* -------------------------------------------------------------- window ---- */
static void LayoutBrowser(int cx, int cy)
{
    if (!g_br || cx <= 0 || cy <= 0) return;
    int pad = S(8), gap = S(6), rowH = S(26);
    int catW = S(230);
    int y = pad;
    { HWND sb = GetDlgItem(g_br, BAK_ID_STATUSBAR); if (sb) MoveWindow(sb, pad, y, cx - pad * 2, bak_statusbar_height(g_br), TRUE); }
    y += bak_statusbar_height(g_br) + gap;
    if (g_title_lbl) MoveWindow(g_title_lbl, pad, y, cx - pad * 2, rowH, TRUE);          // title row = drag strip
    y += rowH + gap;

    int btnW = S(120);
    int closeX = cx - pad - S(80);
    int useX = closeX - gap - btnW;
    int searchW = useX - gap - pad;
    if (searchW < S(80)) searchW = S(80);
    if (g_search) MoveWindow(g_search, pad, y, searchW, rowH, TRUE);
    if (g_btn_use) MoveWindow(g_btn_use, useX, y, btnW, rowH, TRUE);
    if (g_btn_close) MoveWindow(g_btn_close, closeX, y, S(80), rowH, TRUE);
    y += rowH + gap;

    int infoH = S(18);
    int infoY = cy - pad - infoH;
    int contentH = infoY - gap - y;
    if (contentH < S(60)) contentH = S(60);
    if (g_cat) bt_move(g_cat, pad, y, catW, contentH);
    int gridX = pad + catW + gap;
    int gridW = cx - pad - gridX;
    if (gridW < S(100)) gridW = S(100);
    if (g_grid) { MoveWindow(g_grid, gridX, y, gridW, contentH, TRUE); GridSync(); }
    if (g_info) MoveWindow(g_info, pad, infoY, cx - pad * 2, infoH, TRUE);
}

static void MakeBtn(const char* text, int id, int x, int y, int w, int h, HWND parent)
{
    // parent MUST be the WM_CREATE hwnd: g_br is not assigned until
    // CreateWindowExA returns, so WS_CHILD windows parented to it fail silently
    // (the exact bug that hid every palette button for days).
    HWND c = CreateWindowExA(0, "BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_CLIPSIBLINGS,
                             S(x), S(y), S(w), S(h), parent, (HMENU)(INT_PTR)id, g_hi, NULL);
    if (!c) { bak_core_note("browser: button '%s' FAILED to create (gle=%d)", text, (int)GetLastError()); return; }
    if (g_font) SendMessageA(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    bt_btn_attach(c, 0);
    if (id == BR_ID_USE) g_btn_use = c;
    else if (id == BR_ID_CLOSE) g_btn_close = c;
}

static LRESULT CALLBACK BrProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE: {
        bak_statusbar_create(h, g_hi, BAK_ID_STATUSBAR);
        g_title_lbl = CreateWindowExA(0, "STATIC",
            "MESH BROWSER  -  click a tile = in-world ghost (real shape and size)",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS, S(12), S(8), S(876), S(16), h, NULL, g_hi, NULL);
        g_search = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS,
                                   S(12), S(28), S(560), S(20), h, (HMENU)BR_ID_SEARCH, g_hi, NULL);
        bt_dark(g_search, 1);
        SendMessageA(g_search, EM_SETCUEBANNER, TRUE, (LPARAM)L"search meshes (name or path)");
        MakeBtn("use in world", BR_ID_USE, 582, 28, 150, 22, h);
        MakeBtn("close", BR_ID_CLOSE, 738, 28, 150, 22, h);
        g_cat = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT |
                                LBS_OWNERDRAWFIXED | WS_CLIPSIBLINGS, S(12), S(58), S(240), S(520), h, (HMENU)BR_ID_CAT, g_hi, NULL);
        bt_dark(g_cat, 0);
        /* the image grid replaces the text list and the proportions box */
        g_grid = CreateWindowExA(0, "bakMeshGrid", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_CLIPSIBLINGS,
                                 S(260), S(58), S(628), S(520), h, (HMENU)BR_ID_LIST, g_hi, NULL);
        if (!g_grid) bak_core_note("browser: grid window FAILED to create (gle=%d)", (int)GetLastError());
        bt_dark(g_grid, 0);
        g_info = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS,
                                 S(12), S(586), S(876), S(16), h, (HMENU)BR_ID_INFO, g_hi, NULL);

        if (g_title_lbl && g_fontB) SendMessageA(g_title_lbl, WM_SETFONT, (WPARAM)g_fontB, TRUE);
        if (g_search && g_font) SendMessageA(g_search, WM_SETFONT, (WPARAM)g_font, TRUE);
        if (g_cat && g_font) SendMessageA(g_cat, WM_SETFONT, (WPARAM)g_font, TRUE);
        if (g_grid && g_font) SendMessageA(g_grid, WM_SETFONT, (WPARAM)g_font, TRUE);
        if (g_info && g_font) SendMessageA(g_info, WM_SETFONT, (WPARAM)g_font, TRUE);

        SendMessageA(g_cat, LB_ADDSTRING, 0, (LPARAM)"(all categories)");
        for (int i = 0; i < g_nCat; i++) SendMessageA(g_cat, LB_ADDSTRING, 0, (LPARAM)g_cats[i].name);
        SendMessageA(g_cat, LB_SETCURSEL, 0, 0);
        bt_list_extent(g_cat, g_font, g_fontB);
        RebuildRows();

        RECT rc; GetClientRect(h, &rc);
        LayoutBrowser(rc.right - rc.left, rc.bottom - rc.top);
        return 0;
    }
    case WM_GETMINMAXINFO:
        bt_minmax((MINMAXINFO*)l, S(600), S(380) + bak_statusbar_height(h));
        return 0;
    case WM_EXITSIZEMOVE:
        bt_ui_save("mesh", h);
        return 0;
    case WM_SIZE: {
        if (w != SIZE_MINIMIZED) {
            LayoutBrowser(LOWORD(l), HIWORD(l));
            if (g_grid) InvalidateRect(g_grid, NULL, FALSE);
        }
        return 0;
    }
    case WM_NCHITTEST: {
        LRESULT r = DefWindowProcA(h, m, w, l);
        if (r != HTCLIENT) return r;
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        if (p.y < S(8) + bak_statusbar_height(h) + S(6) + S(26)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)l;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(20)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)l;
        if (di->CtlType == ODT_BUTTON) { bt_draw_button(di, g_font, g_fontB); return TRUE; }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontB); return TRUE; }
        break;
    }
    case WM_COMMAND: {
        int id = (int)LOWORD(w);
        if (id == BR_ID_SEARCH && HIWORD(w) == EN_CHANGE) { RebuildRows(); return 0; }
        if (id == BR_ID_CAT && HIWORD(w) == LBN_SELCHANGE) { RebuildRows(); return 0; }
        if (id == BR_ID_USE) { PushToEditor(); return 0; }
        if (id == BR_ID_CLOSE) { bt_ui_save("mesh", h); ShowWindow(h, SW_HIDE); return 0; }
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w;
        SetTextColor(dc, (HWND)l == g_title_lbl ? BT_GOLD_HI : (HWND)l == g_info ? BT_DIM : BT_TEXT);
        SetBkColor(dc, BT_BG);
        return (LRESULT)(g_bgBrush ? g_bgBrush : GetStockObject(BLACK_BRUSH));
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = (HDC)w;
        SetTextColor(dc, BT_TEXT); SetBkColor(dc, BT_PANEL);
        return (LRESULT)g_panelBrush;
    }
    case WM_LBUTTONDOWN: {           /* drag anywhere on title, background or info */
        POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        HWND c = ChildWindowFromPoint(h, pt);
        if (c == h || c == g_info || c == g_title_lbl || pt.y < S(8) + bak_statusbar_height(h) + S(6) + S(26)) {
            ReleaseCapture();
            SendMessageA(g_br, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
        return 0;
    }
    case WM_CLOSE: bt_ui_save("mesh", h); ShowWindow(h, SW_HIDE); return 0;
    case WM_DESTROY: g_br = NULL; return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

void bak_browser_toggle(void)
{
    if (g_br && IsWindow(g_br)) {
        if (IsWindowVisible(g_br)) ShowWindow(g_br, SW_HIDE);
        else { ShowWindow(g_br, SW_SHOW); SetWindowPos(g_br, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); }
        return;
    }
    if (!g_hi) {                      // classes are registered by bak_browser_init under
        bak_core_note("browser: toggle called before init, ignoring");   // the DLL instance
        return;
    }
    RECT wa; SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int W = S(BR_W), H = S(BR_H) + S(56);
    int X = wa.right - W - 20, Y = wa.top + 20;
    bt_ui_load("mesh", &X, &Y, &W, &H);            // size + position of the last session
    g_br = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "bakMeshBrowser", "bakMap mesh browser",
                           WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                           X, Y, W, H,
                           NULL, NULL, g_hi, NULL);
    if (!g_br) { bak_core_note("browser: window creation failed (gle=%d)", (int)GetLastError()); return; }
    SetWindowPos(g_br, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

/* called once from the palette thread before the windows are shown */
void bak_browser_init(HINSTANCE hi, HFONT font, int dpi)
{
    g_hi = hi; g_font = font; g_dpi = dpi;
    g_sc = (float)dpi / 96.0f;
    WNDCLASSA wc = { 0 };
    if (!g_bgBrush) g_bgBrush = CreateSolidBrush(BT_BG);
    if (!g_panelBrush) g_panelBrush = CreateSolidBrush(BT_PANEL);
    g_fontB = CreateFontA(-MulDiv(10, dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    wc.lpfnWndProc = BrProc; wc.hInstance = hi; wc.lpszClassName = "bakMeshBrowser";
    wc.hbrBackground = g_bgBrush ? g_bgBrush : (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);
    wc.lpfnWndProc = PrevProc; wc.lpszClassName = "bakBrowserPreview";
    RegisterClassA(&wc);
    wc.lpfnWndProc = GridProc; wc.lpszClassName = "bakMeshGrid";
    RegisterClassA(&wc);
    if (!bakimg_init()) bak_core_note("browser: GDI+ unavailable - tiles will show as placeholders");
    LoadMeta();
}

__declspec(dllexport) void bak_browser_close(void)
{
    if (g_br && IsWindow(g_br)) {
        ShowWindow(g_br, SW_HIDE);
    }
}
