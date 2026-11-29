/* bak_palette.h — the palette TU's view of the plugin.

The palette lives in the same DLL as the engine core but speaks to it through
plain externs (import side) and exports its own services with dllexport
(export side, consumed by mod Lua through the KCSE plugin bindings).

Note on linkage: the core's declarations live in bak_map_core.h WITHOUT
__declspec(dllexport); that header must NOT be included here, because a plain
declaration followed by a dllexport definition is C2375 in MSVC.
*/
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* ---- imports: engine core (bak_map.c) --------------------------------- */
int         bak_core_enqueue_cmd(const char *line);
int         bak_core_enqueue_ncmd(const char *line);
const char *bak_core_last_listing(void);
const char *bak_core_get_stage_text(void);
const float *bak_core_get_player(int *valid);
const float *bak_core_get_aim(int *valid, const char **hitname);
int         bak_core_edit_mode(void);
int         bak_core_get_mode(void);         // 0 = place, 1 = delete
void        bak_core_set_mode(int m);
int         bak_core_hidden_count(void);
int         bak_core_resolve(void);
void        bak_core_note(const char *fmt, ...);
const char *bak_core_status_text(int *rev);   /* shared status bar, Lua-built (slot 22): 1-3 lines */
int         bak_core_dev_flag(void);          /* DevMode mirror */

/* ---- workspace root for the write-through copies (saved_rosters / saved_stages / mod\KCSE\Plugins) ----
   Derived from the DLL location (<ws>\mod\KCSE\Plugins\x.dll -> <ws>); anywhere else (the retail game
   folder) the dev build falls back to %USERPROFILE%\Desktop\KCD2 - Become a Knight. The public (runtime-only)
   build has no workspace: the path stays empty and every write-through copy is skipped. This is the ONLY place
   that names the workspace. */
#define BAK_WS_DIR_FALLBACK_REL "\\Desktop\\KCD2 - Become a Knight"
static __inline const char *bak_ws_dir(void)
{
    static char ws[260] = { 0 };
    if (ws[0]) return ws;
    {
        HMODULE self = NULL;
        char dir[260] = { 0 }, low[260] = { 0 };
        int i;
        const char *k;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)&bak_ws_dir, &self);
        if (self) GetModuleFileNameA(self, dir, 260);
        for (i = 0; dir[i] && i < 259; i++) low[i] = (dir[i] >= 'A' && dir[i] <= 'Z') ? (char)(dir[i] + 32) : dir[i];
        k = strstr(low, "\\mod\\kcse\\plugins");
        if (k) { size_t n = (size_t)(k - low); memcpy(ws, dir, n); ws[n] = 0; return ws; }
#ifndef BAK_RUNTIME_ONLY
        {
            char home[200] = { 0 };
            DWORD hn = GetEnvironmentVariableA("USERPROFILE", home, (DWORD)sizeof(home));
            if (hn > 0 && hn < sizeof(home)) _snprintf(ws, 259, "%s%s", home, BAK_WS_DIR_FALLBACK_REL);
        }
#endif
    }
    return ws;
}
/* "<ws>\<rel>"; empty when there is no workspace (public build in the game folder), so fopen fails cleanly */
static __inline void bak_ws_path(char *out, size_t n, const char *rel)
{
    const char *ws = bak_ws_dir();
    if (!ws[0]) { out[0] = 0; return; }
    _snprintf(out, n, "%s\\%s", ws, rel);
    out[n - 1] = 0;
}

/* ---- shared status bar (statusbar.c, same DLL) ----------------------------- */
HWND bak_statusbar_create(HWND parent, HINSTANCE hi, int id);   /* child window; caller positions it */
int  bak_statusbar_height(HWND any);                            /* DPI-scaled height of the bar */
void bak_statusbar_busy(void);                                  /* command queue was full */
void bak_statusbar_notice(const char *msg);                     /* amber row-3 message for 6 s ("press again to ...") */
#define BAK_ID_STATUSBAR 990
/* every window queues commands through this: a full queue (0) flags "busy - click again" on the bar */
static __inline int bak_enq(const char *line) { int r = bak_core_enqueue_cmd(line); if (!r) bak_statusbar_busy(); return r; }

/* ---- exports: defined in palette.c, consumed by kcse_plugin.cpp ------------ */
/* dllexport must appear on both the declaration and the definition in the same
   TU — a plain declaration followed by a dllexport definition is C2375. */
__declspec(dllexport) int         bak_core_mesh_count(void);
__declspec(dllexport) const char *bak_core_mesh_at(int index);
__declspec(dllexport) int         bak_core_save_stages(const char *text);
__declspec(dllexport) const char *bak_core_load_stages(void);
__declspec(dllexport) void        bak_core_stages_reload(void);

/* ---- palette window (palette.c) -------------------------------------------- */
__declspec(dllexport) void bak_palette_start(void);
__declspec(dllexport) void bak_palette_close(void);

/* ---- browser window (browser.c): same DLL, so plain calls resolve directly --- */
__declspec(dllexport) void bak_browser_toggle(void);
__declspec(dllexport) void bak_browser_init(HINSTANCE hi, HFONT font, int dpi);
__declspec(dllexport) void bak_browser_close(void);

/* ---- usable props browser (browser_usable.c) ------------------------------- */
__declspec(dllexport) void bak_usable_browser_toggle(void);
__declspec(dllexport) void bak_usable_browser_init(HINSTANCE hi, HFONT font, int dpi);
__declspec(dllexport) void bak_usable_browser_close(void);

/* ---- NPC director window (palette_npc.c) ----------------------------------- */
__declspec(dllexport) void        bak_npc_palette_start(void);
__declspec(dllexport) void        bak_npc_palette_toggle(void);
__declspec(dllexport) void        bak_npc_palette_close(void);
__declspec(dllexport) int         bak_core_save_npcs(const char *text);
__declspec(dllexport) const char *bak_core_load_npcs(void);
__declspec(dllexport) int         bak_core_save_casts(const char *text);
__declspec(dllexport) const char *bak_core_load_casts(void);

#ifdef __cplusplus
}
#endif
