// bak_log.cpp - the mod's own log file (the author, 2026-11-30: "write our own log file so its not the main kcd log and easy
// for users to share and easy for us to see with all relevant information").
//
//   <game folder>\become_a_knight.log        this session (the previous one is moved to become_a_knight_prev.log)
//
// What goes in (the author's choices):
//   * a header: start time, mod version (Mods\become_a_knight\mod.manifest), the game folder, and the requirements -
//     KCSE, the Address Library, Sound Framework and Animation Framework (which build is loaded);
//   * every mod line: the Lua bootstrap routes each System.LogAlways("[BAK...") here (bakMap.log) instead of kcd.log;
//   * from kcd.log (tailed while the game runs): the game build, the installed mods, every "Loading saved game" line
//     (save file + game version), and every engine / Lua error. Repeats of one error are counted, not copied each time.
//
// Every line is written and flushed at once: after a crash the file holds everything up to it.
//
// Size cap (the author, 2026-12-01: a 26 MB log is too big to send): at 20 MB the file is cut to its first 2 MB (header,
// session start, first save load) + a marker line with the total cut so far + the newest 10 MB, then grows again.

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <share.h>
#include <string>
#include <unordered_map>

#include "bak_log.h"

static CRITICAL_SECTION g_cs;
static bool  g_csInit = false;
static FILE* g_f = nullptr;
static bool  g_tried = false;
static char  g_root[MAX_PATH] = "";
static char  g_path[MAX_PATH] = "";
static char  g_kcd[MAX_PATH] = "";
static long long g_kcdOff = 0;
static ULONGLONG g_lastTail = 0;
static std::unordered_map<std::string, int> g_seen;
static long long g_cap = 20LL << 20, g_headKeep = 2LL << 20, g_tailKeep = 10LL << 20;
static long long g_headLen = 0;           // bytes of the kept start (the marker line follows it), 0 = not cut yet
static long long g_cutTotal = 0;

static void Lock()   { if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = true; } EnterCriticalSection(&g_cs); }
static void Unlock() { LeaveCriticalSection(&g_cs); }

static void StripLast(char* p)            // "a\b\c" -> "a\b"
{
    char* s = strrchr(p, '\\');
    if (s) *s = 0;
}

static bool FileExists(const char* p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool DirExists(const char* p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// the game folder: KingdomCome.exe is <root>\Bin\Win64...\KingdomCome.exe; kcd.log lies in <root>
static void FindRoot()
{
    char exe[MAX_PATH];
    if (GetModuleFileNameA(nullptr, exe, MAX_PATH)) {
        strcpy(g_root, exe);
        StripLast(g_root);                // Win64MasterMasterSteamPGO
        StripLast(g_root);                // Bin
        StripLast(g_root);                // the game folder
        char k[MAX_PATH];
        _snprintf(k, sizeof(k), "%s\\kcd.log", g_root);
        if (FileExists(k)) return;
    }
    GetCurrentDirectoryA(MAX_PATH, g_root);
}

static void Stamp(char* buf, size_t n)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    _snprintf(buf, n, "%02d:%02d:%02d.%03d", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    buf[n - 1] = 0;
}

static void Raw(const char* s)
{
    if (!g_f) return;
    fputs(s, g_f);
    fputs("\r\n", g_f);
}

static void Line(const char* tag, const char* s)
{
    if (!g_f) return;
    char ts[32];
    Stamp(ts, sizeof(ts));
    fprintf(g_f, "[%s] %s%s\r\n", ts, tag, s);
}

// <version>x</version> of Mods\become_a_knight\mod.manifest (this DLL is Mods\become_a_knight\KCSE\Plugins\bak_map_kcse.dll)
static void ModVersion(char* out, size_t n)
{
    _snprintf(out, n, "?");
    HMODULE me = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&ModVersion, &me)) return;
    char p[MAX_PATH];
    if (!GetModuleFileNameA(me, p, MAX_PATH)) return;
    StripLast(p); StripLast(p); StripLast(p);     // ...\become_a_knight
    strncat(p, "\\mod.manifest", MAX_PATH - strlen(p) - 1);
    FILE* f = fopen(p, "rb");
    if (!f) return;
    char buf[4096];
    size_t r = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[r] = 0;
    const char* a = strstr(buf, "<version>");
    if (!a) return;
    a += 9;
    const char* b = strstr(a, "</version>");
    if (!b || b - a >= (ptrdiff_t)n) return;
    memcpy(out, a, b - a);
    out[b - a] = 0;
}

// which build of a framework is loaded: the KCSE plugin DLL, the ASI build, or none
static const char* FrameworkState(const char* base)
{
    char dll[96], asi[96];
    _snprintf(dll, sizeof(dll), "%s.dll", base);
    _snprintf(asi, sizeof(asi), "%s.asi", base);
    bool d = GetModuleHandleA(dll) != nullptr, a = GetModuleHandleA(asi) != nullptr;
    if (d && a) return "BOTH the KCSE and the ASI build are loaded - remove the ASI build";
    if (d) return "loaded (KCSE build)";
    if (a) return "loaded (ASI build - the mod needs the KCSE build)";
    return "NOT loaded";
}

static int CountFiles(const char* dir)
{
    char pat[MAX_PATH];
    _snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int n = 0;
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) n++; } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}

static void FirstLine(const char* path, char* out, size_t n)
{
    _snprintf(out, n, "-");
    FILE* f = _fsopen(path, "rb", _SH_DENYNO);
    if (!f) return;
    if (fgets(out, (int)n, f)) {
        size_t l = strlen(out);
        while (l && (out[l - 1] == '\n' || out[l - 1] == '\r')) out[--l] = 0;
    }
    fclose(f);
}

static void Header()
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[1024], ver[64], kcse[256];
    Raw("================================================================================");
    Raw("Become a Knight - mod log (send this file with a bug report)");
    _snprintf(b, sizeof(b), "started     %04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); Raw(b);
    ModVersion(ver, sizeof(ver));
    _snprintf(b, sizeof(b), "mod version %s", ver); Raw(b);
    _snprintf(b, sizeof(b), "game folder %s", g_root); Raw(b);
    Raw("requirements:");
    char p[MAX_PATH];
    _snprintf(p, sizeof(p), "%s\\KCSE\\logs\\KCSE.log", g_root);
    FirstLine(p, kcse, sizeof(kcse));
    _snprintf(b, sizeof(b), "  KCSE                 loaded (this log is written by the mod's KCSE plugin); KCSE.log: %s", kcse); Raw(b);
    _snprintf(p, sizeof(p), "%s\\KCSE\\addresslib", g_root);
    int n = DirExists(p) ? CountFiles(p) : -1;
    // KCSE.log line 1 names the game build ("... | build release_1_5-15693 | ..."): the Address Library needs a file for it
    char build[64] = "";
    const char* bp = strstr(kcse, "| build ");
    if (bp) { sscanf(bp + 8, "%63s", build); }
    bool match = false;
    if (n > 0 && build[0]) {
        char pat[MAX_PATH];
        _snprintf(pat, sizeof(pat), "%s\\*%s*", p, build);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) { match = true; FindClose(h); }
    }
    if (n < 0) _snprintf(b, sizeof(b), "  Address Library      MISSING (no folder %s)", p);
    else if (build[0]) _snprintf(b, sizeof(b), "  Address Library      %d file(s) in KCSE\\addresslib - %s", n,
                                 match ? "one is for this game build" : "NONE for this game build (update the Address Library)");
    else _snprintf(b, sizeof(b), "  Address Library      %d file(s) in KCSE\\addresslib", n);
    Raw(b);
    _snprintf(b, sizeof(b), "  Sound Framework      %s", FrameworkState("KCD2_SoundFramework")); Raw(b);
    _snprintf(b, sizeof(b), "  Animation Framework  %s", FrameworkState("KCD2_AnimationFramework")); Raw(b);
    Raw("lines: [time] mod line  |  [time] [game] a line of kcd.log (build, mods, save loads, errors)");
    Raw("================================================================================");
}

static bool OpenLog()
{
    if (g_f) return true;
    if (g_tried) return false;
    g_tried = true;
    FindRoot();
    _snprintf(g_path, sizeof(g_path), "%s\\become_a_knight.log", g_root);
    _snprintf(g_kcd, sizeof(g_kcd), "%s\\kcd.log", g_root);
    char prev[MAX_PATH];
    _snprintf(prev, sizeof(prev), "%s\\become_a_knight_prev.log", g_root);
    if (FileExists(g_path)) MoveFileExA(g_path, prev, MOVEFILE_REPLACE_EXISTING);
    g_f = _fsopen(g_path, "wb", _SH_DENYWR);     // others may read it while the game runs
    if (!g_f) return false;
    atexit(bak_log_close);                       // the game closes: the last kcd.log lines and a closing line
    Header();
    fflush(g_f);
    return true;
}

// the file reached the cap: keep the start + a marker + the newest lines (see the top of this file)
static void Trim()
{
    if (!g_f) return;
    long long size = _ftelli64(g_f);
    if (size < g_cap) return;
    fclose(g_f);
    g_f = nullptr;
    std::string d;
    if (FILE* r = _fsopen(g_path, "rb", _SH_DENYNO)) {
        d.resize((size_t)size);
        d.resize(fread(&d[0], 1, d.size(), r));
        fclose(r);
    }
    size_t head = (size_t)g_headLen, markEnd = head;
    if (!g_headLen) {
        size_t nl = d.find('\n', (size_t)g_headKeep);
        head = markEnd = nl == std::string::npos ? d.size() : nl + 1;
    } else {
        size_t nl = d.find('\n', head);                 // the old marker line
        markEnd = nl == std::string::npos ? d.size() : nl + 1;
    }
    size_t tail = d.size() > (size_t)g_tailKeep ? d.size() - (size_t)g_tailKeep : 0;
    if (tail > markEnd) { size_t nl = d.find('\n', tail); tail = nl == std::string::npos ? d.size() : nl + 1; }
    if (tail < markEnd) tail = markEnd;
    g_cutTotal += (long long)(tail - markEnd);
    g_headLen = (long long)head;
    char mark[256];
    _snprintf(mark, sizeof(mark), "==== %.1f MB of older lines cut here (the log is capped at %lld MB: it keeps its start and the newest lines) ====\r\n",
              g_cutTotal / 1048576.0, g_cap >> 20);
    mark[sizeof(mark) - 1] = 0;
    if (FILE* w = _fsopen(g_path, "wb", _SH_DENYWR)) {
        fwrite(d.data(), 1, head, w);
        fputs(mark, w);
        fwrite(d.data() + tail, 1, d.size() - tail, w);
        fclose(w);
    }
    g_f = _fsopen(g_path, "ab", _SH_DENYWR);
}

// a kcd.log line we copy: the game build, the mod list, save loads, engine and Lua errors - never our own lines
static bool WantEngineLine(const char* s, bool& counted)
{
    counted = false;
    if (!strncmp(s, "[BAK", 4)) return false;
    if (!strncmp(s, "Log Started", 11) || !strncmp(s, "* description:", 14) || !strncmp(s, "* date/time:", 12)) return true;
    if (!strncmp(s, "[Mod] ", 6) || !strncmp(s, "* mod '", 7) || !strncmp(s, "Loading saved game", 18)) return true;
    if (!strncmp(s, "Loading last saved game", 23) || !strncmp(s, "Loading level", 13)) return true;
    if (strstr(s, "[Error]") || strstr(s, "Lua error") || strstr(s, "stack traceback") || strstr(s, "attempt to ")
        || (!strncmp(s, "[Warning]", 9) && (strstr(s, ".lua") || strstr(s, "Lua") || strstr(s, "script")))) {
        counted = true;
        return true;
    }
    return false;
}

static void CopyEngineLine(char* s)
{
    size_t l = strlen(s);
    while (l && (s[l - 1] == '\r' || s[l - 1] == '\n')) s[--l] = 0;
    if (!l) return;
    bool counted;
    if (!WantEngineLine(s, counted)) return;
    if (counted) {                        // one error 1615 times (another mod's tick) would bury the rest
        int c = ++g_seen[std::string(s)];
        if (c > 3 && c != 10 && c != 100 && c != 1000 && c % 10000 != 0) return;
        if (c > 3) {
            char tag[48];
            _snprintf(tag, sizeof(tag), "[game] (seen %d times) ", c);
            Line(tag, s);
            return;
        }
    }
    Line("[game] ", s);
}

static void TailKcd(bool force)
{
    ULONGLONG now = GetTickCount64();
    if (!force && now - g_lastTail < 500) return;
    g_lastTail = now;
    FILE* k = _fsopen(g_kcd, "rb", _SH_DENYNO);
    if (!k) return;
    _fseeki64(k, 0, SEEK_END);
    long long end = _ftelli64(k);
    if (end < g_kcdOff) g_kcdOff = 0;     // a new kcd.log
    if (end > g_kcdOff) {
        _fseeki64(k, g_kcdOff, SEEK_SET);
        static char line[8192];
        long long pos = g_kcdOff;
        while (fgets(line, sizeof(line), k)) {
            size_t l = strlen(line);
            if (l == 0 || line[l - 1] != '\n') break;  // a line the game is still writing: next time
            pos += (long long)l;
            CopyEngineLine(line);
        }
        g_kcdOff = pos;
        fflush(g_f);
    }
    fclose(k);
    Trim();
}

extern "C" int bak_log_line(const char* s)
{
    Lock();
    int ok = 0;
    if (OpenLog()) {
        TailKcd(false);
        Line("", s ? s : "");
        fflush(g_f);
        Trim();
        ok = 1;
    }
    Unlock();
    return ok;
}

extern "C" void bak_log_tick()
{
    if (!g_f) return;                     // opened by the first mod line (all KCSE plugins are loaded by then)
    Lock();
    TailKcd(false);
    Unlock();
}

extern "C" void bak_log_set_cap(long long cap, long long headKeep, long long tailKeep)
{
    Lock();
    g_cap = cap; g_headKeep = headKeep; g_tailKeep = tailKeep;
    Unlock();
}

extern "C" const char* bak_log_path()
{
    return g_path;
}

extern "C" void bak_log_close()
{
    if (!g_f) return;
    Lock();
    TailKcd(true);
    Raw("==== the game closed ====");
    fclose(g_f);
    g_f = nullptr;
    Unlock();
}
