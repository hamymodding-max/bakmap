// bakMap — KCSE plugin publishing map-editing primitives into the game's Lua.
//
// Architecture (chosen 2026-10-17):
//   * native core (bak_map.c) holds the proven engine primitives:
//     I3DEngine::GetObjectsInBox (slot 243) + IRenderNode::GetName/GetBBox/Hide
//     (slots 9/4/68) — all resolved by gEnv member scan + vtable match.
//   * this plugin is loaded by KCSE at game start (no injection), publishes the
//     Lua global `bakMap` at PreDataLoaded, and re-applies stages on LoadGame.
//
// Lua API:  bakMap.status() -> string
//           bakMap.hide(mesh, x, y, z) -> number (1 hidden / 0 no match / -1 unresolved)
//           bakMap.restore(mesh, x, y, z) -> number
//           bakMap.probe(x, y, z, radius) -> number (full listing -> result file)
//           bakMap.job(line) -> number (raw job line, e.g. "remove brush <mesh> x y z")
//           bakMap.hidden() -> number (nodes hidden this session)
//           bakMap.log(line) -> number (1 = written to <game folder>\become_a_knight.log, bak_log.cpp)
//           bakMap.logPath() -> string (that file's full path)

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "KCSE/KCSEAPI.h"
#include "crysystem/ScriptAnyValue.h"
#include "crysystem/SUserFunctionDesc.h"
#include "crysystem/functor.h"
#include "Offsets/vtables/IScriptSystem.h"
#include "Offsets/vtables/IScriptTable.h"
#include "Offsets/vtables/IFunctionHandler.h"

#include "bak_map_core.h"
#include "bak_log.h"

using Offsets::IFunctionHandler;
using Offsets::IScriptSystem;
using Offsets::IScriptTable;

static IScriptSystem* g_ss     = nullptr;
static IScriptTable*  g_bakMap = nullptr;

// ---------------------------------------------------------------- arg helpers
// Preset type ANY_ANY accepts whatever Lua passes (presetting a required type
// raises a script error on mismatch); we coerce ourselves instead.
static bool ArgNum(IFunctionHandler* pH, int idx, float& out)
{
    ScriptAnyValue a;
    a.type = ANY_ANY;
    if (!pH->GetParamAny(idx, a)) return false;
    if (a.type == ANY_TNUMBER) { out = a.number; return true; }
    if (a.type == ANY_TSTRING && a.str) { out = (float)atof(a.str); return true; }
    return false;
}

static bool ArgStr(IFunctionHandler* pH, int idx, const char*& out)
{
    ScriptAnyValue a;
    a.type = ANY_ANY;
    if (!pH->GetParamAny(idx, a)) return false;
    if (a.type == ANY_TSTRING && a.str) { out = a.str; return true; }
    return false;
}

static int OkNum(IFunctionHandler* pH, float v)  { return pH->EndFunctionAny(ScriptAnyValue(v)); }
static int OkStr(IFunctionHandler* pH, const char* s) { return pH->EndFunctionAny(ScriptAnyValue(s ? s : "")); }

// ------------------------------------------------------------------- handlers
static int LuaStatus(IFunctionHandler* pH)
{
    char buf[256];
    _snprintf(buf, sizeof(buf),
              "bakMap: engine=%d 3d=%p script=%p console_ready=%d hidden=%d",
              bak_core_resolve(), bak_core_3d_engine(), bak_core_script_system(),
              bak_core_ensure_console(), bak_core_hidden_count());
    return OkStr(pH, buf);
}

static int LuaHide(IFunctionHandler* pH)
{
    const char* mesh = nullptr;
    float x = 0, y = 0, z = 0;
    if (!ArgStr(pH, 1, mesh) || !ArgNum(pH, 2, x) || !ArgNum(pH, 3, y) || !ArgNum(pH, 4, z))
        return OkStr(pH, "usage: bakMap.hide(mesh, x, y, z)");
    return OkNum(pH, (float)bak_core_hide(mesh, x, y, z));
}

// the mod's own log (bak_log.cpp): the Lua bootstrap routes every "[BAK..." line here instead of kcd.log
static int LuaLog(IFunctionHandler* pH)
{
    const char* s = nullptr;
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    return OkNum(pH, (float)bak_log_line(s));
}
static int LuaLogPath(IFunctionHandler* pH) { return OkStr(pH, bak_log_path()); }

static int LuaRestore(IFunctionHandler* pH)
{
    const char* mesh = nullptr;
    float x = 0, y = 0, z = 0;
    if (!ArgStr(pH, 1, mesh) || !ArgNum(pH, 2, x) || !ArgNum(pH, 3, y) || !ArgNum(pH, 4, z))
        return OkStr(pH, "usage: bakMap.restore(mesh, x, y, z)");
    return OkNum(pH, (float)bak_core_restore(mesh, x, y, z));
}

static int LuaProbe(IFunctionHandler* pH)
{
    float x = 0, y = 0, z = 0, r = 0;
    if (!ArgNum(pH, 1, x) || !ArgNum(pH, 2, y) || !ArgNum(pH, 3, z) || !ArgNum(pH, 4, r))
        return OkStr(pH, "usage: bakMap.probe(x, y, z, radius)");
    return OkNum(pH, (float)bak_core_probe(x, y, z, r));
}

static int LuaJob(IFunctionHandler* pH)
{
    const char* line = nullptr;
    if (!ArgStr(pH, 1, line)) return OkStr(pH, "usage: bakMap.job(\"remove brush <mesh> x y z\")");
    bak_core_runjob(line);
    return OkNum(pH, 1.0f);
}

static int LuaHidden(IFunctionHandler* pH)
{
    return OkNum(pH, (float)bak_core_hidden_count());
}

// hideAt(x, y, z [, pad]) — sweep: hide+unphysicalize every non-excluded static
// whose bbox contains the point. This is what makes a walkable gap: the level
// composites several nodes at one spot (wall + designer brush + wall walk).
static int LuaHideAt(IFunctionHandler* pH)
{
    float x = 0, y = 0, z = 0, pad = 0.5f;
    if (!ArgNum(pH, 1, x) || !ArgNum(pH, 2, y) || !ArgNum(pH, 3, z))
        return OkStr(pH, "usage: bakMap.hideAt(x, y, z [, pad])");
    ScriptAnyValue a; a.type = ANY_ANY;
    if (pH->GetParamAny(4, a) && a.type == ANY_TNUMBER) pad = a.number;
    return OkNum(pH, (float)bak_core_hide_at(x, y, z, pad));
}

static int LuaListAt(IFunctionHandler* pH)
{
    float x = 0, y = 0, z = 0, pad = 0.5f;
    if (!ArgNum(pH, 1, x) || !ArgNum(pH, 2, y) || !ArgNum(pH, 3, z))
        return OkStr(pH, "usage: bakMap.listAt(x, y, z [, pad])");
    ScriptAnyValue a; a.type = ANY_ANY;
    if (pH->GetParamAny(4, a) && a.type == ANY_TNUMBER) pad = a.number;
    return OkNum(pH, (float)bak_core_list_at(x, y, z, pad));
}

// undo every hide from this session without restarting the game
static int LuaRestoreAll(IFunctionHandler* pH)
{
    return OkNum(pH, (float)bak_core_restore_all());
}

// setPlayer(x, y, z [, yaw]) — the mod pushes this each tick so the overlay's
// "at my position" tools know where you are
static int LuaSetPlayer(IFunctionHandler* pH)
{
    float x = 0, y = 0, z = 0, yaw = 0;
    if (!ArgNum(pH, 1, x) || !ArgNum(pH, 2, y) || !ArgNum(pH, 3, z))
        return OkNum(pH, 0.0f);
    ScriptAnyValue a; a.type = ANY_ANY;
    if (pH->GetParamAny(4, a) && a.type == ANY_TNUMBER) yaw = a.number;
    bak_core_set_player(x, y, z, yaw);
    return OkNum(pH, 1.0f);
}

static int g_devMode = 0;

// Public build (build_plugin.bat public): the authoring UI is unreachable. The Lua API
// surface stays identical so the mod's scripts keep working unchanged, but every editor
// entry point is a no-op and the palette windows are never created. The data loaders
// (bak_core_load_stages / load_casts / mesh_count, implemented in palette*.c) still ship:
// the mod reads its authored stage, cast and hub data through them at runtime.
#ifdef BAK_RUNTIME_ONLY
static const bool kUi = false;
#else
static const bool kUi = true;
#endif

// Build stamp (public build only): build_plugin.bat passes /DBAK_PUBLIC_BUILD_STAMP="<sha1>", the SHA-1 of the
// source files listed in public_source_files.txt (plugin_stamp.py computes it). The string is exported so the
// optimiser keeps it; tools/bak_map/plugin_stamp.py dll_stamp() reads it back, so a packager can refuse a DLL
// that was built from other sources than the ones in the tree.
#if defined(BAK_RUNTIME_ONLY) && defined(BAK_PUBLIC_BUILD_STAMP)
extern "C" __declspec(dllexport) const char bak_public_build_stamp[] = "BAK_PUBLIC_BUILD_STAMP=" BAK_PUBLIC_BUILD_STAMP;
#endif

static void CmdDevMode(void* args)
{
    (void)args;
    if (!kUi) { bak_core_note("devmode: not available in this build"); return; }
    g_devMode = !g_devMode;
    bak_core_note("CmdDevMode: toggled to %d", g_devMode);
    bak_core_set_dev_flag(g_devMode);
    if (!g_devMode) {
        bak_palette_close();
        bak_npc_palette_close();
        bak_browser_close();
        bak_usable_browser_close();
        bak_core_set_edit_mode(0);
        bak_core_set_ghost_box(0, 0, 0, 1, 1, 1, 0);
        bak_core_set_target_box(0, 0, 0, 0, 0, 0, 0);
    } else {
        bak_palette_start();
        bak_npc_palette_start();
    }
    if (!g_ss) g_ss = (IScriptSystem*)bak_core_script_system();
    if (g_ss) {
        char buf[128];
        int n = snprintf(buf, sizeof(buf), "if bak and bak.OnDevModeChanged then bak.OnDevModeChanged(%d) end", g_devMode);
        g_ss->ExecuteBuffer(buf, (size_t)n, "bak_devmode_sync", nullptr);
    }
}

// console: `bak_palette` shows the floating editor window
static void CmdPalette(void* args)
{
    (void)args;
    if (!kUi) { bak_core_note("palette: not available in this build"); return; }
    if (!g_devMode) {
        bak_core_note("palette: devmode disabled, enable with bak_devmode first");
        return;
    }
    bak_palette_start();
    bak_core_note("palette: start requested");
}

// console: `bak_npc` shows the floating NPC Director & Schedule Editor window
static void CmdNpcPalette(void* args)
{
    (void)args;
    if (!kUi) { bak_core_note("palette_npc: not available in this build"); return; }
    if (!g_devMode) {
        bak_core_note("palette_npc: devmode disabled, enable with bak_devmode first");
        return;
    }
    bak_npc_palette_start();
    bak_core_note("palette_npc: start requested");
}

// console: `bak_overlay` — the D3D12 hook path is SUPERSEDED: with ReShade +
// Streamline interposing DXGI in this install, dummy-swapchain creation returns
// DXGI_ERROR_INVALID_CALL (measured). The editor ships as a ReShade add-on
// (bak_map_editor.addon64) instead; this command now just reports that.
static void CmdOverlay(void* args)
{
    (void)args;
    bak_core_note("overlay: the in-game editor is the ReShade add-on (bak_map_editor.addon64); "
                  "press ReShade's overlay key (End) with a save loaded");
}

// ---- editor plumbing bindings ----------------------------------------------
// nextCommand() -> queued editor command string from the add-on, or nil
static int LuaNextCommand(IFunctionHandler* pH)
{
    const char* c = bak_core_dequeue_cmd();
    if (!c || !c[0]) return pH->EndFunction();          // nil
    return OkStr(pH, c);
}

// setAim(x, y, z [, hitName]) — the mod pushes the crosshair ray hit each tick
static int LuaSetAim(IFunctionHandler* pH)
{
    float x = 0, y = 0, z = 0;
    if (!ArgNum(pH, 1, x) || !ArgNum(pH, 2, y) || !ArgNum(pH, 3, z)) return OkNum(pH, 0.0f);
    const char* name = "";
    ArgStr(pH, 4, name);
    bak_core_set_aim(x, y, z, 1, name);
    return OkNum(pH, 1.0f);
}

// setStageText(s) — hand the assembled stage JSON to the add-on for writing
static int LuaSetStageText(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    bak_core_set_stage_text(s);
    return OkNum(pH, 1.0f);
}

// bakNPC Director bindings (Lua -> Win32 Palette)
static int LuaSetNpcRoster(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    bak_core_set_npc_roster(s);
    return OkNum(pH, 1.0f);
}

static int LuaSetNpcSchedule(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    bak_core_set_npc_schedule(s);
    return OkNum(pH, 1.0f);
}

// setNpcText(slot, text): generic NPC Director window channels
static int LuaSetNpcText(IFunctionHandler* pH)
{
    float slot = 0;
    const char* s = "";
    if (!ArgNum(pH, 1, slot)) return OkNum(pH, 0.0f);
    if (!ArgStr(pH, 2, s)) s = "";
    bak_core_set_npc_text((int)slot, s);
    return OkNum(pH, 1.0f);
}

// setNpcBox(cx,cy,cz,sx,sy,sz) / clearNpcBox(): blue focus box (DevMode)
static int LuaSetNpcBox(IFunctionHandler* pH)
{
    float a[6] = { 0, 0, 0, 1, 1, 1 };
    for (int i = 0; i < 6; i++) if (!ArgNum(pH, i + 1, a[i])) return OkNum(pH, 0.0f);
    bak_core_set_npc_box_center(a[0], a[1], a[2], a[3], a[4], a[5], 1);
    return OkNum(pH, 1.0f);
}

// rayPick(ox,oy,oz, dx,dy,dz [, maxDist]) -> rows "flag name|cx cy cz|sx sy sz|tIn tOut"
static int LuaRayPick(IFunctionHandler* pH)
{
    float v[7] = { 0, 0, 0, 0, 1, 0, 60 };
    for (int i = 0; i < 6; i++) if (!ArgNum(pH, i + 1, v[i])) return OkStr(pH, "");
    ScriptAnyValue a; a.type = ANY_ANY;
    if (pH->GetParamAny(7, a) && a.type == ANY_TNUMBER) v[6] = a.number;
    return OkStr(pH, bak_core_ray_pick(v[0], v[1], v[2], v[3], v[4], v[5], v[6]));
}

// setNpcMarks("cx cy cz sx sy sz r g b;..."): world markers for the selected hub (DevMode)
static int LuaSetNpcMarks(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) s = "";
    bak_core_set_npc_marks(s);
    return OkNum(pH, 1.0f);
}

static int LuaClearNpcBox(IFunctionHandler* pH)
{
    bak_core_set_npc_box_center(0, 0, 0, 0, 0, 0, 0);
    return OkNum(pH, 1.0f);
}

// hiddenJson() -> JSON array of the hidden records of this session
static int LuaHiddenJson(IFunctionHandler* pH)
{
    return OkStr(pH, bak_core_hidden_json());
}

// lastListing() -> the rows of the most recent scan as one string
static int LuaLastListing(IFunctionHandler* pH)
{
    return OkStr(pH, bak_core_last_listing());
}

// meshCount() / meshAt(i) — the full 11k library, for cycling from Lua
static int LuaMeshCount(IFunctionHandler* pH) { return OkNum(pH, (float)bak_core_mesh_count()); }
static int LuaMeshAt(IFunctionHandler* pH)
{
    float i = 0;
    if (!ArgNum(pH, 1, i)) return OkStr(pH, "");
    return OkStr(pH, bak_core_mesh_at((int)i));
}

// hiddenReset() / saveStages(text) / loadStages() — per-stage commit + persistence
static int LuaHiddenReset(IFunctionHandler* pH) { bak_core_hidden_reset(); return OkNum(pH, 1.0f); }
static int LuaSaveStages(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    return OkNum(pH, (float)bak_core_save_stages(s));
}
static int LuaLoadStages(IFunctionHandler* pH) { return OkStr(pH, bak_core_load_stages()); }

static int LuaSaveNpcs(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    return OkNum(pH, (float)bak_core_save_npcs(s));
}
static int LuaLoadNpcs(IFunctionHandler* pH) { return OkStr(pH, bak_core_load_npcs()); }

// saveCasts(text) / loadCasts() - bak_casts.txt: trigger-able casts (people + hubs per stage)
static int LuaSaveCasts(IFunctionHandler* pH)
{
    const char* s = "";
    if (!ArgStr(pH, 1, s)) return OkNum(pH, 0.0f);
    return OkNum(pH, (float)bak_core_save_casts(s));
}
static int LuaLoadCasts(IFunctionHandler* pH) { return OkStr(pH, bak_core_load_casts()); }

// setEditMode(1|0) — the numpad keys only act while this is on
static int LuaSetEditMode(IFunctionHandler* pH)
{
    float v = 0;
    ArgNum(pH, 1, v);
    if (!kUi) { bak_core_set_edit_mode(0); return OkNum(pH, 0.0f); }
    bak_core_set_edit_mode(v != 0.0f ? 1 : 0);
    return OkNum(pH, v);
}

// editMode() -> the C flag (Lua syncs bak.Ed.on against it)
static int LuaGetEditMode(IFunctionHandler* pH) { return OkNum(pH, (float)bak_core_edit_mode()); }

// setMode(0|1) / mode() -> PLACE or DELETE, mirrored for the palette buttons
static int LuaSetMode(IFunctionHandler* pH)
{
    float v = 0;
    ArgNum(pH, 1, v);
    bak_core_set_mode(v != 0.0f ? 1 : 0);
    return OkNum(pH, v);
}
static int LuaGetMode(IFunctionHandler* pH) { return OkNum(pH, (float)bak_core_get_mode()); }

// setGhostBox(cx, cy, cz, sx, sy, sz) — green wireframe where the prop would land
static int LuaSetGhostBox(IFunctionHandler* pH)
{
    float a[6] = { 0, 0, 0, 1, 1, 1 };
    for (int i = 0; i < 6; i++) if (!ArgNum(pH, i + 1, a[i])) return OkNum(pH, 0.0f);
    bak_core_set_ghost_box(a[0], a[1], a[2], a[3], a[4], a[5], 1);
    return OkNum(pH, 1.0f);
}

// clearGhostBox()
static int LuaClearGhostBox(IFunctionHandler* pH)
{
    bak_core_set_ghost_box(0, 0, 0, 1, 1, 1, 0);
    return OkNum(pH, 1.0f);
}

// setTargetBox(cx, cy, cz, sx, sy, sz) — red wireframe where DELETE would strike
static int LuaSetTargetBox(IFunctionHandler* pH)
{
    float a[6] = { 0, 0, 0, 1, 1, 1 };
    for (int i = 0; i < 6; i++) if (!ArgNum(pH, i + 1, a[i])) return OkNum(pH, 0.0f);
    bak_core_set_target_box_center(a[0], a[1], a[2], a[3], a[4], a[5], 1);
    return OkNum(pH, 1.0f);
}

// clearTargetBox()
static int LuaClearTargetBox(IFunctionHandler* pH)
{
    bak_core_set_target_box(0, 0, 0, 0, 0, 0, 0);
    return OkNum(pH, 1.0f);
}

// keysProbe([seconds]) — log which virtual-key codes the keyboard actually sends
static int LuaKeysProbe(IFunctionHandler* pH)
{
    float s = 15.0f;
    ArgNum(pH, 1, s);
    bak_core_keys_probe((int)s);
    return OkNum(pH, 1.0f);
}

// poll() — safety net: the mod's 100 ms tick drives the same work the frame task
// does, so keys and preview boxes keep moving even if the extender task stalls.
static int LuaPoll(IFunctionHandler* pH)
{
    if (!g_devMode) return OkNum(pH, 0.0f);
    __try {
        bak_core_input_poll();
        bak_core_run_ncmds();
        bak_core_draw_preview();
    } __except (EXCEPTION_EXECUTE_HANDLER) { }
    return OkNum(pH, 1.0f);
}

static int LuaSetDevMode(IFunctionHandler* pH)
{
    float v = 0;
    ArgNum(pH, 1, v);
    if (!kUi) { g_devMode = 0; bak_core_set_dev_flag(0); return OkNum(pH, 0.0f); }
    g_devMode = (v != 0.0f) ? 1 : 0;
    bak_core_note("devmode set to %d", g_devMode);
    bak_core_set_dev_flag(g_devMode);
    if (!g_devMode) {
        bak_palette_close();
        bak_npc_palette_close();
        bak_browser_close();
        bak_usable_browser_close();
        bak_core_set_edit_mode(0);
        bak_core_set_ghost_box(0, 0, 0, 1, 1, 1, 0);
        bak_core_set_target_box(0, 0, 0, 0, 0, 0, 0);
    }
    return OkNum(pH, (float)g_devMode);
}

static int LuaGetDevMode(IFunctionHandler* pH)
{
    return OkNum(pH, kUi ? (float)g_devMode : 0.0f);
}

static int LuaOpenPalette(IFunctionHandler* pH)
{
    if (!kUi || !g_devMode) return OkNum(pH, 0.0f);
    bak_palette_start();
    return OkNum(pH, 1.0f);
}

static int LuaClosePalette(IFunctionHandler* pH)
{
    bak_palette_close();
    return OkNum(pH, 1.0f);
}

static int LuaOpenNpcPalette(IFunctionHandler* pH)
{
    if (!kUi || !g_devMode) return OkNum(pH, 0.0f);
    bak_npc_palette_start();
    return OkNum(pH, 1.0f);
}

static int LuaCloseNpcPalette(IFunctionHandler* pH)
{
    bak_npc_palette_close();
    return OkNum(pH, 1.0f);
}

// ---------------------------------------------------------------- registration
static void RegisterFn(const char* name, const char* params, FunctionFunctor fn)
{
    if (!g_bakMap) return;
    SUserFunctionDesc d;
    d.sGlobalName     = "bakMap";
    d.sFunctionName   = name;
    d.sFunctionParams = params;
    d.pFunctor        = fn;
    g_bakMap->AddFunction(d);
}

// PR-10 (2026-12-10): the init verdict goes to become_a_knight.log (the public build too), only when it CHANGES
// (not per call: TryInit runs on every KCSE message and every ~half second until the global is published).
// `why` is the trigger and is not part of the compared state.
static void LogInitState(const char* why, const char* state)
{
    static char last[300];
    char line[400];
    if (strcmp(last, state) == 0) return;
    strncpy(last, state, sizeof(last) - 1);
    last[sizeof(last) - 1] = 0;
    _snprintf(line, sizeof(line), "[bakMap] init (%s): %s", why, state);
    line[sizeof(line) - 1] = 0;
    bak_log_line(line);
}

// the one reason Publish() can return without a global, once per change
static void LogPublishStop(const char* what)
{
    static char last[160];
    char line[240];
    if (strcmp(last, what) == 0) return;
    strncpy(last, what, sizeof(last) - 1);
    last[sizeof(last) - 1] = 0;
    _snprintf(line, sizeof(line), "[bakMap] publish: %s - the Lua global bakMap is NOT published", what);
    line[sizeof(line) - 1] = 0;
    bak_log_line(line);
}

static void Publish()
{
    if (g_bakMap) return;                       // already published
    g_ss = (IScriptSystem*)bak_core_script_system();
    if (!g_ss) { LogPublishStop("IScriptSystem is null (the engine scan found no script system)"); return; }
    g_bakMap = g_ss->CreateTable(0, 0);
    if (!g_bakMap) { LogPublishStop("IScriptSystem::CreateTable returned null"); return; }

    RegisterFn("status",  "",                     functor(&LuaStatus));
    RegisterFn("hide",    "sMesh,fX,fY,fZ",       functor(&LuaHide));
    RegisterFn("restore", "sMesh,fX,fY,fZ",       functor(&LuaRestore));
    RegisterFn("probe",   "fX,fY,fZ,fRadius",     functor(&LuaProbe));
    RegisterFn("job",     "sLine",                functor(&LuaJob));
    RegisterFn("hidden",  "",                     functor(&LuaHidden));
    RegisterFn("hideAt",  "fX,fY,fZ[,fPad]",      functor(&LuaHideAt));
    RegisterFn("listAt",  "fX,fY,fZ[,fPad]",      functor(&LuaListAt));
    RegisterFn("restoreAll", "",                  functor(&LuaRestoreAll));
    RegisterFn("setPlayer", "fX,fY,fZ[,fYaw]",   functor(&LuaSetPlayer));
    RegisterFn("nextCommand", "",                   functor(&LuaNextCommand));
    RegisterFn("setAim",    "fX,fY,fZ[,sHitName]", functor(&LuaSetAim));
    RegisterFn("setStageText", "sJson",            functor(&LuaSetStageText));
    RegisterFn("hiddenJson", "",                   functor(&LuaHiddenJson));
    RegisterFn("lastListing", "",                  functor(&LuaLastListing));
    RegisterFn("meshCount", "",                   functor(&LuaMeshCount));
    RegisterFn("meshAt", "iIndex",                functor(&LuaMeshAt));
    RegisterFn("hiddenReset", "",                  functor(&LuaHiddenReset));
    RegisterFn("saveStages", "sText",             functor(&LuaSaveStages));
    RegisterFn("loadStages", "",                  functor(&LuaLoadStages));
    RegisterFn("setEditMode", "nOn",               functor(&LuaSetEditMode));
    RegisterFn("editMode", "",                     functor(&LuaGetEditMode));
    RegisterFn("setMode", "nMode",                  functor(&LuaSetMode));
    RegisterFn("mode", "",                          functor(&LuaGetMode));
    RegisterFn("setGhostBox", "fCx,fCy,fCz,fSx,fSy,fSz", functor(&LuaSetGhostBox));
    RegisterFn("clearGhostBox", "",                functor(&LuaClearGhostBox));
    RegisterFn("setTargetBox", "fCx,fCy,fCz,fSx,fSy,fSz", functor(&LuaSetTargetBox));
    RegisterFn("clearTargetBox", "",               functor(&LuaClearTargetBox));
    RegisterFn("keysProbe", "[fSeconds]",         functor(&LuaKeysProbe));
    RegisterFn("poll", "",                        functor(&LuaPoll));
    RegisterFn("setNpcRoster", "sText",           functor(&LuaSetNpcRoster));
    RegisterFn("setNpcSchedule", "sText",         functor(&LuaSetNpcSchedule));
    RegisterFn("setNpcText", "iSlot,sText",       functor(&LuaSetNpcText));
    RegisterFn("setNpcBox", "fCx,fCy,fCz,fSx,fSy,fSz", functor(&LuaSetNpcBox));
    RegisterFn("clearNpcBox", "",                 functor(&LuaClearNpcBox));
    RegisterFn("setNpcMarks", "sSpec",            functor(&LuaSetNpcMarks));
    RegisterFn("rayPick", "fOx,fOy,fOz,fDx,fDy,fDz[,fMax]", functor(&LuaRayPick));
    RegisterFn("saveNpcs", "sText",               functor(&LuaSaveNpcs));
    RegisterFn("loadNpcs", "",                    functor(&LuaLoadNpcs));
    RegisterFn("saveCasts", "sText",              functor(&LuaSaveCasts));
    RegisterFn("loadCasts", "",                   functor(&LuaLoadCasts));
    RegisterFn("setDevMode", "nOn",               functor(&LuaSetDevMode));
    RegisterFn("devMode", "",                     functor(&LuaGetDevMode));
    RegisterFn("openPalette", "",                 functor(&LuaOpenPalette));
    RegisterFn("closePalette", "",                functor(&LuaClosePalette));
    RegisterFn("openNpcPalette", "",              functor(&LuaOpenNpcPalette));
    RegisterFn("closeNpcPalette", "",             functor(&LuaCloseNpcPalette));
    RegisterFn("log", "sLine",                    functor(&LuaLog));
    RegisterFn("logPath", "",                     functor(&LuaLogPath));

    g_ss->SetGlobalAny("bakMap", ScriptAnyValue(g_bakMap));
}

// ------------------------------------------------------------------ lifecycle
// Init is retried until it succeeds: PreDataLoaded fires while some gEnv members
// may still be unset, so a one-shot attempt is not reliable. A KCSE per-frame
// task keeps retrying (throttled) until the engine resolves and the Lua API is
// published, then goes quiet.
static bool g_published = false;
static bool g_taskQueued = false;
static int  g_ticks = 0;

static void TryInit(const char* why)
{
    __try {
        int resolved = bak_core_resolve();
        int console  = bak_core_ensure_console();
        if (!g_published) {
            g_bakMap = nullptr;         // republish from scratch
            Publish();
            g_published = (g_bakMap != nullptr);
        }
        static bool overlayCmd = false;
        if (!overlayCmd && console) {
            overlayCmd = true;
            bak_core_add_command("bak_devmode", (void*)CmdDevMode,
                                 "BAK: toggle or set devmode (1/0) for authoring tools");
            bak_core_add_command("bak_palette", (void*)CmdPalette,
                                 "bakMap: show the floating editor window");
            bak_core_add_command("bak_overlay", (void*)CmdOverlay,
                                 "bakMap: editor window via bak_palette (numpad keys act in edit mode)");
            bak_core_add_command("bak_npc", (void*)CmdNpcPalette,
                                 "bakNPC: show the NPC Director and Schedule Editor window");
            bak_core_add_command("bak_npc_palette", (void*)CmdNpcPalette,
                                 "bakNPC: show the NPC Director and Schedule Editor window");
            // Palettes remain closed at boot; unlocked only after 'bak_devmode'
        }
        void* scriptSys = bak_core_script_system();
        void* eng3d     = bak_core_3d_engine();
        bak_core_note("plugin[%s]: resolve=%d console=%d published=%d script=%p 3d=%p",
                      why, resolved, console, g_published ? 1 : 0, scriptSys, eng3d);
        char state[200];
        _snprintf(state, sizeof(state), "resolve=%d console=%d script=%s 3d=%s published=%d",
                  resolved, console, scriptSys ? "found" : "MISSING", eng3d ? "found" : "MISSING", g_published ? 1 : 0);
        state[sizeof(state) - 1] = 0;
        LogInitState(why, state);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        bak_core_note("plugin[%s]: SEH exception during init (offsets stale?)", why);
        LogInitState(why, "SEH exception during init (offsets stale? a hook on the engine?)");
    }
}

static void bak_tick_thrown(const char* which)
{
    static int counts[8] = { 0 };
    static const char* names[8] = { "poll", "ncmd", "draw", 0, 0, 0, 0, 0 };
    for (int i = 0; i < 3; i++) {
        if (names[i] && strcmp(names[i], which) == 0 && counts[i] < 3) {
            counts[i]++;
            bak_core_note("task: %s threw (x%d) — later calls still run", which, counts[i]);
        }
    }
}

// SEH-guarded frame work. Kept separate from Tick because std::function
// (AddTask's argument) requires C++ unwinding, which forbids __try in the same
// function (MSVC C2712).
static void TickWorkGuarded()
{
    if (!g_published) return;
    if (!g_devMode) return;      // 0 CPU overhead when authoring tools are locked
    __try { bak_core_input_poll(); } __except (EXCEPTION_EXECUTE_HANDLER) { bak_tick_thrown("poll"); }
    __try { bak_core_run_ncmds(); } __except (EXCEPTION_EXECUTE_HANDLER) { bak_tick_thrown("ncmd"); }
    __try { bak_core_draw_preview(); } __except (EXCEPTION_EXECUTE_HANDLER) { bak_tick_thrown("draw"); }
}

// Ctrl+Shift+F12 toggles DevMode (opens/closes Map Editor + NPC Director) without the
// console. Polled every frame BEFORE the devmode gate; edge-triggered; only while a
// window of this (game) process is in the foreground, so typing elsewhere never fires it.
static void DevModeHotkey()
{
    if (!kUi) return;            // public build: no editor hotkey at all
    static bool wasDown = false;
    bool down = (GetAsyncKeyState(VK_F12) & 0x8000) && (GetAsyncKeyState(VK_CONTROL) & 0x8000)
             && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    if (down && !wasDown) {
        DWORD pid = 0;
        HWND fg = GetForegroundWindow();
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) {
            bak_core_note("hotkey: Ctrl+Shift+F12 -> toggle devmode");
            CmdDevMode(nullptr);
        }
    }
    wasDown = down;
}

static void Tick()
{
    g_ticks++;
    // is this task per-frame or one-shot? KCSE's docs claim permanent; prove it.
    if ((g_ticks % 300) == 0)
        bak_core_note("task: tick %d (editMode=%d published=%d)", g_ticks,
                      bak_core_edit_mode(), g_published ? 1 : 0);
    if (!g_published && (g_ticks % 30) == 1)   // ~every half second while unready
        TryInit("tick");
    // editor: numpad edges + in-world preview boxes (engine debug-draw).
    // Cheap when edit mode is off (input poll only); drawing is skipped entirely.
    if (g_ticks == 1)
        bak_core_note("task: first tick (published=%d editMode=%d)", g_published ? 1 : 0,
                      bak_core_edit_mode());
    DevModeHotkey();
    bak_log_tick();              // the mod log copies new kcd.log lines (build, mods, save loads, errors), twice a second
    TickWorkGuarded();
    // KCSE AddTask is ONE-SHOT for us (measured: "first tick" logged, nothing
    // after, while MCM's own plugin re-arms its task the same way) — so re-queue
    // ourselves every invocation to get a per-frame driver.
    if (auto* tasks = KCSE::GetTaskInterface()) tasks->AddTask(&Tick);
}

// ------------------------------------------------------------------ KCSE entry
KCSE_PLUGIN_INFO("bakMap", "Become a Knight", 1);

KCSE_PLUGIN_LOAD(kcse)
{
    // Note: empty compatibleGameVersions[] + no signature claim => loaded for any
    // game build. The engine offsets are validated at resolve time (gEnv member
    // scan against known vtable RVAs), so a future game update degrades to
    // "no-op" rather than a crash.
    KCSE::IMessagingInterface* msg = kcse->GetMessagingInterface();
    if (!msg) return false;

    msg->RegisterListener([](KCSE::Message* m) {
        switch (m->type) {
        case KCSE::IMessagingInterface::kMessage_PreDataLoaded:
            // every KCSE plugin is loaded now: the mod log's header ran while bakMap loaded, before the
            // frameworks in folders sorting after become_a_knight (soundframework) - confirm their state (PR-19)
            bak_log_recheck();
            // game data loads after this: publish now, and keep retrying per frame
            TryInit("predata");
            if (!g_taskQueued) {
                auto* tasks = KCSE::GetTaskInterface();
                bak_core_note("task: queueing driver (interface=%p)", (void*)tasks);
                if (tasks) {
                    g_taskQueued = true;
                    tasks->AddTask(&Tick);
                }
            }
            break;
        case KCSE::IMessagingInterface::kMessage_DataLoaded:
            TryInit("dataloaded");
            break;
        case KCSE::IMessagingInterface::kMessage_LoadGame:
        case KCSE::IMessagingInterface::kMessage_NewGame:
            // a level (re)load recreates the render nodes our hidden registry
            // points at, and may hand out a fresh Lua state: republish + retry.
            g_published = false;
            TryInit(m->type == KCSE::IMessagingInterface::kMessage_LoadGame ? "loadgame" : "newgame");
            break;
        default:
            break;
        }
    });
    return true;
}