// bak_log.cpp: the mod's own log file <game folder>\become_a_knight.log (see the header of bak_log.cpp)
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int         bak_log_line(const char* s);   // one mod line (opens the file on first use); 1 = written
void        bak_log_tick(void);            // per frame: copies new kcd.log lines (throttled to 2 a second)
const char* bak_log_path(void);            // the file's full path ("" before the first line)
void        bak_log_close(void);           // at unload: the last kcd.log lines, a closing line
void        bak_log_recheck(void);         // once at PreDataLoaded: Sound/Animation Framework state with every plugin loaded
void        bak_log_set_cap(long long cap, long long headKeep, long long tailKeep); // the size cap (tests; default 20/2/10 MB)
#ifdef __cplusplus
}
#endif
