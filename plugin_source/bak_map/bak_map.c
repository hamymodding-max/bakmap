// ============================================================================
// bak_map.dll — Phase 2 v1 skeleton: singleplayer map primitives for
// become_a_knight. Verified recipe:
// the resolve table (slots) below.
//
// v1 scope (console-command bridge):
//   bak_map_ping                     -> "bak_map alive" (loaded OK)
//   bak_map_render_node <x> <y> <z> <dx> <dy> <dz>   ray -> render-node info
//   bak_map_remove <brush|vegetation> <mesh> <x> <y> <z>   hide level geometry
//   bak_map_restore <id>             unhide a removed level object
// Interface acquisition: WHGame.dll base + gEnv static + vtable RVAs, all by id from KCSE's address library
// (bak_addrlib.c, PR-6: any store), members found by vtable scan (engine_defs.h).
// ============================================================================
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "engine_defs.h"
#include "bak_log.h"

// ---- %TEMP%\<name>: every scratch / diagnostic file of the plugin lives in the user's temp folder ----------
// (resolved once per buffer; falls back to the working directory when Windows reports no temp path)
static const char *bak_tmp_path(char *buf, size_t n, const char *name)
{
    if (!buf[0]) {
        char dir[MAX_PATH] = { 0 };
        DWORD k = GetTempPathA((DWORD)sizeof(dir), dir);
        if (k == 0 || k >= sizeof(dir)) dir[0] = 0;
        _snprintf(buf, n, "%s%s", dir, name);
        buf[n - 1] = 0;
    }
    return buf;
}

// ---- resolved engine entries (filled once at init) -------------------------
static uintptr_t g_whgame_base = 0;   // WHGame.dll module base
static unsigned char *g_gEnv = NULL;  // live SSystemGlobalEnvironment (address-library id BAK_ID_GENV)
static void *g_pConsole = NULL;       // found by vtable scan (BAKMAP_VT_ICONSOLE)
static void *g_p3DEngine = NULL;      // BAKMAP_VT_I3DENGINE
static void *g_pEntitySys = NULL;     // BAKMAP_VT_IENTITYSYSTEM
static void *g_pScriptSys = NULL;     // BAKMAP_VT_ISCRIPTSYSTEM
static void *g_pPhysWorld = NULL;     // BAKMAP_VT_IPHYSICALWORLD

// editor preview state (setters + drawing live further down in this file)
static float g_ghost_box[6]  = { 0 };
static float g_target_box[6] = { 0 };
static int   g_ghost_valid   = 0;
static int   g_target_valid  = 0;
static int   g_edit_mode     = 0;
static int   g_mode          = 0;                      // 0 = place, 1 = delete

// resolved vtable fn pointers (slots per RE_NOTES) — typed as void*; cast on use
static void *g_vt_I3DEngine_GetObjectsInBox;   // slot 243
static void *g_vt_IRenderNode_GetName;         // slot 9
static void *g_vt_IRenderNode_GetBBox;         // slot 4
static void *g_vt_IRenderNode_GetRenderNodeType; // slot 7
static void *g_vt_IRenderNode_Hide;            // slot 68
static void *g_vt_IEntitySystem_SpawnEntity;   // slot 12
static void *g_vt_IEntity_SetPosRotScale;      // slot 45
static void *g_vt_IConsole_AddCommand;         // slot 33

// ---- console command API (game's IConsole) ---------------------------------
// AddCommand:
//   (console, name, pFunc, 0, desc)
typedef void (__fastcall *fn_AddCommand)(void *console, const char *name,
                                        void *func, int flags, const char *help);
// console command handlers: void (*)(IConsoleCmdArgs*)
typedef void (__fastcall *fn_CmdHandler)(void *args);

static BOOL g_console_ready = FALSE;

static void AddCommand(const char *name, void *pFunc, const char *desc)
{
    // NOTE: no g_console_ready guard here — that flag is set by the CALLER after
    // these calls, so guarding on it made every registration a silent no-op.
    if (!g_pConsole || !g_vt_IConsole_AddCommand) return;
    fn_AddCommand f = (fn_AddCommand)g_vt_IConsole_AddCommand;
    f(g_pConsole, name, pFunc, 0, desc);
}

// ---- init: locate WHGame.dll + gEnv, scan members by vtable, register ------
// PR-10 (2026-12-10): say in the mod log WHAT the engine scan could not find. ResolveEngine runs again on every
// retry (the gEnv members are filled during engine init), so a line is written only when a slot's state CHANGES.
// A member found on the first look says nothing; a member found after a miss says so once.
static char g_engLast[8][240];
static void LogEngineChange(int slot, const char *name, const char *line)   // line NULL = found now
{
    char buf[240];
    if (slot < 0 || slot >= 8) return;
    if (!line) {
        if (!g_engLast[slot][0]) return;                   // never reported missing: nothing to correct
        g_engLast[slot][0] = 0;
        _snprintf(buf, sizeof(buf), "[bakMap] engine: %s found in gEnv now (reported missing before)", name);
        buf[sizeof(buf) - 1] = 0;
        bak_log_line(buf);
        return;
    }
    if (strcmp(g_engLast[slot], line) == 0) return;
    strncpy(g_engLast[slot], line, sizeof(g_engLast[slot]) - 1);
    g_engLast[slot][sizeof(g_engLast[slot]) - 1] = 0;
    bak_log_line(line);
}

static void LogEngineMember(int slot, const char *name, void *found, unsigned id)
{
    char buf[240];
    uintptr_t rva = bak_addr_rva(id);
    if (found) { LogEngineChange(slot, name, NULL); return; }
    if (rva)
        _snprintf(buf, sizeof(buf), "[bakMap] engine: %s not found in gEnv (vtable id %u = rva 0x%llx)",
                  name, id, (unsigned long long)rva);
    else
        _snprintf(buf, sizeof(buf), "[bakMap] engine: %s not found in gEnv (vtable id %u is not in the address library)",
                  name, id);
    buf[sizeof(buf) - 1] = 0;
    LogEngineChange(slot, name, buf);
}

static BOOL ResolveEngine(void)
{
    HMODULE wh = GetModuleHandleW(L"WHGame.dll");
    if (!wh) { LogEngineChange(5, "WHGame.dll", "[bakMap] engine: WHGame.dll is not loaded in the process yet"); return FALSE; }
    g_whgame_base = (uintptr_t)wh;
    // PR-6: the addresses of this store's build (Steam, GOG, Epic) - read once, the verdict goes to the mod log
    static int addrLogged = 0;
    int addrOk = bak_addr_load(g_whgame_base);
    if (!addrLogged) {
        addrLogged = 1;
        char line[600];
        _snprintf(line, sizeof(line), "[bakMap] %s", bak_addr_status());
        line[sizeof(line) - 1] = 0;
        bak_log_line(line);
    }
    if (!addrOk || !BAKMAP_GENV_RVA) {
        char gl[240];
        _snprintf(gl, sizeof(gl), "[bakMap] engine: gEnv address unknown (address library ok=%d, gEnv id %u = rva 0x%llx)",
                  addrOk, (unsigned)BAK_ID_GENV, (unsigned long long)BAKMAP_GENV_RVA);
        gl[sizeof(gl) - 1] = 0;
        LogEngineChange(6, "gEnv", gl);
        return FALSE;
    }
    g_gEnv = (unsigned char *)(g_whgame_base + BAKMAP_GENV_RVA);

    // self-calibration: identify members by their vtable pointer (runtime-safe)
    g_pConsole   = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_ICONSOLE);
    g_p3DEngine  = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_I3DENGINE);
    g_pEntitySys = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_IENTITYSYSTEM);
    g_pScriptSys = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_ISCRIPTSYSTEM);
    g_pPhysWorld = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_IPHYSICALWORLD);
    LogEngineMember(0, "IConsole",       g_pConsole,   BAK_ID_VT_ICONSOLE);
    LogEngineMember(1, "I3DEngine",      g_p3DEngine,  BAK_ID_VT_I3DENGINE);
    LogEngineMember(2, "IEntitySystem",  g_pEntitySys, BAK_ID_VT_IENTITYSYSTEM);
    LogEngineMember(3, "IScriptSystem",  g_pScriptSys, BAK_ID_VT_ISCRIPTSYSTEM);
    LogEngineMember(4, "IPhysicalWorld", g_pPhysWorld, BAK_ID_VT_IPHYSWORLD);
    LogEngineChange(6, "gEnv", NULL);
    LogEngineChange(5, "WHGame.dll", NULL);

    // diagnostic dump: full live gEnv layout (qwords), tagged with known vtables
#ifdef BAK_RUNTIME_ONLY
    FILE *f = NULL;                 // public build: no engine-layout dump file
#else
    static char resolve_path[MAX_PATH];
    FILE *f = fopen(bak_tmp_path(resolve_path, sizeof(resolve_path), "bak_map_resolve.txt"), "w");
#endif
    if (f) {
        struct { uintptr_t va; const char *tag; } known[] = {
            { BAKMAP_VT_ISYSTEM,        "CSystem/ISystem" },
            { BAKMAP_VT_ICONSOLE,       "IConsole" },
            { BAKMAP_VT_I3DENGINE,      "I3DEngine" },
            { BAKMAP_VT_IENTITYSYSTEM,  "IEntitySystem" },
            { BAKMAP_VT_ISCRIPTSYSTEM,  "IScriptSystem" },
            { BAKMAP_VT_IPHYSICALWORLD, "IPhysicalWorld" },
            { BAKMAP_VT_IRENDERNODE,    "IRenderNode" },
            { BAKMAP_VT_IRENDERER,      "CD3D9Renderer" },
            { bak_addr_rva(BAK_ID_VT_CTIMER),   "CTimer" },
            { bak_addr_rva(BAK_ID_VT_CLOG),     "CLog" },
            { bak_addr_rva(BAK_ID_VT_CDXINPUT), "CDXInput" },
        };
        fprintf(f, "whbase=%p gEnv=%p\n", (void *)g_whgame_base, (void *)g_gEnv);
        for (size_t off = 0; off < BAKMAP_GENV_SIZE; off += 8) {
            void *v = *(void **)(g_gEnv + off);
            if (!v) continue;
            void *vt = SafeReadFirstWord(v);
            const char *tag = "";
            for (size_t k = 0; k < sizeof(known) / sizeof(known[0]); k++) {
                if ((uintptr_t)vt == g_whgame_base + known[k].va) { tag = known[k].tag; break; }
            }
            fprintf(f, "+0x%03zx %p  [obj]=%p%s%s\n", off, v, vt, tag[0] ? "  <" : "", tag);
        }
        fclose(f);
    }

    g_vt_IConsole_AddCommand = ResolveVtableSlot(g_pConsole, BAKMAP_VT_ICONSOLE_ADDCOMMAND);
    return (g_pConsole != NULL && g_vt_IConsole_AddCommand != NULL);
}

// ---- primitives -------------------------------------------------------------
// Measured: GetObjectsInBox is
//   (I3DEngine* this, const float* query6 /*min.xyz,max.xyz*/, void** outNodes) -> count
// (logical query AABB: query[0..2]=min, query[3..5]=max; outNodes may be NULL
//  for a count-only call; the engine memcpy's count*8 bytes into it).
typedef unsigned (__fastcall *fn_GetObjectsInBox)(void *p3d, float *query6, void **outNodes);
// IRenderNode methods
typedef const char*(__fastcall *fn_GetName)(void *node);
typedef float*(__fastcall *fn_GetBBox)(void *node, float *bb);
typedef unsigned(__fastcall *fn_GetRenderNodeType)(void *node);
typedef void(__fastcall *fn_Hide)(void *node, unsigned char hide);

// query the engine for static-object nodes in an AABB; returns count, fills
// caller buffer (two-call pattern: NULL first for the count)
static unsigned QueryNodes(void *p3d, float minx, float miny, float minz,
                           float maxx, float maxy, float maxz, void ***outNodes)
{
    if (outNodes) *outNodes = NULL;
    if (!p3d) return 0;
    void *fnBox = ResolveVtableSlot(p3d, BAKMAP_VT_I3DENGINE_GETOBJECTSINBOX);
    if (!fnBox) return 0;
    float q[6] = { minx, miny, minz, maxx, maxy, maxz };
    unsigned n = ((fn_GetObjectsInBox)fnBox)(p3d, q, NULL);
    if (n == 0 || !outNodes) return n;
    if (n > 8192) n = 8192;
    void **buf = (void **)malloc((size_t)n * sizeof(void *));
    if (!buf) return 0;
    unsigned got = ((fn_GetObjectsInBox)fnBox)(p3d, q, buf);
    if (got == 0) { free(buf); return 0; }
    *outNodes = buf;
    return got;
}

// ---- job machinery: worker thread polls a job file (written by mod Lua) ----
// Job file:  %TEMP%\bak_map_job.txt
//   remove brush|vegetation <mesh-or-any> <x> <y> <z>
//   restore <0xhandle>
// Result:    %TEMP%\bak_map_result.txt  "ok <n>" / "err <msg>"
// Job file:  %TEMP%\bak_map_job.txt  (variant build: bak_map_b_job.txt)
//   remove brush|vegetation <mesh-or-any> <x> <y> <z>
//   probe <x> <y> <z> <radius>
// Result:    %TEMP%\bak_map_result.txt / bak_map_b_result.txt
#ifdef BAK_MAP_B
#define JOB_NAME    "bak_map_b_job.txt"
#define RESULT_NAME "bak_map_b_result.txt"
#define CMD_PING  "bak_mapb_ping"
#define CMD_FLUSH "bak_mapb_flush"
#else
#define JOB_NAME    "bak_map_job.txt"
#define RESULT_NAME "bak_map_result.txt"
#define CMD_PING  "bak_map_ping"
#define CMD_FLUSH "bak_map_flush"
#endif
static char g_job_path[MAX_PATH], g_result_path[MAX_PATH];
#define JOB_PATH    bak_tmp_path(g_job_path, sizeof(g_job_path), JOB_NAME)
#define RESULT_PATH bak_tmp_path(g_result_path, sizeof(g_result_path), RESULT_NAME)
// Public build (BAK_RUNTIME_ONLY): no temp-file activity during play - no result file, no job file
// worker, no diagnostic file, no engine-layout dump. These are authoring / debugging channels.
#ifdef BAK_RUNTIME_ONLY
#define OPEN_RESULT() ((FILE *)NULL)
#else
#define OPEN_RESULT() fopen(RESULT_PATH, "w")
#endif
static volatile LONG g_job_running = 0;
static HANDLE g_job_thread = NULL;
static HANDLE g_job_wake = NULL;

static void WriteResult(const char *fmt, ...)
{
    FILE *f = OPEN_RESULT();
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fclose(f);
}

// forward declarations (registry + physics defined below; used by HideLevelObject)
static void RememberHidden(const char *mesh, float x, float y, float z);
static int RestoreLevelObject(const char *mesh, float x, float y, float z);
static void UnphysicalizeNode(void *node);
static void RephysicalizeNode(void *node);
static void ListingReset(void);
static void ListingAppend(const char *fmt, ...);
__declspec(dllexport) void bak_core_note(const char *fmt, ...);   // defined below (decl carries the dllexport)
__declspec(dllexport) int bak_core_restore_all(void);             // defined below (ditto)
// clear only the hidden RECORDS (the world keeps what is hidden) so the next
// committed stage starts from the untouched level — defined near the registry
void bak_core_hidden_reset(void);

// forward declarations (dllexport lives here; definitions below are plain)
__declspec(dllexport) int  bak_core_hide(const char *mesh, float x, float y, float z);
__declspec(dllexport) int  bak_core_list_at(float x, float y, float z, float pad);
__declspec(dllexport) int  bak_core_hide_at(float x, float y, float z, float pad);
const float *bak_core_get_aim(int *valid, const char **hitname);
const char *bak_core_get_stage_text(void);
const char *bak_core_last_listing(void);

// match + hide one brush/vegetation node by bbox centre (<= 5 cm) + optional name
static int HideLevelObject(void *p3d, const char *mesh, float x, float y, float z,
                           void **outNode)
{
    void **nodes = NULL;
    unsigned n = QueryNodes(p3d, x - 0.5f, y - 0.5f, z - 0.5f,
                            x + 0.5f, y + 0.5f, z + 0.5f, &nodes);
    if (n == 0) return nodes ? 0 : (p3d ? 0 : -1);
    int matched = 0;
    for (unsigned i = 0; i < n && i < 8192; i++) {
        void *node = nodes[i];
        if (!node) continue;
        fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
        fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
        fn_Hide hide = (fn_Hide)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_HIDE);
        float bb[6] = { 0 };
        if (getBBox) getBBox(node, bb);
        float cx = (bb[0] + bb[3]) * 0.5f, cy = (bb[1] + bb[4]) * 0.5f, cz = (bb[2] + bb[5]) * 0.5f;
        float dx = cx - x, dy = cy - y, dz = cz - z;
        if (dx * dx + dy * dy + dz * dz > 0.05f * 0.05f) continue;
        if (mesh && mesh[0] && strcmp(mesh, "any") != 0) {
            const char *nm = getName ? getName(node) : "";
            if (!nm || strcmp(nm, mesh) != 0) continue;
        }
        if (hide) hide(node, 1);
        UnphysicalizeNode(node);   // hidden must also be WALKABLE (measured: hide alone keeps collision)
        if (outNode) *outNode = node;
        RememberHidden(mesh, x, y, z);
        matched++;
        break;
    }
    free(nodes);
    return matched;
}

// ---- physics: hidden geometry must also stop blocking the player -------------
// Verified slots: IRenderNode GetPhysics[30] / SetPhysics[31] / Physicalize[33]
// (libKCD2 certified, CBrush impls identified), IPhysicalWorld DestroyPhysicalEntity[19].
// Hide -> drop the physics proxy and nullptr the node's pointer (walkable, reversible);
// restore -> Physicalize(true) rebuilds it.
typedef void *(__fastcall *fn_GetPhysics)(void *node);
typedef void  (__fastcall *fn_SetPhysics)(void *node, void *pe);
typedef void  (__fastcall *fn_Physicalize)(void *node, unsigned char bInstant);
typedef void  (__fastcall *fn_DestroyPE)(void *pworld, void *pe, int mode);

static void UnphysicalizeNode(void *node)
{
    fn_GetPhysics getPhysics = (fn_GetPhysics)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETPHYSICS);
    fn_SetPhysics setPhysics = (fn_SetPhysics)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_SETPHYSICS);
    if (!getPhysics) return;
    void *pe = getPhysics(node);
    if (!pe) return;                       // never physicalized / already dropped
    if (!g_pPhysWorld) g_pPhysWorld = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_IPHYSICALWORLD);
    if (g_pPhysWorld) {
        fn_DestroyPE destroy = (fn_DestroyPE)ResolveVtableSlot(g_pPhysWorld, BAKMAP_VT_IPHYSICALWORLD_DESTROYPE);
        __try {
            if (destroy) destroy(g_pPhysWorld, pe, 0);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            WriteResult("warn: DestroyPhysicalEntity raised (pe=%p) - leaving node hidden but solid", pe);
        }
    }
    if (setPhysics) {
        __try { setPhysics(node, NULL); } __except (EXCEPTION_EXECUTE_HANDLER) { }
    }
}

static void RephysicalizeNode(void *node)
{
    fn_Physicalize phys = (fn_Physicalize)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_PHYSICALIZE);
    if (!phys) return;
    __try { phys(node, 1); } __except (EXCEPTION_EXECUTE_HANDLER) {
        WriteResult("warn: Physicalize raised during restore");
    }
}

// ---- sweep: hide every static whose bbox contains a point -------------------
// Level geometry at a spot is a COMPOSITE (wall pieces + designer blocking brushes
// + wall walk + HLOD chunks). A single record is not a walkable gap, so authoring
// needs "clear everything here". Ground-like and merged nodes are NEVER touched:
// hiding them drops the player through the world or deletes half the map.
static const char *const SWEEP_EXCLUDE[] = {
    "terrain", "underground", "hlods/", "hlod", "primitive_plane",
    "WaterVolume", "occluder", "visarea", "proxy",
};

static int SweepExcluded(const char *name)
{
    if (!name) return 1;
    for (size_t i = 0; i < sizeof(SWEEP_EXCLUDE) / sizeof(SWEEP_EXCLUDE[0]); i++) {
        if (strstr(name, SWEEP_EXCLUDE[i])) return 1;
    }
    return 0;
}

// A point-in-bbox test alone is NOT a safe selector: it matched the player's own
// character node and whole buildings (measured — the first sweep hid the player).
// Three gates: name exclusion, character/entity name patterns, and render-node
// TYPE (only brush/static + vegetation; entities, lights, particles, water are
// never touched).
static int SweepAllowed(void *node, const char *nm)
{
    if (SweepExcluded(nm)) return 0;
    if (strstr(nm, ".cdf") || strstr(nm, "char") || strstr(nm, "player") ||
        strstr(nm, "henry") || strstr(nm, "npc") || strstr(nm, "soul")) return 0;
    fn_GetRenderNodeType getType =
        (fn_GetRenderNodeType)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETRENDERNODETYPE);
    unsigned t = getType ? getType(node) : 0;
    return (t == 1 || t == 2);   // eERType_Brush / eERType_Vegetation only
}

// hides (and un-physicalizes) every non-excluded node whose bbox contains (x,y,z).
// returns the number hidden; writes each hit to the result file for authoring.
int bak_core_hide_at(float x, float y, float z, float pad)
{
    if (!g_p3DEngine && !ResolveEngine()) return -1;
    if (pad <= 0.0f) pad = 0.5f;
    void **nodes = NULL;
    unsigned n = QueryNodes(g_p3DEngine, x - pad, y - pad, z - pad, x + pad, y + pad, z + pad, &nodes);
    if (!nodes || n == 0) { if (nodes) free(nodes); return 0; }
    FILE *out = OPEN_RESULT();
    int hidden = 0;
    if (out) fprintf(out, "hideat %.2f %.2f %.2f pad=%.2f candidates=%u\n", x, y, z, pad, n);
    for (unsigned i = 0; i < n && i < 8192; i++) {
        void *node = nodes[i];
        if (!node) continue;
        fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
        fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
        const char *nm = getName ? getName(node) : "";
        if (!nm) nm = "";
        if (SweepExcluded(nm)) {
            if (out) fprintf(out, "  skip(excluded) %s\n", nm);
            continue;
        }
        if (!SweepAllowed(node, nm)) {
            if (out) fprintf(out, "  skip(not brush/vegetation) %s\n", nm);
            continue;
        }
        float bb[6] = { 0 };
        if (getBBox) getBBox(node, bb);
        // does the node's bbox contain the point?
        if (!(x >= bb[0] && x <= bb[3] && y >= bb[1] && y <= bb[4] && z >= bb[2] && z <= bb[5])) continue;
        fn_Hide hide = (fn_Hide)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_HIDE);
        if (hide) hide(node, 1);
        UnphysicalizeNode(node);
        float cx = (bb[0] + bb[3]) * 0.5f, cy = (bb[1] + bb[4]) * 0.5f, cz = (bb[2] + bb[5]) * 0.5f;
        RememberHidden(nm, cx, cy, cz);
        hidden++;
        if (out) fprintf(out, "  HIDDEN %s  centre=%.2f %.2f %.2f  bb=%.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                         nm, cx, cy, cz, bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]);
    }
    if (out) { fprintf(out, "hidden=%d\n", hidden); fclose(out); }
    free(nodes);
    return hidden;
}

// list (without hiding) everything whose bbox contains a point — dry run for authoring
int bak_core_list_at(float x, float y, float z, float pad)
{
    if (!g_p3DEngine && !ResolveEngine()) return -1;
    if (pad <= 0.0f) pad = 0.5f;
    void **nodes = NULL;
    unsigned n = QueryNodes(g_p3DEngine, x - pad, y - pad, z - pad, x + pad, y + pad, z + pad, &nodes);
    if (!nodes || n == 0) { if (nodes) free(nodes); return 0; }
    FILE *out = OPEN_RESULT();
    int hits = 0;
    ListingReset();
    if (g_mode != 1) g_target_valid = 0;     // in DELETE mode, Lua drives the red target box
    ListingAppend("listat %.2f %.2f %.2f pad=%.2f candidates=%u\n", x, y, z, pad, n);
    if (out) fprintf(out, "listat %.2f %.2f %.2f pad=%.2f candidates=%u\n", x, y, z, pad, n);
    for (unsigned i = 0; i < n && i < 8192; i++) {
        void *node = nodes[i];
        if (!node) continue;
        fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
        fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
        const char *nm = getName ? getName(node) : "";
        if (!nm) nm = "";
        float bb[6] = { 0 };
        if (getBBox) getBBox(node, bb);
        int contains = (x >= bb[0] && x <= bb[3] && y >= bb[1] && y <= bb[4] && z >= bb[2] && z <= bb[5]);
        if (!contains) continue;
        hits++;
        // the first allowed (brush/vegetation, not excluded) node becomes the
        // DELETE preview target when outside DELETE mode
        if (!g_target_valid && !SweepExcluded(nm) && !(g_edit_mode && g_mode == 1)) {
            for (int k = 0; k < 6; k++) g_target_box[k] = bb[k];
            g_target_valid = 1;
        }
        ListingAppend("%s%s|%.2f %.2f %.2f\n",
                      SweepExcluded(nm) ? "[EXCL] " : (SweepAllowed(node, nm) ? "" : "[SKIP] "), nm,
                      (bb[0] + bb[3]) * 0.5f, (bb[1] + bb[4]) * 0.5f, (bb[2] + bb[5]) * 0.5f);
        if (out) fprintf(out, "  %s%s  centre=%.2f %.2f %.2f  bb=%.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                         SweepExcluded(nm) ? "[EXCL] " : "", nm,
                         (bb[0] + bb[3]) * 0.5f, (bb[1] + bb[4]) * 0.5f, (bb[2] + bb[5]) * 0.5f,
                         bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]);
    }
    if (out) { fprintf(out, "containing=%d\n", hits); fclose(out); }
    free(nodes);
    return hits;
}

// ---- ray pick: every level node the crosshair ray passes through --------------
// (map editor DELETE / eyedropper, same crosshair as the NPC Director). Returns rows
//   "<flag><name>|cx cy cz|sx sy sz|tIn tOut"   flag: "" allowed, "[EXCL] ", "[SKIP] "
// tIn/tOut = where the ray enters / leaves the node's world bbox (metres from the origin).
// Lua picks the smallest box at the physics hit point. Own buffer: listAt's listing
// feeds the palette's AT AIM rows and must not be overwritten.
#define RAYPICK_MAX 32768
static char g_raypick[RAYPICK_MAX];

static int RayBox(const float o[3], const float d[3], const float bb[6], float maxd, float *tin, float *tout)
{
    float t0 = 0.0f, t1 = maxd;
    for (int a = 0; a < 3; a++) {
        float lo = bb[a], hi = bb[a + 3];
        if (d[a] > -1e-6f && d[a] < 1e-6f) {
            if (o[a] < lo || o[a] > hi) return 0;
        } else {
            float ta = (lo - o[a]) / d[a], tb = (hi - o[a]) / d[a];
            if (ta > tb) { float tmp = ta; ta = tb; tb = tmp; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            if (t0 > t1) return 0;
        }
    }
    *tin = t0; *tout = t1;
    return 1;
}

__declspec(dllexport) const char *bak_core_ray_pick(float ox, float oy, float oz, float dx, float dy, float dz, float maxd)
{
    int len = 0;
    g_raypick[0] = 0;
    if (!g_p3DEngine && !ResolveEngine()) return g_raypick;
    if (maxd <= 0.0f || maxd > 80.0f) maxd = 80.0f;
    float o[3] = { ox, oy, oz }, d[3] = { dx, dy, dz };
    float e[3] = { ox + dx * maxd, oy + dy * maxd, oz + dz * maxd };
    void **nodes = NULL;
    unsigned n = QueryNodes(g_p3DEngine, (o[0] < e[0] ? o[0] : e[0]) - 0.2f, (o[1] < e[1] ? o[1] : e[1]) - 0.2f,
                           (o[2] < e[2] ? o[2] : e[2]) - 0.2f, (o[0] > e[0] ? o[0] : e[0]) + 0.2f,
                           (o[1] > e[1] ? o[1] : e[1]) + 0.2f, (o[2] > e[2] ? o[2] : e[2]) + 0.2f, &nodes);
    if (!nodes) return g_raypick;
    for (unsigned i = 0; i < n && i < 8192; i++) {
        void *node = nodes[i];
        if (!node) continue;
        fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
        fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
        const char *nm = getName ? getName(node) : "";
        if (!nm) nm = "";
        float bb[6] = { 0 };
        if (getBBox) getBBox(node, bb);
        float tin, tout;
        if (!RayBox(o, d, bb, maxd, &tin, &tout)) continue;
        int w = _snprintf(g_raypick + len, RAYPICK_MAX - len - 1, "%s%s|%.3f %.3f %.3f|%.3f %.3f %.3f|%.3f %.3f\n",
                          SweepExcluded(nm) ? "[EXCL] " : (SweepAllowed(node, nm) ? "" : "[SKIP] "), nm,
                          (bb[0] + bb[3]) * 0.5f, (bb[1] + bb[4]) * 0.5f, (bb[2] + bb[5]) * 0.5f,
                          bb[3] - bb[0], bb[4] - bb[1], bb[5] - bb[2], tin, tout);
        if (w <= 0 || len + w >= RAYPICK_MAX - 2) break;
        len += w;
    }
    g_raypick[len] = 0;
    free(nodes);
    return g_raypick;
}

// ---- in-memory listing buffer (the editor UI displays this, not just the file)
#define LISTING_MAX 65536
static char g_listing[LISTING_MAX];
static int  g_listing_len = 0;

static void ListingReset(void) { g_listing[0] = 0; g_listing_len = 0; }

static void ListingAppend(const char *fmt, ...)
{
    if (g_listing_len >= LISTING_MAX - 2) return;
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(g_listing + g_listing_len, LISTING_MAX - g_listing_len - 1, fmt, ap);
    va_end(ap);
    if (n > 0) g_listing_len += n;
    if (g_listing_len > LISTING_MAX - 2) g_listing_len = LISTING_MAX - 2;
    g_listing[g_listing_len] = 0;
}

const char *bak_core_last_listing(void) { return g_listing; }

// player state pushed from mod Lua each tick (the UI's "at my position" tools)
static float g_player[4] = { 0, 0, 0, 0 };
static int   g_player_valid = 0;

__declspec(dllexport) void bak_core_set_player(float x, float y, float z, float yaw)
{
    g_player[0] = x; g_player[1] = y; g_player[2] = z; g_player[3] = yaw;
    g_player_valid = 1;
}

__declspec(dllexport) const float *bak_core_get_player(int *valid)
{
    if (valid) *valid = g_player_valid;
    return g_player;
}

// ---- editor command queue (addon -> game-thread Lua) ------------------------
// The ReShade add-on runs on the present/render thread; Lua must only be touched
// from the game thread. So the UI ENQUEUES command lines and the mod's tick
// DRAINS them (one per call) and dispatches to its own editor functions.
#define CMDQ_SLOTS 16
#define CMDQ_LEN   512
static char  g_cmdq[CMDQ_SLOTS][CMDQ_LEN];
static int   g_cmdq_head = 0, g_cmdq_tail = 0;
static CRITICAL_SECTION g_cmdq_cs;
static BOOL  g_cmdq_cs_init = FALSE;

static void CmdQueueInit(void)
{
    if (!g_cmdq_cs_init) { InitializeCriticalSection(&g_cmdq_cs); g_cmdq_cs_init = TRUE; }
}

__declspec(dllexport) int bak_core_enqueue_cmd(const char *line)
{
    if (!line || !line[0]) return 0;
    CmdQueueInit();
    EnterCriticalSection(&g_cmdq_cs);
    int next = (g_cmdq_tail + 1) % CMDQ_SLOTS;
    int ok = (next != g_cmdq_head);
    if (ok) {
        strncpy(g_cmdq[g_cmdq_tail], line, CMDQ_LEN - 1);
        g_cmdq[g_cmdq_tail][CMDQ_LEN - 1] = 0;
        g_cmdq_tail = next;
    }
    LeaveCriticalSection(&g_cmdq_cs);
    return ok;   // 0 = queue full
}

// returns the next queued line (stable until the next call) or NULL when empty
static char g_cmdq_out[CMDQ_LEN];
__declspec(dllexport) const char *bak_core_dequeue_cmd(void)
{
    CmdQueueInit();
    EnterCriticalSection(&g_cmdq_cs);
    if (g_cmdq_head == g_cmdq_tail) {
        LeaveCriticalSection(&g_cmdq_cs);
        g_cmdq_out[0] = 0;
        return NULL;
    }
    strcpy(g_cmdq_out, g_cmdq[g_cmdq_head]);
    g_cmdq_head = (g_cmdq_head + 1) % CMDQ_SLOTS;
    LeaveCriticalSection(&g_cmdq_cs);
    return g_cmdq_out;
}

// aim state pushed from Lua (eye ray hit): where the crosshair is pointing
static float g_aim[4] = { 0, 0, 0, 0 };    // x,y,z + valid flag stored separately
static int   g_aim_valid = 0;
static char  g_aim_name[256] = "";

__declspec(dllexport) void bak_core_set_aim(float x, float y, float z, int valid, const char *hitname)
{
    g_aim[0] = x; g_aim[1] = y; g_aim[2] = z;
    g_aim_valid = valid;
    strncpy(g_aim_name, hitname ? hitname : "", sizeof(g_aim_name) - 1);
    g_aim_name[sizeof(g_aim_name) - 1] = 0;
}

const float *bak_core_get_aim(int *valid, const char **hitname)
{
    if (valid) *valid = g_aim_valid;
    if (hitname) *hitname = g_aim_name;
    return g_aim;
}

// stage text handed back from Lua so the add-on can write the file (Lua has no io)
static char  g_stage_text[64 * 1024];
__declspec(dllexport) void bak_core_set_stage_text(const char *text)
{
    if (!text) return;
    strncpy(g_stage_text, text, sizeof(g_stage_text) - 1);
    g_stage_text[sizeof(g_stage_text) - 1] = 0;
}
const char *bak_core_get_stage_text(void) { return g_stage_text; }

// ---- bakNPC Director buffer plumbing (Lua <-> Win32 Palette) --------------
static char g_npc_roster_buf[8192] = { 0 };
static int  g_npc_roster_rev = 0;
static char g_npc_sched_buf[8192] = { 0 };
static int  g_npc_sched_rev = 0;

__declspec(dllexport) void bak_core_set_npc_roster(const char *text)
{
    if (!text) text = "";
    if (strcmp(g_npc_roster_buf, text) != 0) {
        strncpy(g_npc_roster_buf, text, sizeof(g_npc_roster_buf) - 1);
        g_npc_roster_buf[sizeof(g_npc_roster_buf) - 1] = 0;
        g_npc_roster_rev++;
    }
}

__declspec(dllexport) const char *bak_core_get_npc_roster(int *rev)
{
    if (rev) *rev = g_npc_roster_rev;
    return g_npc_roster_buf;
}

__declspec(dllexport) void bak_core_set_npc_schedule(const char *text)
{
    if (!text) text = "";
    if (strcmp(g_npc_sched_buf, text) != 0) {
        strncpy(g_npc_sched_buf, text, sizeof(g_npc_sched_buf) - 1);
        g_npc_sched_buf[sizeof(g_npc_sched_buf) - 1] = 0;
        g_npc_sched_rev++;
    }
}

__declspec(dllexport) const char *bak_core_get_npc_schedule(int *rev)
{
    if (rev) *rev = g_npc_sched_rev;
    return g_npc_sched_buf;
}

#ifndef NPC_TEXT_SLOTS
#define NPC_TEXT_SLOTS 32   // keep in sync with bak_map_core.h
#endif
#define BAK_STATUS_SLOT 22
static char g_npc_text[NPC_TEXT_SLOTS][8192];
static int  g_npc_text_rev[NPC_TEXT_SLOTS];

__declspec(dllexport) void bak_core_set_npc_text(int slot, const char *text)
{
    if (slot < 0 || slot >= NPC_TEXT_SLOTS) return;
    if (!text) text = "";
    if (strcmp(g_npc_text[slot], text) != 0) {
        strncpy(g_npc_text[slot], text, sizeof(g_npc_text[slot]) - 1);
        g_npc_text[slot][sizeof(g_npc_text[slot]) - 1] = 0;
        g_npc_text_rev[slot]++;
    }
}

// DevMode mirror for the UI threads (kcse_plugin owns the real flag and calls the setter)
static volatile int g_dev_flag = 0;
__declspec(dllexport) void bak_core_set_dev_flag(int on) { g_dev_flag = on ? 1 : 0; }
__declspec(dllexport) int  bak_core_dev_flag(void) { return g_dev_flag; }

// shared tool-window status bar: text slot 22, built by Lua (bak.ToolStatusPush)
__declspec(dllexport) const char *bak_core_get_npc_text(int slot, int *rev);
__declspec(dllexport) const char *bak_core_status_text(int *rev)
{
    return bak_core_get_npc_text(BAK_STATUS_SLOT, rev);
}

__declspec(dllexport) const char *bak_core_get_npc_text(int slot, int *rev)
{
    if (slot < 0 || slot >= NPC_TEXT_SLOTS) { if (rev) *rev = 0; return ""; }
    if (rev) *rev = g_npc_text_rev[slot];
    return g_npc_text[slot];
}

// ---- hidden-node registry (for restore within the session) -----------------
// Records are keyed by mesh + bbox centre ONLY - never by node pointer. The engine frees a brush's render
// node when its sector streams out (Henry walks away) and on every save load, while this registry lives for
// the whole process. Restoring through a stored pointer called into freed memory: four crash dumps
// (2026-11-17, stage switches stage10 <-> stage11 in MQ10) all faulted in RestoreLevelObject executing a
// heap address read from a stale node's "vtable". Restore now asks the engine for the LIVE node at the
// recorded spot, the same query hide uses, so every pointer it touches was handed out a moment ago.
#define HIDDEN_MAX 512
static struct { char mesh[512]; float x, y, z; } g_hidden[HIDDEN_MAX];
static int g_hidden_count = 0;

static int HiddenRecordMatches(int i, const char *mesh, float x, float y, float z)
{
    if (strcmp(g_hidden[i].mesh, mesh ? mesh : "") != 0) return 0;
    float dx = g_hidden[i].x - x, dy = g_hidden[i].y - y, dz = g_hidden[i].z - z;
    return dx * dx + dy * dy + dz * dz <= 0.05f * 0.05f;
}

static void RememberHidden(const char *mesh, float x, float y, float z)
{
    // the same object hidden again (re-streamed in, stage re-applied) keeps one record
    for (int i = 0; i < g_hidden_count; i++)
        if (HiddenRecordMatches(i, mesh, x, y, z)) return;
    if (g_hidden_count >= HIDDEN_MAX) return;
    strncpy(g_hidden[g_hidden_count].mesh, mesh ? mesh : "", 511);
    g_hidden[g_hidden_count].mesh[511] = 0;
    g_hidden[g_hidden_count].x = x;
    g_hidden[g_hidden_count].y = y;
    g_hidden[g_hidden_count].z = z;
    g_hidden_count++;
}

// show one live node if its bbox centre (<= 5 cm) and name match; returns 1 when shown
static int ShowNodeIfMatch(void *node, int anyName, const char *mesh, float x, float y, float z)
{
    fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
    fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
    float bb[6] = { 0 };
    if (getBBox) getBBox(node, bb);
    float dx = (bb[0] + bb[3]) * 0.5f - x, dy = (bb[1] + bb[4]) * 0.5f - y, dz = (bb[2] + bb[5]) * 0.5f - z;
    if (dx * dx + dy * dy + dz * dz > 0.05f * 0.05f) return 0;
    if (!anyName) {
        const char *nm = getName ? getName(node) : "";
        if (!nm || strcmp(nm, mesh) != 0) return 0;
    }
    fn_Hide hide = (fn_Hide)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_HIDE);
    if (hide) hide(node, 0);
    // collision comes back with the geometry - but only where we took it away: a node that was
    // streamed in fresh (never hidden by us) still has its proxy and must not get a second one
    fn_GetPhysics getPhysics = (fn_GetPhysics)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETPHYSICS);
    if (!getPhysics || !getPhysics(node)) RephysicalizeNode(node);
    return 1;
}

// un-hide + re-physicalize the live node(s) at (x,y,z) whose bbox centre is within 5 cm and whose name
// matches (mesh "any" / "" = any name). Returns how many nodes were shown; 0 when the object is not
// streamed in - a node created by streaming later is built visible from the level data anyway.
static int ShowLiveNodesAt(const char *mesh, float x, float y, float z)
{
    void **nodes = NULL;
    unsigned n = QueryNodes(g_p3DEngine, x - 0.5f, y - 0.5f, z - 0.5f, x + 0.5f, y + 0.5f, z + 0.5f, &nodes);
    if (!nodes) return 0;
    int anyName = !mesh || !mesh[0] || strcmp(mesh, "any") == 0;
    int shown = 0;
    for (unsigned i = 0; i < n && i < 8192; i++) {
        void *node = nodes[i];
        if (!node) continue;
        __try {
            shown += ShowNodeIfMatch(node, anyName, mesh, x, y, z);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            WriteResult("warn: restore raised on node %p at %.2f %.2f %.2f", node, x, y, z);
        }
    }
    free(nodes);
    return shown;
}

static int RestoreLevelObject(const char *mesh, float x, float y, float z)
{
    int had = 0;
    for (int i = g_hidden_count - 1; i >= 0; i--) {
        if (!HiddenRecordMatches(i, mesh, x, y, z)) continue;
        g_hidden[i] = g_hidden[--g_hidden_count];   // swap-remove
        had = 1;
    }
    if (!had) return 0;
    ShowLiveNodesAt(mesh, x, y, z);
    return 1;
}

// ---- in-world editor preview: engine debug-draw (aux geom) -----------------
// Certified in the resolve table:
//   IRenderer::GetIRenderAuxGeom slot 199 (vtable id BAK_ID_VT_IRENDERER)
//   IRenderAuxGeom::SetRenderFlags slot 1, DrawLine slot 8 (vtable id BAK_ID_VT_IAUXGEOM)
// Vec3 = 3 floats, ColorB = 4 bytes (stock CryEngine layout). The result is real
// in-game wireframes: red = what a keypress would delete, green = prop ghost.
typedef void* (__fastcall *fn_GetAuxGeom)(void *renderer);
typedef void  (__fastcall *fn_AuxSetFlags)(void *aux, unsigned flags);
typedef void  (__fastcall *fn_AuxDrawLine)(void *aux, const float v0[3], const unsigned char col0[4],
                                           const float v1[3], const unsigned char col1[4], float thickness);

static void *g_pRenderer = NULL;
static void *g_pAuxGeom = NULL;
static fn_AuxDrawLine g_auxDrawLine = NULL;
static int   g_aux_failed = 0;

__declspec(dllexport) void bak_core_set_edit_mode(int on)
{
    g_edit_mode = on ? 1 : 0;
    bak_core_note("edit mode -> %d", g_edit_mode);
    if (!g_edit_mode) { g_ghost_valid = 0; g_target_valid = 0; }
}
__declspec(dllexport) int bak_core_edit_mode(void) { return g_edit_mode; }

// PLACE vs DELETE mode. Lua owns the semantics; this copy exists so the palette
// can light up the button that reflects the REAL current mode rather than the one
// last clicked (a stale highlight is a lying UI).
__declspec(dllexport) void bak_core_set_mode(int m)
{
    g_mode = m ? 1 : 0;
    if (g_mode == 0) g_target_valid = 0;    // PLACE mode: hide deletion target box
    if (g_mode == 1) g_ghost_valid = 0;     // DELETE mode: hide placement ghost box
}
__declspec(dllexport) int  bak_core_get_mode(void) { return g_mode; }

// ghost box from centre + size (the Lua side owns the numbers)
__declspec(dllexport) void bak_core_set_ghost_box(float cx, float cy, float cz,
                                                  float sx, float sy, float sz, int valid)
{
    g_ghost_box[0] = cx - sx * 0.5f; g_ghost_box[1] = cy - sy * 0.5f; g_ghost_box[2] = cz - sz * 0.5f;
    g_ghost_box[3] = cx + sx * 0.5f; g_ghost_box[4] = cy + sy * 0.5f; g_ghost_box[5] = cz + sz * 0.5f;
    g_ghost_valid = valid;
}

__declspec(dllexport) void bak_core_set_target_box(float mnx, float mny, float mnz,
                                                   float mxx, float mxy, float mxz, int valid)
{
    g_target_box[0] = mnx; g_target_box[1] = mny; g_target_box[2] = mnz;
    g_target_box[3] = mxx; g_target_box[4] = mxy; g_target_box[5] = mxz;
    g_target_valid = valid;
}

static float g_npc_box[6] = { 0 };
static int   g_npc_box_valid = 0;

__declspec(dllexport) void bak_core_set_npc_box_center(float cx, float cy, float cz,
                                                       float sx, float sy, float sz, int valid)
{
    g_npc_box[0] = cx - sx * 0.5f; g_npc_box[1] = cy - sy * 0.5f; g_npc_box[2] = cz - sz * 0.5f;
    g_npc_box[3] = cx + sx * 0.5f; g_npc_box[4] = cy + sy * 0.5f; g_npc_box[5] = cz + sz * 0.5f;
    g_npc_box_valid = valid;
}

__declspec(dllexport) void bak_core_set_target_box_center(float cx, float cy, float cz,
                                                          float sx, float sy, float sz, int valid)
{
    g_target_box[0] = cx - sx * 0.5f; g_target_box[1] = cy - sy * 0.5f; g_target_box[2] = cz - sz * 0.5f;
    g_target_box[3] = cx + sx * 0.5f; g_target_box[4] = cy + sy * 0.5f; g_target_box[5] = cz + sz * 0.5f;
    g_target_valid = valid;
}

// ---- NPC Director world markers (hub furniture / guard posts of the selected hub) ----
#define NPC_MARKS_MAX 96
static float         g_marks[NPC_MARKS_MAX][6];
static unsigned char g_mark_col[NPC_MARKS_MAX][3];
static volatile int  g_marks_n = 0;

__declspec(dllexport) void bak_core_set_npc_marks(const char *spec)
{
    int n = 0;
    const char *p = spec ? spec : "";
    g_marks_n = 0;                                   // drawing thread sees 0 while we rewrite
    while (*p && n < NPC_MARKS_MAX) {
        float v[9]; int k = 0;
        char *end = NULL;
        while (k < 9) {
            v[k] = (float)strtod(p, &end);
            if (end == p) break;
            p = end; k++;
        }
        if (k == 9) {
            g_marks[n][0] = v[0] - v[3] * 0.5f; g_marks[n][1] = v[1] - v[4] * 0.5f; g_marks[n][2] = v[2];
            g_marks[n][3] = v[0] + v[3] * 0.5f; g_marks[n][4] = v[1] + v[4] * 0.5f; g_marks[n][5] = v[2] + v[5];
            g_mark_col[n][0] = (unsigned char)v[6]; g_mark_col[n][1] = (unsigned char)v[7]; g_mark_col[n][2] = (unsigned char)v[8];
            n++;
        }
        while (*p && *p != ';') p++;
        if (*p == ';') p++;
    }
    g_marks_n = n;
}

static void EnsureAuxGeom(void)
{
    if (g_pAuxGeom || g_aux_failed) return;
    if (!g_pRenderer)
        g_pRenderer = GEnvFindMember((char *)g_gEnv, BAKMAP_GENV_SIZE, g_whgame_base, BAKMAP_VT_IRENDERER);
    if (!g_pRenderer) { g_aux_failed = 1; bak_core_note("aux: NO IRenderer in gEnv (vtable %08x)", BAKMAP_VT_IRENDERER); return; }
    void *getAux = ResolveVtableSlot(g_pRenderer, BAKMAP_VT_IRENDERER_GETAUXGEOM);
    if (!getAux) { g_aux_failed = 1; bak_core_note("aux: no GetIRenderAuxGeom slot on renderer %p", (void *)g_pRenderer); return; }
    g_pAuxGeom = ((fn_GetAuxGeom)getAux)(g_pRenderer);
    if (!g_pAuxGeom) { g_aux_failed = 1; bak_core_note("aux: GetIRenderAuxGeom returned NULL"); return; }
    g_auxDrawLine = (fn_AuxDrawLine)ResolveVtableSlot(g_pAuxGeom, BAKMAP_VT_IRAUXGEOM_DRAWLINES);
    if (!g_auxDrawLine) { g_aux_failed = 1; g_pAuxGeom = NULL; bak_core_note("aux: no DrawLine on aux geom %p", (void *)g_pAuxGeom); return; }
    void *setFlags = ResolveVtableSlot(g_pAuxGeom, BAKMAP_VT_IRAUXGEOM_SETRENDERFLAGS);
    if (setFlags) __try { ((fn_AuxSetFlags)setFlags)(g_pAuxGeom, BAKMAP_AUXGEOM_FULLY3D); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
    bak_core_note("aux geom ready: renderer=%p aux=%p drawline=%p",
                  (void *)g_pRenderer, g_pAuxGeom, (void *)g_auxDrawLine);
}

static void BoxCorner(const float b[6], int i, float out[3])
{
    out[0] = (i & 1) ? b[3] : b[0];
    out[1] = (i & 2) ? b[4] : b[1];
    out[2] = (i & 4) ? b[5] : b[2];
}

static void DrawWireBox(const float b[6], unsigned char r, unsigned char g, unsigned char bl)
{
    static const int E[12][2] = {
        {0,1},{1,3},{2,3},{0,2},{4,5},{5,7},{6,7},{4,6},{0,4},{1,5},{2,6},{3,7}
    };
    unsigned char col[4] = { r, g, bl, 255 };
    float a[3], c[3];
    for (int e = 0; e < 12; e++) {
        BoxCorner(b, E[e][0], a);
        BoxCorner(b, E[e][1], c);
        __try { g_auxDrawLine(g_pAuxGeom, a, col, c, col, 2.0f); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    }
}

// called every frame from the plugin task while edit mode is on
__declspec(dllexport) void bak_core_draw_preview(void)
{
    static int draw_logged = 0;
    // NPC Director focus box: drawn in DevMode even when the map editor is off
    if (g_npc_box_valid) {
        EnsureAuxGeom();
        if (g_pAuxGeom && g_auxDrawLine) DrawWireBox(g_npc_box, 80, 170, 255);   // blue
    }
    if (g_marks_n > 0) {
        EnsureAuxGeom();
        if (g_pAuxGeom && g_auxDrawLine) {
            int n = g_marks_n;
            for (int i = 0; i < n; i++) DrawWireBox(g_marks[i], g_mark_col[i][0], g_mark_col[i][1], g_mark_col[i][2]);
        }
    }
    if (!g_edit_mode) { draw_logged = 0; return; }
    if (!draw_logged) { draw_logged = 1; bak_core_note("draw_preview: active (aux=%p)", (void *)g_pAuxGeom); }
    EnsureAuxGeom();
    if (!g_pAuxGeom || !g_auxDrawLine) return;
    if (g_mode == 1 && g_target_valid) DrawWireBox(g_target_box, 255, 70, 70);    // red: what DELETE removes
    if (g_mode == 0 && g_ghost_valid)  DrawWireBox(g_ghost_box, 90, 255, 140);    // green: ghost placement
}

// ---- numpad input: the editor's key surface -------------------------------
// Polled every frame from the plugin's task; edges only; commands go through the
// existing queue so all Lua work stays on the game thread.
typedef struct { int vk; const char *cmd; } KeyCmd;
static const KeyCmd KEYMAP[] = {
    // numpad layer
    { VK_MULTIPLY, "edmode" },        // numpad *  : enter / leave edit mode
    { VK_DIVIDE,   "mode"   },        // numpad /  : swap PLACE <-> DELETE mode
    { VK_NUMPAD1,  "place"  },        // 1         : drop the ghost prop here
    { VK_NUMPAD2,  "del"    },        // 2         : delete what the red box marks
    { VK_NUMPAD3,  "undo"   },        // 3         : undo last prop
    { VK_NUMPAD4,  "rotl"   },        // 4 / 6     : rotate ghost
    { VK_NUMPAD6,  "rotr"   },
    { VK_NUMPAD7,  "scl-"   },        // 7 / 9     : scale ghost
    { VK_NUMPAD9,  "scl+"   },
    { VK_NUMPAD8,  "nfwd"   },        // 8         : nudge forward
    { VK_DECIMAL,  "nback"  },        // .         : nudge back
    { VK_NUMPAD5,  "ndown"  },        // 5 / 0     : nudge down / up
    { VK_NUMPAD0,  "nup"    },
    { VK_ADD,      "meshnext" },      // + / -     : next / previous mesh (place) or target (del)
    { VK_SUBTRACT, "meshprev" },
    { VK_TAB,      "targetnext" },    // Tab       : cycle delete target
    // arrow / editing-cluster layer (same commands, for keyboards without a
    // usable numpad — every one of these is unbound in KCD2's default scheme)
    { VK_INSERT,   "edmode"  },
    { VK_RETURN,   "place"   },
    { VK_DELETE,   "del"     },
    { VK_LEFT,     "rotl"    },
    { VK_RIGHT,    "rotr"    },
    { VK_UP,       "nfwd"    },
    { VK_DOWN,     "nback"   },
    { VK_PRIOR,    "nup"     },       // PageUp / PageDown = lift / lower
    { VK_NEXT,     "ndown"   },
    { VK_OEM_PLUS, "scl+"    },
    { VK_OEM_MINUS, "scl-"   },
    { VK_OEM_2,    "meshnext" },      // '/' next mesh, ';' previous
    { VK_OEM_5,    "mode"    },       // '\' swap PLACE <-> DELETE (unbound in KCD2's defaults)
    { VK_OEM_7,    "undodel"  },      // ' undo the last delete (apostrophe, unbound)
    { VK_OEM_1,    "meshprev" },
    { VK_OEM_6,    "targetnext" },    // ']' cycle target forward
    { VK_OEM_4,    "targetprev" },    // '[' cycle target backward
};
#define KEYMAP_N ((int)(sizeof(KEYMAP) / sizeof(KEYMAP[0])))
static int g_key_prev[KEYMAP_N];

// ---- native command queue (palette -> game thread) -------------------------
// The palette window lives on its own thread and must never touch the engine;
// it queues "!cmd" lines that the plugin's per-frame task executes here.
#define NCMD_SLOTS 16
static char g_ncmd[NCMD_SLOTS][512];
static int  g_ncmd_head = 0, g_ncmd_tail = 0;
static CRITICAL_SECTION g_ncmd_cs;
static BOOL g_ncmd_cs_init = FALSE;

__declspec(dllexport) int bak_core_enqueue_ncmd(const char *line)
{
    if (!line || !line[0]) return 0;
    if (!g_ncmd_cs_init) { InitializeCriticalSection(&g_ncmd_cs); g_ncmd_cs_init = TRUE; }
    EnterCriticalSection(&g_ncmd_cs);
    int next = (g_ncmd_tail + 1) % NCMD_SLOTS;
    int ok = (next != g_ncmd_head);
    if (ok) { strncpy(g_ncmd[g_ncmd_tail], line, 511); g_ncmd[g_ncmd_tail][511] = 0; g_ncmd_tail = next; }
    LeaveCriticalSection(&g_ncmd_cs);
    return ok;
}

static int NcmdTake(char *out /* >=512 */)
{
    if (!g_ncmd_cs_init) return 0;
    EnterCriticalSection(&g_ncmd_cs);
    int got = (g_ncmd_head != g_ncmd_tail);
    if (got) { strcpy(out, g_ncmd[g_ncmd_head]); g_ncmd_head = (g_ncmd_head + 1) % NCMD_SLOTS; }
    LeaveCriticalSection(&g_ncmd_cs);
    return got;
}

// executed on the game/render thread from the plugin task
__declspec(dllexport) void bak_core_run_ncmds(void)
{
    char line[512];
    for (int guard = 0; guard < 8 && NcmdTake(line); guard++) {
        int av = 0; const char* hit = "";
        const float* aim = bak_core_get_aim(&av, &hit);
        if (strcmp(line, "scan_aim") == 0) {
            if (av && aim) __try { bak_core_list_at(aim[0], aim[1], aim[2], 0.3f); } __except (EXCEPTION_EXECUTE_HANDLER) { }
        } else if (strcmp(line, "del_aim") == 0) {
            if (av && aim) __try { bak_core_hide_at(aim[0], aim[1], aim[2], 0.3f); } __except (EXCEPTION_EXECUTE_HANDLER) { }
        } else if (strcmp(line, "restore_all") == 0) {
            bak_core_restore_all();
        } else if (!strncmp(line, "del_one|", 8)) {
            // "del_one|<mesh>|<x y z>" — the palette's exact-node delete
            char mesh[256] = { 0 };
            float x = 0, y = 0, z = 0;
            char* p1 = strchr(line + 8, '|');
            if (p1) {
                size_t n = (size_t)(p1 - (line + 8));
                if (n > sizeof(mesh) - 1) n = sizeof(mesh) - 1;
                memcpy(mesh, line + 8, n); mesh[n] = 0;
                if (sscanf(p1 + 1, "%f %f %f", &x, &y, &z) == 3) {
                    __try {
                        int r = bak_core_hide(mesh, x, y, z);
                        bak_core_note("del_one %s -> %d", mesh, r);
                    } __except (EXCEPTION_EXECUTE_HANDLER) { }
                }
            }
        } else if (strcmp(line, "save_stages") == 0) {
            const char* txt = bak_core_get_stage_text();
            if (txt && txt[0]) {
#ifdef BAK_RUNTIME_ONLY
                FILE* f = NULL;     // public build: no temp-file export
#else
                static char stages_path[MAX_PATH];
                FILE* f = fopen(bak_tmp_path(stages_path, sizeof(stages_path), "bak_map_stages.json"), "w");
#endif
                if (f) { fputs(txt, f); fclose(f); bak_core_note("stages.json written (%d bytes)", (int)strlen(txt)); }
            } else bak_core_note("save_stages: no stage text yet (commit first)");
        }
    }
}

// ---- key probe: tell me which virtual-key codes YOUR numpad actually sends ----
// (NumLock off turns 2/4/6/8 into arrow keys, so the mapping must be measured,
// not assumed.) `bakMap.keysProbe(12)` logs every rising key edge for 12 seconds.
static int   g_probe_ticks = 0;
static BYTE  g_probe_prev[256];

__declspec(dllexport) void bak_core_keys_probe(int seconds)
{
    if (seconds <= 0) seconds = 10;
    g_probe_ticks = seconds * 60;                 // ~60 ticks/s
    memset(g_probe_prev, 0, sizeof(g_probe_prev));
    bak_core_note("keyprobe: started (%ds) — press your keys now", seconds);
}

static void ProbeKeys(void)
{
    if (g_probe_ticks <= 0) return;
    g_probe_ticks--;
    for (int vk = 0x01; vk < 0x100; vk++) {
        int down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down && !g_probe_prev[vk]) bak_core_note("keyprobe: vk=0x%02X", vk);
        g_probe_prev[vk] = (BYTE)down;
    }
    if (g_probe_ticks == 0) bak_core_note("keyprobe: finished");
}

__declspec(dllexport) void bak_core_input_poll(void)
{
    static int logged_edges = 0;
    static int s_ctrl_z_prev = 0;
    static int s_ctrl_back_prev = 0;

    ProbeKeys();

    HWND fg = GetForegroundWindow();
    if (!fg) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return;

    // Guard: if keyboard focus is in an Edit control (e.g. palette search or stage name),
    // NEVER process navigation/typing hotkeys.
    HWND focus = GetFocus();
    if (focus) {
        char cls[64] = { 0 };
        if (GetClassNameA(focus, cls, sizeof(cls)) && _stricmp(cls, "Edit") == 0) return;
    }

    // Ctrl+Z or Ctrl+Backspace = safe fallback undo (never fires on bare typing)
    int ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    int zDown    = (GetAsyncKeyState('Z') & 0x8000) != 0;
    int ctrlZ    = ctrlDown && zDown;
    if (ctrlZ && !s_ctrl_z_prev && g_edit_mode) {
        bak_core_enqueue_cmd("undo");
    }
    s_ctrl_z_prev = ctrlZ;

    int backDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
    int ctrlBack = ctrlDown && backDown;
    if (ctrlBack && !s_ctrl_back_prev && g_edit_mode) {
        bak_core_enqueue_cmd("undo");
    }
    s_ctrl_back_prev = ctrlBack;

    for (int i = 0; i < KEYMAP_N; i++) {
        int down = (GetAsyncKeyState(KEYMAP[i].vk) & 0x8000) != 0;
        int was  = g_key_prev[i];
        g_key_prev[i] = down;
        if (!down || was) continue;                                   // rising edge only
        // first 30 presses anywhere in the numpad set are logged unconditionally,
        // so a stuck/never-firing poll is visible without running the probe command
        if (logged_edges < 30) {
            logged_edges++;
            bak_core_note("keyedge %s (vk=0x%02X) editMode=%d -> %s",
                          KEYMAP[i].cmd, KEYMAP[i].vk, g_edit_mode, "queued");
        }
        if (g_probe_ticks > 0) bak_core_note("keyprobe: mapped hit '%s' (vk=0x%02X)", KEYMAP[i].cmd, KEYMAP[i].vk);
        // Tool UI rework P1: editor keys are live ONLY while edit mode is on. The key that
        // toggles edit mode itself (numpad * / Insert = "edmode") always stays live.
        if (!g_edit_mode && strcmp(KEYMAP[i].cmd, "edmode") != 0) continue;
        bak_core_enqueue_cmd(KEYMAP[i].cmd);
    }
}

// undo EVERYTHING hidden this session — no restart needed (runtime-only state)
void bak_core_hidden_reset(void)
{
    g_hidden_count = 0;
    g_target_valid = 0;
}

int bak_core_restore_all(void)
{
    int n = 0;
    while (g_hidden_count > 0) {
        g_hidden_count--;                          // pop first, then show the LIVE node at the recorded spot
        ShowLiveNodesAt(g_hidden[g_hidden_count].mesh, g_hidden[g_hidden_count].x,
                        g_hidden[g_hidden_count].y, g_hidden[g_hidden_count].z);
        n++;
    }
    return n;
}

static void RunJob(const char *line)
{
    char kind[32] = { 0 }, mesh[512] = { 0 };
    float x = 0, y = 0, z = 0, r = 0;
    // probe <x> <y> <z> <radius> — list render nodes with names/centres
    if (sscanf(line, "probe %f %f %f %f", &x, &y, &z, &r) == 4) {
        if (!g_p3DEngine || r <= 0) { WriteResult("err no 3dengine or bad radius"); return; }
        void **nodes = NULL;
        unsigned n = QueryNodes(g_p3DEngine, x - r, y - r, z - r, x + r, y + r, z + r, &nodes);
        FILE *f = OPEN_RESULT();
        if (!f) { free(nodes); return; }
        fprintf(f, "probe %.1f %.1f %.1f r=%.1f nodes=%u\n", x, y, z, r, n);
        if (nodes) {
            unsigned shown = n > 200 ? 200 : n;
            for (unsigned i = 0; i < shown; i++) {
                void *node = nodes[i];
                if (!node) continue;
                fn_GetBBox getBBox = (fn_GetBBox)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETBBOX);
                fn_GetName getName = (fn_GetName)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETNAME);
                fn_GetRenderNodeType getType = (fn_GetRenderNodeType)ResolveVtableSlot(node, BAKMAP_VT_IRENDERNODE_GETRENDERNODETYPE);
                unsigned type = getType ? getType(node) : 0;
                float bb[6] = { 0 };
                if (getBBox) getBBox(node, bb);
                const char *nm = getName ? getName(node) : "";
                fprintf(f, "  t=%u  %s  bb=%.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                        type, nm ? nm : "", bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]);
            }
            free(nodes);
        }
        fclose(f);
        return;
    }
    // remove brush|vegetation <mesh-or-any> <x> <y> <z>
    if (sscanf(line, "remove %31s %511s %f %f %f", kind, mesh, &x, &y, &z) == 5) {
        int res = HideLevelObject(g_p3DEngine, mesh, x, y, z, NULL);
        if (res < 0) WriteResult("err resolve (3dEngine=%p)", (void *)g_p3DEngine);
        else if (res == 0) WriteResult("ok 0 (no node matched at %.2f %.2f %.2f)", x, y, z);
        else WriteResult("ok 1 hidden (%s @ %.2f %.2f %.2f)", mesh, x, y, z);
        return;
    }
    // restore <mesh> <x> <y> <z> — un-hide a node hidden this session
    if (sscanf(line, "restore %511s %f %f %f", mesh, &x, &y, &z) == 4) {
        int res = RestoreLevelObject(mesh, x, y, z);
        WriteResult(res ? "ok 1 restored (%s)" : "ok 0 (nothing hidden matches %s)", mesh);
        return;
    }
    // hideat <x> <y> <z> [pad] — sweep-hide (the core writes the detail listing)
    if (sscanf(line, "hideat %f %f %f %f", &x, &y, &z, &r) >= 3) {
        bak_core_hide_at(x, y, z, r > 0 ? r : 0.5f);
        return;
    }
    // listat <x> <y> <z> [pad] — dry run listing
    if (sscanf(line, "listat %f %f %f %f", &x, &y, &z, &r) >= 3) {
        bak_core_list_at(x, y, z, r > 0 ? r : 0.5f);
        return;
    }
    WriteResult("err bad job line: %s", line);
}

static DWORD WINAPI JobThread(LPVOID arg)
{
    (void)arg;
    int first = 1;
    for (;;) {
        if (g_job_running) break;
        if (first) {
            first = 0;
            // proves from outside that the worker is alive (it did not run in the
            // first KCSE build — DllMain started it, so log the fact explicitly)
            bak_core_note("worker: alive (job=%s)", JOB_PATH);
        }
        FILE *f = fopen(JOB_PATH, "r");
        if (f) {
            char line[1024] = { 0 };
            if (fgets(line, sizeof(line), f)) {
                fclose(f);
                // consume the job: rename so it isn't re-run while we work
                char bak[1100];
                _snprintf(bak, sizeof(bak), "%s.done", JOB_PATH);
                remove(bak);
                if (rename(JOB_PATH, bak) == 0) {
                    __try {
                        RunJob(line);
                    }
                    __except (EXCEPTION_EXECUTE_HANDLER) {
                        WriteResult("err SEH during job: %s", line);
                    }
                    remove(bak);
                }
            } else {
                fclose(f);
            }
        }
        WaitForSingleObject(g_job_wake, 250);
    }
    return 0;
}

static void WakeJob(void)
{
    if (g_job_wake) SetEvent(g_job_wake);
}

// ---- bak_map_* console handlers --------------------------------------------
// ConsoleCommandFunc signature: void (*)(IConsoleCmdArgs*)
static void CmdPing(void *args)
{
    (void)args;
    FILE *f = OPEN_RESULT();
    if (f) { fprintf(f, "bak_map alive (console=%p 3d=%p entity=%p script=%p hidden=%d)",
                     (void *)g_pConsole, (void *)g_p3DEngine,
                     (void *)g_pEntitySys, (void *)g_pScriptSys, g_hidden_count); fclose(f); }
}

static void CmdFlush(void *args) { (void)args; WakeJob(); }

// result-file note, for out-of-process verification of plugin lifecycle
// NOTE: appends to its OWN diagnostic file — the shared result file is a single
// slot that every command overwrites, which made multi-step traces unreadable.
static BOOL g_diag_truncated = FALSE;
void bak_core_note(const char *fmt, ...)
{
#ifdef BAK_RUNTIME_ONLY
    (void)fmt;                      // public build: no %TEMP%\bak_map_diag.txt
    return;
#else
    static char diag_path[MAX_PATH];
    FILE *f = fopen(bak_tmp_path(diag_path, sizeof(diag_path), "bak_map_diag.txt"),
                    g_diag_truncated ? "a" : "w");
    g_diag_truncated = TRUE;
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
#endif
}

// JSON array of this session's hidden records, so Lua (or the add-on) can
// assemble a stage file: [{"mesh":"...","x":1.00,"y":2.00,"z":3.00}, ...]
__declspec(dllexport) const char *bak_core_hidden_json(void)
{
    static char buf[48 * 1024];
    int off = 0;
    off += _snprintf(buf + off, sizeof(buf) - off - 1, "[");
    for (int i = 0; i < g_hidden_count && off < (int)sizeof(buf) - 600; i++) {
        off += _snprintf(buf + off, sizeof(buf) - off - 1,
                         "%s{\"mesh\":\"%s\",\"x\":%.2f,\"y\":%.2f,\"z\":%.2f}",
                         i ? "," : "", g_hidden[i].mesh,
                         g_hidden[i].x, g_hidden[i].y, g_hidden[i].z);
    }
    off += _snprintf(buf + off, sizeof(buf) - off - 1, "]");
    buf[off] = 0;
    return buf;
}

// ---- plugin-facing API (consumed by kcse_plugin.cpp) ------------------------
// The engine members of gEnv are assigned during engine init, NOT at load time:
// every entry point resolves lazily so a KCSE plugin can call them from
// PreDataLoaded onwards.
__declspec(dllexport) int bak_core_resolve(void)
{
    if (g_p3DEngine && g_pScriptSys && g_pConsole) return 1;
    return ResolveEngine() ? 1 : 0;
}

__declspec(dllexport) void *bak_core_script_system(void)
{
    if (!g_pScriptSys) ResolveEngine();
    return g_pScriptSys;
}

__declspec(dllexport) void *bak_core_3d_engine(void)
{
    if (!g_p3DEngine) ResolveEngine();
    return g_p3DEngine;
}

int bak_core_hide(const char *mesh, float x, float y, float z)
{
    if (!g_p3DEngine && !ResolveEngine()) return -1;
    return HideLevelObject(g_p3DEngine, mesh, x, y, z, NULL);
}

__declspec(dllexport) int bak_core_restore(const char *mesh, float x, float y, float z)
{
    return RestoreLevelObject(mesh, x, y, z);
}

__declspec(dllexport) unsigned bak_core_probe(float x, float y, float z, float radius)
{
    if (!g_p3DEngine && !ResolveEngine()) return 0;
    char line[160];
    _snprintf(line, sizeof(line), "probe %.2f %.2f %.2f %.2f", x, y, z, radius);
    RunJob(line);   // writes the full node listing to the result file
    void **nodes = NULL;
    unsigned n = QueryNodes(g_p3DEngine, x - radius, y - radius, z - radius,
                            x + radius, y + radius, z + radius, &nodes);
    if (nodes) free(nodes);
    return n;
}

__declspec(dllexport) void bak_core_runjob(const char *line)
{
    if (!line) return;
    if (!g_p3DEngine && !ResolveEngine()) return;
    RunJob(line);
}

__declspec(dllexport) int bak_core_hidden_count(void) { return g_hidden_count; }

__declspec(dllexport) int bak_core_add_command(const char *name, void *fn, const char *desc)
{
    if (!name || !fn) return 0;
    if (!g_pConsole && !ResolveEngine()) return 0;
    AddCommand(name, fn, desc ? desc : "");
    return 1;
}

__declspec(dllexport) int bak_core_ensure_console(void)
{
    if (g_console_ready) return 1;
    if (!g_pConsole && !ResolveEngine()) return 0;
    AddCommand(CMD_PING, (void *)CmdPing,
               "bak_map: alive check (writes the result file)");
    AddCommand(CMD_FLUSH, (void *)CmdFlush,
               "bak_map: process the job file now");
    g_console_ready = TRUE;
    return 1;
}

// ---- DLL lifecycle ----------------------------------------------------------
BOOL WINAPI DllMain(HINSTANCE hDll, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hDll);
        // no engine resolution here: gEnv members are filled during engine init.
        // the job worker resolves lazily per request.
#ifndef BAK_RUNTIME_ONLY            // public build: no worker thread polling %TEMP%\bak_map_job.txt
        g_job_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        g_job_thread = CreateThread(NULL, 0, JobThread, NULL, 0, NULL);
#endif
        ResolveEngine();            // opportunistic — usually a no-op this early
        bak_core_ensure_console();  // retried from the plugin at PreDataLoaded
    }
    else if (reason == DLL_PROCESS_DETACH) {
        g_console_ready = FALSE;
        g_job_running = 1;
        if (g_job_wake) SetEvent(g_job_wake);
        if (g_job_thread) {
            WaitForSingleObject(g_job_thread, 1000);
            CloseHandle(g_job_thread);
        }
        if (g_job_wake) CloseHandle(g_job_wake);
    }
    return TRUE;
}