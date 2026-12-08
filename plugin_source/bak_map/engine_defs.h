// ============================================================================
// engine_defs.h — verified constants for the bak_map.dll port.
// Source: the resolve table
// (retail Steam WHGame.dll sha bdf8f9e4, game 1.5.6).
// ============================================================================
#pragma once
#include <windows.h>
#include <stdint.h>
#include "bak_addrlib.h"   // PR-6: every engine address comes from KCSE's address library (any store)

// ---- WHGame.dll statics / functions ----------------------------------------
#define BAKMAP_GENV_RVA bak_addr_rva(BAK_ID_GENV)   // static SSystemGlobalEnvironment (Steam 15693: 0x492d800)
#define BAKMAP_GENV_SIZE 0x440u      // measured: memset 0x440 in CSystem ctor (FUN_180a52d9c)

// Member offsets are NOT hardcoded: the DLL scans the LIVE gEnv struct at
// injection and identifies members by their vtable pointers (verified RVAs
// from resolve_steam.json, runtime-adjusted by the module base). This is
// immune to the WH-specific struct layout (measured: pSystem-like at +0xC0/
// +0xC8, +0x78 frame-profile, +0xF8 name-table — NOT CryEngine-stock order).
// The engine assigns the interface members (3DEngine/Console/EntitySystem/
// ScriptSystem) during subsystem init, AFTER the CSystem ctor's initial six;
// the scan finds them wherever they landed. See re/RE_NOTES.md.

// ---- vtable slots (validated from resolve_steam.json) ----------------------
#define BAKMAP_VT_I3DENGINE_GETOBJECTSINBOX      243u
#define BAKMAP_VT_IRENDERNODE_GETNAME              9u
#define BAKMAP_VT_IRENDERNODE_GETBBOX              4u
#define BAKMAP_VT_IRENDERNODE_GETRENDERNODETYPE    7u
#define BAKMAP_VT_IRENDERNODE_HIDE                68u
#define BAKMAP_VT_IENTITYSYSTEM_SPAWNENTITY       12u
#define BAKMAP_VT_IENTITY_SETPOSROTSCALE          45u
// IConsole::AddCommand, function-pointer variant. Verified against libKCD2's
// certified WHGame 1.5.6 vtable (Offsets/vtables/IConsole.h):
//   [32] AddCommand(const char* name, ConsoleCommandFunc func, int flags, const char* help)
//   [33] AddCommand(const char* name, const char* scriptFunc, ...) <- SCRIPT variant
// Slot 33 registers Lua-function commands; calling
// 33 with a native function pointer silently does not register anything.
#define BAKMAP_VT_ICONSOLE_ADDCOMMAND             32u

// physics + node-physics slots (certified: libKCD2 IRenderNode.h, resolve table)
#define BAKMAP_VT_IRENDERNODE_GETPHYSICS          30u
#define BAKMAP_VT_IRENDERNODE_SETPHYSICS          31u
#define BAKMAP_VT_IRENDERNODE_PHYSICALIZE         33u
#define BAKMAP_VT_IPHYSICALWORLD_DESTROYPE        19u
#define BAKMAP_VT_IPHYSICALWORLD_GETENTITIESINBOX 34u
#define BAKMAP_VT_IPHYSICALWORLD            bak_addr_rva(BAK_ID_VT_IPHYSWORLD)

// renderer debug-draw (certified in the resolve table)
#define BAKMAP_VT_IRENDERER                 bak_addr_rva(BAK_ID_VT_IRENDERER)
#define BAKMAP_VT_IRENDERER_GETAUXGEOM      199u
#define BAKMAP_VT_IRAUXGEOM_SETRENDERFLAGS  1u
#define BAKMAP_VT_IRAUXGEOM_DRAWLINES       8u
#define BAKMAP_AUXGEOM_FULLY3D              0x10u

// engine instance vtable bases: this store's RVA by address-library id (the Steam 15693 values are in bak_addrlib.h)
#define BAKMAP_VT_I3DENGINE           bak_addr_rva(BAK_ID_VT_I3DENGINE)
#define BAKMAP_VT_IRENDERNODE         bak_addr_rva(BAK_ID_VT_IRENDERNODE)
#define BAKMAP_VT_IENTITYSYSTEM       bak_addr_rva(BAK_ID_VT_IENTITYSYSTEM)
#define BAKMAP_VT_IENTITY             bak_addr_rva(BAK_ID_VT_IENTITY)
#define BAKMAP_VT_ICONSOLE            bak_addr_rva(BAK_ID_VT_ICONSOLE)
#define BAKMAP_VT_ISYSTEM             bak_addr_rva(BAK_ID_VT_ISYSTEM)
#define BAKMAP_VT_ISCRIPTSYSTEM       bak_addr_rva(BAK_ID_VT_ISCRIPTSYSTEM)

// ---- CONFIRMED member offsets (live process, 2026-10-17 23:05) -------------
// Measured by the DLL's runtime scan (deref-once against known vtable RVAs);
// every tagged vtable matched the table's RVA exactly, so these ARE the
// build's interface slots. Kept as documentation + fallback hints; the DLL
// still self-calibrates (no hardcoded use).
//   +0x008 I3DEngine       +0x028 IScriptSystem   +0x040 CDXInput (IInput)
//   +0x080 CTimer          +0x0A0 IEntitySystem   +0x0A8 IConsole
//   +0x0C0/+0xC8 CSystem/ISystem (same object)    +0x0E0 CLog
//   +0x108 CD3D9Renderer   (data members: +0x238 int, +0x260 ints,
//   +0x268 "C:\windows..." path buffer, +0x368/0x370/0x3D0 ints)
#define BAKMAP_OFF_I3DENGINE      0x008u
#define BAKMAP_OFF_ISCRIPTSYSTEM  0x028u
#define BAKMAP_OFF_IINPUT         0x040u
#define BAKMAP_OFF_ITIMER         0x080u
#define BAKMAP_OFF_IENTITYSYSTEM  0x0A0u
#define BAKMAP_OFF_ICONSOLE       0x0A8u
#define BAKMAP_OFF_ISYSTEM        0x0C0u
#define BAKMAP_OFF_ILOG           0x0E0u
#define BAKMAP_OFF_IRENDERER      0x108u

// crash-proof read of an object's first word (its vtable pointer)
static inline void *SafeReadFirstWord(void *p)
{
    uintptr_t u = (uintptr_t)p;
    if (u < 0x10000000000ull || u > 0x00007FFFFFFFFFFFull || (u & 7)) return NULL;
    void *v = NULL;
    __try { v = *(void **)p; }
    __except (EXCEPTION_EXECUTE_HANDLER) { v = NULL; }
    return v;
}

// scan the live gEnv struct for a member whose OBJECT's vtable == base+rva
static inline void *GEnvFindMember(char *gEnv, size_t size, uintptr_t whBase, uintptr_t vtableRva)
{
    uintptr_t want = whBase + vtableRva;
    if (!vtableRva) return NULL;            // id absent from the address library: nothing can match
    for (size_t off = 0; off + 8 <= size; off += 8) {
        void *obj = *(void **)(gEnv + off);
        if (!obj) continue;
        if ((uintptr_t)SafeReadFirstWord(obj) == want) {
            return obj;
        }
    }
    return NULL;
}

// resolve vtable[slot] from an object instance
static inline void *ResolveVtableSlot(void *instance, unsigned slot)
{
    if (!instance) return NULL;
    void **vtbl = *(void ***)instance;
    if (!vtbl) return NULL;
    return vtbl[slot];
}