// Plugin-facing API of the bak_map core (bak_map.c).
// Consumed by kcse_plugin.cpp; C linkage so the KCSE plugin (C++) can call it.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Resolve the engine entry points lazily (gEnv member scan). 1 = ok.
// Safe to call repeatedly; cheap after the first success.
int  bak_core_resolve(void);

// Engine singletons (NULL until the engine has finished init).
void *bak_core_script_system(void);   // IScriptSystem*
void *bak_core_3d_engine(void);       // I3DEngine*

// Geometry primitives. hide -> 1 hidden, 0 no node matched, -1 unresolved.
int  bak_core_hide(const char *mesh, float x, float y, float z);
int  bak_core_restore(const char *mesh, float x, float y, float z);

// Probe a box: returns the node count and writes the full listing to the
// result file (same format as the `probe` job line).
unsigned bak_core_probe(float x, float y, float z, float radius);

// Run one job line (probe/remove/restore); result goes to the result file.
void bak_core_runjob(const char *line);

int  bak_core_hidden_count(void);     // nodes hidden this session
int  bak_core_ensure_console(void);   // register console commands (1 = ready)
void bak_palette_start(void);            // spawn the floating tool window (own thread)
void bak_palette_close(void);
void bak_browser_close(void);
void bak_usable_browser_close(void);
void bak_npc_palette_start(void);        // spawn the NPC Director window (own thread)
void bak_npc_palette_close(void);

// mesh catalogue access for mod Lua (defined in palette.c; dllexport there)
int  bak_core_mesh_count(void);
const char *bak_core_mesh_at(int index);   // "" when out of range

// stage file persistence (defined in palette.c; dllexport there)
void bak_core_hidden_reset(void);                  // clear hidden records (world unchanged)
int  bak_core_save_stages(const char *text);       // write the stage file
const char *bak_core_load_stages(void);            // read it once, cached
void bak_core_stages_reload(void);                 // drop the cache (file changed)
int  bak_core_save_npcs(const char *text);         // write the NPC roster file
const char *bak_core_load_npcs(void);              // read the NPC roster file
int  bak_core_save_casts(const char *text);        // write bak_casts.txt (casts: people + hubs + triggers)
const char *bak_core_load_casts(void);             // read bak_casts.txt
int  bak_core_enqueue_ncmd(const char *line);   // palette -> game thread
void bak_core_run_ncmds(void);                  // drained by the plugin task

// Sweep primitives: level geometry at a spot is a composite (wall pieces +
// designer blocking brushes + wall walk), so authoring needs "everything here".
// Ground-like / merged nodes are excluded by name and can never be hidden.
int  bak_core_hide_at(float x, float y, float z, float pad);   // -> count hidden
int  bak_core_list_at(float x, float y, float z, float pad);   // -> count, dry run
int  bak_core_restore_all(void);      // undo everything hidden this session

// last listing (listAt/hideAt) as newline-separated "name|cx cy cz" rows, for the UI
const char *bak_core_last_listing(void);

// player state pushed from mod Lua (the UI's "at my position" tools)
void  bak_core_set_player(float x, float y, float z, float yaw);
const float *bak_core_get_player(int *valid);

// register a console command (handler: void (*)(IConsoleCmdArgs*))
int  bak_core_add_command(const char *name, void *fn, const char *desc);

// ---- editor plumbing (ReShade add-on <-> game-thread Lua) ----
// The add-on enqueues command lines; mod Lua drains them on the game thread.
int         bak_core_enqueue_cmd(const char *line);       // 1 = queued
const char *bak_core_dequeue_cmd(void);                   // NULL when empty
// aim (crosshair ray hit) pushed from Lua for the editor UI
void  bak_core_set_aim(float x, float y, float z, int valid, const char *hitname);
const float *bak_core_get_aim(int *valid, const char **hitname);
// stage text handed from Lua so the add-on can write the file (Lua has no io)
void        bak_core_set_stage_text(const char *text);
const char *bak_core_get_stage_text(void);
const char *bak_core_hidden_json(void);      // this session's hidden records as JSON

// ---- editor mode: keys + in-world preview ----
void bak_core_set_edit_mode(int on);
int  bak_core_edit_mode(void);
void bak_core_set_mode(int m);        // 0 = place, 1 = delete (Lua is authoritative)
int  bak_core_get_mode(void);
void bak_core_set_ghost_box(float cx, float cy, float cz, float sx, float sy, float sz, int valid);
void bak_core_set_target_box(float mnx, float mny, float mnz, float mxx, float mxy, float mxz, int valid);
void bak_core_set_target_box_center(float cx, float cy, float cz, float sx, float sy, float sz, int valid);
void bak_core_draw_preview(void);            // per frame, while edit mode is on
void bak_core_input_poll(void);              // per frame: numpad edges -> command queue
void bak_core_keys_probe(int seconds);       // log every key code pressed (measure the keyboard)

// Write a diagnostic line to the result file (out-of-process verification).
void bak_core_note(const char *fmt, ...);

// ---- bakNPC Director plumbing (Lua <-> Win32 Palette) ----
void        bak_core_set_npc_roster(const char *text);
const char *bak_core_get_npc_roster(int *rev);
void        bak_core_set_npc_schedule(const char *text);
const char *bak_core_get_npc_schedule(int *rev);
// generic text channels for the NPC Director window (slot 0..NPC_TEXT_SLOTS-1)
#define NPC_TEXT_SLOTS 32
void        bak_core_set_npc_text(int slot, const char *text);
const char *bak_core_get_npc_text(int slot, int *rev);
// tool-window status bar (slot 22, Lua-built, 1-3 lines; line 3 = ARMED, drawn red) + DevMode mirror
const char *bak_core_status_text(int *rev);
void        bak_core_set_dev_flag(int on);
int         bak_core_dev_flag(void);
// blue focus box drawn whenever devmode is on (NPC Director: furniture under crosshair)
void        bak_core_set_npc_box_center(float cx, float cy, float cz, float sx, float sy, float sz, int valid);
// NPC Director world markers: "cx cy cz sx sy sz r g b;..." (up to 96 boxes, DevMode); "" clears
void        bak_core_set_npc_marks(const char *spec);
// ray pick: level nodes along a ray (map editor delete / eyedropper), one row per node
const char *bak_core_ray_pick(float ox, float oy, float oz, float dx, float dy, float dz, float maxd);

#ifdef __cplusplus
}
#endif