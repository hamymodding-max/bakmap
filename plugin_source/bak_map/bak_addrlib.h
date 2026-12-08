// bak_addrlib.h - the engine addresses of the running game, from KCSE's own address library.
// PR-6 (2026-12-08): the plugin had 14 addresses of the Steam WHGame.dll baked in. GOG and Epic ship different
// binaries (GOG gEnv 0x4917800, Steam 0x492d800), so on those stores it never found the engine and never published
// the Lua global bakMap. Every KCSE install carries <game>\KCSE\addresslib\kcd_addresslib_<store>_<build>.bin
// (KCSE itself refuses to start without it); each file maps one abstract id to this store's offset. The plugin now
// names ids, never addresses. Lookup failures are never fatal (libKCD2's REL::ID kills the process instead).
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// ids of the KCSE address library (release_1_5-15693: Steam offset in the comment)
#define BAK_ID_GENV            1181143u   // SSystemGlobalEnvironment gEnv  0x492d800 (libKCD2 SSystemGlobalEnvironment.h)
#define BAK_ID_VT_I3DENGINE     591016u   // C3DEngine vtable               0x40205e8
#define BAK_ID_VT_IRENDERNODE   591001u   // CBrush vtable                  0x401fe70 (libKCD2 VTABLE_CBrush)
#define BAK_ID_VT_IENTITYSYSTEM 599322u   //                                0x4077048
#define BAK_ID_VT_IENTITY       599006u   //                                0x4072c78
#define BAK_ID_VT_ICONSOLE      532812u   //                                0x3dcf850
#define BAK_ID_VT_ISYSTEM       531788u   //                                0x3dc2858
#define BAK_ID_VT_ISCRIPTSYSTEM 484106u   //                                0x3b8c610
#define BAK_ID_VT_IPHYSWORLD    600095u   //                                0x407fc80
#define BAK_ID_VT_IRENDERER     536496u   // CD3D9Renderer vtable           0x3dfc008
#define BAK_ID_VT_IAUXGEOM      489632u   //                                0x3be6808
#define BAK_ID_VT_CTIMER        462240u   //                                0x3a6ccd0
#define BAK_ID_VT_CLOG          476185u   //                                0x3b27c30
#define BAK_ID_VT_CDXINPUT      599598u   //                                0x4078f18

enum { BAK_STORE_UNKNOWN = 0, BAK_STORE_STEAM = 1, BAK_STORE_GOG = 2, BAK_STORE_EPIC = 3 };  // = the file's dist field

// once per process: store from WHGame.dll's .rdata, build from <game>\whdlversions.json (else system.cfg), then the
// table file. 1 = loaded. Later calls return the first result. bak_addr_status() says what happened (for the log).
int         bak_addr_load(uintptr_t whgame_base);
uint32_t    bak_addr_rva(uint32_t id);   // this store's offset of id; 0 = no table or id absent
const char* bak_addr_status(void);

// the steps, separately (tools/bak_map/test_bak_addrlib.c)
int    bak_addr_store_in(const char* bytes, size_t n);                        // BAK_STORE_*
int    bak_addr_build_key(const char* json, size_t n, char* out, size_t cap); // "release_1_5-15693"; 1 = found
int    bak_addr_sys_version(const char* cfg, size_t n, char* out, size_t cap);// system.cfg wh_sys_version; 1 = found
int    bak_addr_parse(const unsigned char* buf, size_t n, int expect_store);   // 1 = table taken (replaces the last)
const char* bak_addr_store_name(int store);                                   // "steam" / "gog" / "epic" / "unknown"

#ifdef __cplusplus
}
#endif
