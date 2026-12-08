// bak_addrlib.c - see bak_addrlib.h. File format (libKCD2 src/REL/IDDatabase.cpp, KCSE's own loader):
//   "KASL" | u32 format | u32 dist (1 steam, 2 gog, 3 epic) | u32 count | count x { u32 id, u32 offset }
// File name: <game>\KCSE\addresslib\kcd_addresslib_<steam|gog|epic>_<build>.bin, build = <Branch.Name>-<Assembly.Id>
// of <game>\whdlversions.json (e.g. release_1_5-15693), else system.cfg's wh_sys_version. Store = which platform SDK
// WHGame.dll names in its .rdata (steam_api64.dll / Galaxy64.dll / EOSSDK-Win64-Shipping.dll) - KCSE's own rules.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bak_addrlib.h"

typedef struct { uint32_t id, off; } map_t;
static map_t *g_map = NULL;
static uint32_t g_count = 0;
static int g_tried = 0, g_ok = 0;
static char g_status[512] = "address library: not loaded yet";

const char *bak_addr_store_name(int s)
{
    return s == BAK_STORE_STEAM ? "steam" : s == BAK_STORE_GOG ? "gog" : s == BAK_STORE_EPIC ? "epic" : "unknown";
}

static int has(const char *b, size_t n, const char *needle)
{
    size_t k = strlen(needle);
    if (n < k) return 0;
    for (size_t i = 0; i + k <= n; i++)
        if (b[i] == needle[0] && memcmp(b + i, needle, k) == 0) return 1;
    return 0;
}

int bak_addr_store_in(const char *b, size_t n)
{
    if (!b) return BAK_STORE_UNKNOWN;
    if (has(b, n, "steam_api64.dll")) return BAK_STORE_STEAM;
    if (has(b, n, "Galaxy64.dll")) return BAK_STORE_GOG;
    if (has(b, n, "EOSSDK-Win64-Shipping.dll")) return BAK_STORE_EPIC;
    return BAK_STORE_UNKNOWN;
}

// the quoted string / number value of `key` at or after `from` (a tiny scanner, as libKCD2's json_*_after)
static const char *find_from(const char *j, size_t n, const char *from, const char *key)
{
    const char *end = j + n;
    size_t fk = strlen(from), kk = strlen(key);
    const char *p = j;
    for (; p + fk <= end; p++) if (memcmp(p, from, fk) == 0) break;
    if (p + fk > end) return NULL;
    for (; p + kk <= end; p++) if (memcmp(p, key, kk) == 0) return p + kk;
    return NULL;
}

int bak_addr_build_key(const char *j, size_t n, char *out, size_t cap)
{
    if (!j || !out || cap < 2) return 0;
    out[0] = 0;
    const char *end = j + n;
    char branch[96] = "", id[32] = "";
    const char *p = find_from(j, n, "\"Branch\"", "\"Name\"");
    if (p) {
        while (p < end && *p != '"') p++;
        const char *q = p < end ? p + 1 : end;
        size_t k = 0;
        while (q < end && *q != '"' && k + 1 < sizeof(branch)) branch[k++] = *q++;
        branch[k] = 0;
        if (q >= end || *q != '"') branch[0] = 0;
    }
    p = find_from(j, n, "\"Assembly\"", "\"Id\"");
    if (p) {
        while (p < end && (*p == ':' || *p == ' ')) p++;
        size_t k = 0;
        while (p < end && *p >= '0' && *p <= '9' && k + 1 < sizeof(id)) id[k++] = *p++;
        id[k] = 0;
    }
    if (branch[0] && id[0]) snprintf(out, cap, "%s-%s", branch, id);
    else if (id[0]) snprintf(out, cap, "%s", id);
    else if (branch[0]) snprintf(out, cap, "%s", branch);
    return out[0] != 0;
}

int bak_addr_sys_version(const char *c, size_t n, char *out, size_t cap)
{
    if (!c || !out || cap < 2) return 0;
    out[0] = 0;
    const char *end = c + n, *p = c;
    size_t kk = strlen("wh_sys_version");
    for (; p + kk <= end; p++) if (memcmp(p, "wh_sys_version", kk) == 0) break;
    if (p + kk > end) return 0;
    while (p < end && *p != '"' && *p != '\n') p++;
    if (p >= end || *p != '"') return 0;
    p++;
    size_t k = 0;
    while (p < end && *p != '"' && *p != '\n' && k + 1 < cap) out[k++] = *p++;
    if (p >= end || *p != '"') { out[0] = 0; return 0; }
    out[k] = 0;
    return k > 0;
}

static int cmp_map(const void *a, const void *b)
{
    uint32_t x = ((const map_t *)a)->id, y = ((const map_t *)b)->id;
    return x < y ? -1 : x > y;
}

int bak_addr_parse(const unsigned char *buf, size_t n, int expect)
{
    if (!buf || n < 16 || memcmp(buf, "KASL", 4) != 0) return 0;
    uint32_t hdr[3];
    memcpy(hdr, buf + 4, sizeof(hdr));                  // format, dist, count
    uint32_t dist = hdr[1], count = hdr[2];
    if (count == 0 || (uint64_t)count * sizeof(map_t) > n - 16 || (int)dist != expect) return 0;
    map_t *m = (map_t *)malloc((size_t)count * sizeof(map_t));
    if (!m) return 0;
    memcpy(m, buf + 16, (size_t)count * sizeof(map_t));
    qsort(m, count, sizeof(map_t), cmp_map);
    free(g_map);
    g_map = m;
    g_count = count;
    return 1;
}

uint32_t bak_addr_rva(uint32_t id)
{
    size_t lo = 0, hi = g_count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (g_map[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return (lo < g_count && g_map[lo].id == id) ? g_map[lo].off : 0;
}

const char *bak_addr_status(void) { return g_status; }

static char *read_all(const char *path, size_t *n)
{
    *n = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *b = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long sz = ftell(f);
        if (sz > 0 && sz < (1L << 30) && fseek(f, 0, SEEK_SET) == 0 && (b = (char *)malloc((size_t)sz)) != NULL) {
            if (fread(b, 1, (size_t)sz, f) == (size_t)sz) *n = (size_t)sz;
            else { free(b); b = NULL; }
        }
    }
    fclose(f);
    return b;
}

// the WHGame.dll section that names the platform SDK
static int store_of_module(uintptr_t base)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) return BAK_STORE_UNKNOWN;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (strncmp((const char *)s[i].Name, ".rdata", 8) == 0)
            return bak_addr_store_in((const char *)(base + s[i].VirtualAddress), s[i].Misc.VirtualSize);
    return BAK_STORE_UNKNOWN;
}

int bak_addr_load(uintptr_t whgame_base)
{
    if (g_tried) return g_ok;
    g_tried = 1;
    int store = store_of_module(whgame_base);
    if (store == BAK_STORE_UNKNOWN) {
        snprintf(g_status, sizeof(g_status), "address library: FAILED - store not recognised in WHGame.dll (no Steam, GOG or Epic SDK name)");
        return 0;
    }
    // <game>\Bin\<config>\KingdomCome.exe -> <game>
    char root[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, root, MAX_PATH);
    if (!len || len >= MAX_PATH) {
        snprintf(g_status, sizeof(g_status), "address library: FAILED - game folder unknown (GetModuleFileName)");
        return 0;
    }
    root[len] = 0;
    for (int i = 0; i < 3; i++) { char *sl = strrchr(root, '\\'); if (sl) *sl = 0; }

    char path[MAX_PATH + 96], key[128] = "";
    size_t n = 0;
    snprintf(path, sizeof(path), "%s\\whdlversions.json", root);
    char *j = read_all(path, &n);
    if (j) { bak_addr_build_key(j, n, key, sizeof(key)); free(j); }
    if (!key[0]) {
        snprintf(path, sizeof(path), "%s\\system.cfg", root);
        char *c = read_all(path, &n);
        if (c) { bak_addr_sys_version(c, n, key, sizeof(key)); free(c); }
    }
    if (!key[0]) {
        snprintf(g_status, sizeof(g_status), "address library: FAILED - game build unknown (%s\\whdlversions.json, system.cfg)", root);
        return 0;
    }
    snprintf(path, sizeof(path), "%s\\KCSE\\addresslib\\kcd_addresslib_%s_%s.bin", root, bak_addr_store_name(store), key);
    char *b = read_all(path, &n);
    if (!b) {
        snprintf(g_status, sizeof(g_status), "address library: FAILED - %s not found (install the KCSE version for this game build)", path);
        return 0;
    }
    g_ok = bak_addr_parse((const unsigned char *)b, n, store);
    free(b);
    if (g_ok)
        snprintf(g_status, sizeof(g_status), "address library: %s %s, %u ids (%s)", bak_addr_store_name(store), key, g_count, path);
    else
        snprintf(g_status, sizeof(g_status), "address library: FAILED - %s is not a %s table (bad header, size or store)", path, bak_addr_store_name(store));
    return g_ok;
}
