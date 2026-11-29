// ============================================================================
// palette_npc.c - bakNPC: People & Hubs (Win32 tool window for the NPC Director)
//
// Non-activating, topmost window running beside KCD2 and the bakMap Map Editor.
// v2 layout (2026-10-19): three tabs instead of a wall of buttons.
//   AIMING AT  - live line: what the crosshair is on and what "Send" will do
//                (Lua also draws a blue box around that furniture in the world)
//   PEOPLE     - spawn talkable NPCs (engine spawn), roster with live "doing now",
//                Send / Follow / Stay / Live in hub / Remove
//   AIM ROW    - Next target / Lock target / Activity / Furniture on-off: fixes
//                exactly which object the crosshair means (ray-picked in Lua)
//   HUBS       - households/workplaces: an editable daily schedule (own time
//                slots), linked objects with a vanilla activity each, guard posts
//                placed exactly at the crosshair; people then live the hub's day
//   LIFE       - how a person spends his day (v14): Custom hub only / Vanilla day only /
//                Vanilla day + hub tasks, his 24 h day as a timeline, and the vanilla day
//                sources around you (villagers rated FULL DAY / SOME DAY / NO DAY) to copy
//   TESTS      - the vanilla-integration probes (docs/NPC_SYSTEM_SPEC.md sec. 5)
//   CASTS      - save people + their hubs per stage as a named cast (bak_casts.txt) that
//                appears in the game when its trigger fires (story flag / quest call)
//   EMOTE HERE - (HUBS tab, own window) pick an emote / work animation that plays anywhere,
//                then place it as a task at the crosshair or put it on the selected task
// All game logic lives in bak_npc.lua; this window only sends console-style
// commands and shows text that Lua pushes through bak_core_set_npc_text(slot).
// ============================================================================

#include <windows.h>
#include <windowsx.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bak_palette.h"
#include "bak_map_core.h"
#include "bak_theme.h"

// ---- text slots pushed by Lua (bakMap.setNpcText) ----
#define TXT_AIM     0
#define TXT_ROSTER  1
#define TXT_CARD    2
#define TXT_HUBS    3
#define TXT_LINKS   4
#define TXT_TESTS   5
#define TXT_TOAST   6
#define TXT_SLOTS   7
#define TXT_CASTS   8
#define TXT_CMEMB   9
#define TXT_CCARD   10
#define TXT_LIFE    11
#define TXT_DAY     12
#define TXT_SRC     13
#define TXT_LIFEID  14
#define TXT_PLAN    15   // STAGES tab: card
#define TXT_PROWS   16   // STAGES tab: stage -> link rows
#define TXT_PCHOICE 17   // STAGES tab: choices (vanilla day / hubs)
#define TXT_POVER   18   // STAGES tab: everyone's links
#define TXT_PTRACK  19   // STAGES tab: "map" / "quest"
#define TXT_LINKARM 20   // HUBS tab: prop link mode - "" = off, else the hub name it links into
#define TXT_ANIMST  21   // emote picker: "OK|<animation>" / "NO|<animation>" per line (tried in game)
// slot 22 = shared status bar (statusbar.c)
#define TXT_STAGES  23   // edit-stage picker: "hub|name|stage|mode" then "<E-><S->|stage|label" per committed stage
#define TXT_VALS    24   // "key|value" lines: the live value of every cycling button
#define TXT_WHERE   25   // PLACES / WHERE: one row per hub the selected person is in (row starts with the hub name, then " | ")
#define TXT_WHEREH  26   // PLACES / WHERE: header line (person, cast, trigger)
#define TXT_UNDO    27   // label of the Undo button
#define TXT_TASKCAP 28   // PLACES / TASKS: selected task - "cap|<text>" then "blk|<blockId>|<label>|<0/1>" per block of the hub ("" = no task)
// GUARD DUTY window (bak_duty.lua) - everything about the selected guard
#define IDC_GD_TITLE     721
#define IDC_GD_CLOSE     722
#define IDC_GD_INFO      723
#define IDC_GD_LBL_G     724
#define IDC_GD_GUARDS    725
#define IDC_GD_DAY       726
#define IDC_GD_NIGHT     727
#define IDC_GD_DESC      728
#define IDC_GD_HERE      729
#define IDC_GD_MYROUTE   730
#define IDC_GD_CLEAR     731
#define IDC_GD_LBL_T     732
#define IDC_GD_POINTS    733
#define IDC_GD_ADDT      734
#define IDC_GD_ACT       735
#define IDC_GD_DWM       736
#define IDC_GD_DWP       737
#define IDC_GD_UNDO      738
#define IDC_GD_RMODE     739
#define IDC_GD_LBL_R     740
#define IDC_GD_ROUTES    741
#define IDC_GD_COPY      742
#define IDC_GD_HELP      743
#define IDC_GD_FACE      744   // he faces where you look (his post / the picked stop)
#define TXT_DUTY    29   // GUARD DUTY window: "H|header", "G|n|row|sel", "P|i|row|sel", "R|i|row|sel", "T|i|row|sel"

// ---- control IDs ----
#define IDC_TITLE        301
#define IDC_OPEN_MAP     302
#define IDC_AIM          303
#define IDC_TOAST        304
#define IDC_TAB_PEOPLE   305
#define IDC_TAB_HUBS     306
#define IDC_TAB_TESTS    307
#define IDC_TAB_EDIT     308

// people
#define IDC_P_LBL_NEW    310
#define IDC_P_GUARD      311
#define IDC_P_ARTISAN    312
#define IDC_P_VILLAGER   313
#define IDC_P_NOBLE      314
#define IDC_P_BANDIT     315
#define IDC_P_ROSTER     316
#define IDC_P_CARD       317
#define IDC_P_SEND       318
#define IDC_P_FOLLOW     319
#define IDC_P_STAY       320
#define IDC_P_LIVE       321
#define IDC_P_REMOVE     322
#define IDC_P_HELP       323
#define IDC_P_BRING      324
#define IDC_P_REMOVEALL  325
#define IDC_P_COPY       326
// people: a child at the crosshair (bak_children.lua; plan 2026-11-18_092000) - an age picker and boy / girl
#define IDC_P_LBL_KID    400
#define IDC_P_KID_MINUS  401
#define IDC_P_KID_AGE    402
#define IDC_P_KID_PLUS   403
#define IDC_P_KID_BOY    404
#define IDC_P_KID_GIRL   405
#define KID_AGE_MIN      4
#define KID_AGE_MAX      17
static int g_kidAge = 8;

// hubs
#define IDC_H_NAME       330
#define IDC_H_CREATE     331
#define IDC_H_DELETE     332
#define IDC_H_LIST       333
#define IDC_H_LBL_LINKS  334
#define IDC_H_LINKS      335
#define IDC_H_LINK       336
#define IDC_H_SLOT       337
#define IDC_H_UNLINK     338
#define IDC_H_OWNER      339
#define IDC_H_PEOPLE     524
#define IDC_H_ADD        340
#define IDC_H_REMOVE     341
#define IDC_H_HELP       342
#define IDC_H_LBL_SLOTS  343
#define IDC_H_SLOTS      344
#define IDC_H_S_ADD      345
#define IDC_H_S_DEL      346
#define IDC_H_S_REN      347
#define IDC_H_S_FROMM    348
#define IDC_H_S_FROMP    349
#define IDC_H_S_TOM      365
#define IDC_H_S_TOP      366
#define IDC_H_POST       367
#define IDC_H_ACT        368
#define IDC_H_STAGE      369
#define IDC_H_PATROL     371
#define IDC_H_DWELLM     372
#define IDC_H_DWELLP     373
#define IDC_H_UP         374
#define IDC_H_DOWN       375
#define IDC_H_MODE       376
#define IDC_H_SIMPLE     377
#define IDC_H_SKIP       378
#define IDC_H_LBL_HUBS   379
#define IDC_H_EMOTE      500   // opens the EMOTE HERE picker window
#define IDC_H_DUTY       720   // opens the GUARD DUTY window (bak_duty.lua)
#define IDC_H_LINKPROP   501   // prop link mode on / off (bak_npc_linkprop)
#define IDC_H_ACTIV      745   // cycle the hub-task activity preset (eat / drink / dance ...), bak_npc_act_preset
#define IDC_H_ITEM       746   // cycle the item he holds for that task, bak_npc_task_item

// EMOTE HERE picker (its own topmost window, opened from HUBS)
#define IDC_EP_TITLE     510
#define IDC_EP_CLOSE     511
#define IDC_EP_INFO      512
#define IDC_EP_LBL       513
#define IDC_EP_SEARCH    514
#define IDC_EP_CAT       515
#define IDC_EP_LIST      516
#define IDC_EP_PICKED    517
#define IDC_EP_PLACE     518
#define IDC_EP_TASK      519
#define IDC_EP_PLAY      520
#define IDC_EP_STOP      521
#define IDC_EP_CLEAR     522
#define IDC_EP_HELP      523

// animations (ANIMS tab)
#define IDC_TAB_ANIMS    419
#define IDC_A_LBL        420
#define IDC_A_SEARCH     421
#define IDC_A_CAT        422
#define IDC_A_LIST       423
#define IDC_A_PLAY       424
#define IDC_A_STOP       425
#define IDC_A_TASK       426
#define IDC_A_CLEAR      427
#define IDC_A_HELP       428

// edit (NPC editor)
#define IDC_E_CARD       380
#define IDC_E_LBL_ROLE   381
#define IDC_E_R_GUARD    382
#define IDC_E_R_ARTISAN  383
#define IDC_E_R_VILLAGER 384
#define IDC_E_R_NOBLE    385
#define IDC_E_R_BANDIT   386
#define IDC_E_M_OUTFIT   387
#define IDC_E_M_WEAPON   388
#define IDC_E_SEARCH     389
#define IDC_E_LIST       390
#define IDC_E_APPLY      391
#define IDC_E_STRIP      392
#define IDC_E_IMMORTAL   393
#define IDC_E_HELP       394
#define IDC_E_NAME       395
#define IDC_E_SETNAME    396
#define IDC_E_CHAR       397
#define IDC_E_LBL_NAME   398

// casts (CASTS tab)
#define IDC_TAB_CASTS    440
#define IDC_C_NAME       441
#define IDC_C_NEW        442
#define IDC_C_DEL        443
#define IDC_C_LIST       444
#define IDC_C_CARD       445
#define IDC_C_TRIG       446
#define IDC_C_FIRE       447
#define IDC_C_RESET      448
#define IDC_C_LBL        449
#define IDC_C_MEMB       450
#define IDC_C_ADD        451
#define IDC_C_REMOVE     452
#define IDC_C_REPL       453
#define IDC_C_SAVE       454
#define IDC_C_HELP       455
#define IDC_C_UPDATE     456

// life (LIFE tab)
#define IDC_TAB_LIFE     460
#define IDC_L_CARD       461
#define IDC_L_LBL_MODE   462
#define IDC_L_M_HUB      463
#define IDC_L_M_VAN      464
#define IDC_L_M_MIX      465
#define IDC_L_HUBNEXT    466
#define IDC_L_JOIN       467
#define IDC_L_LEAVE      468
#define IDC_L_BACK       469
#define IDC_L_LBL_DAY    470
#define IDC_L_DAY        471
#define IDC_L_LBL_SRC    472
#define IDC_L_SCAN       473
#define IDC_L_AIMSRC     474
#define IDC_L_SRC        475
#define IDC_L_COPY       476
#define IDC_L_GIVE       477
#define IDC_L_HELP       478
#define IDC_L_BLKNEXT    747   // the hub block shown (by name, across all his hubs), bak_npc_life_blknext
#define IDC_L_BLKTOG     748   // he follows that block yes / no, bak_npc_life_blktog
#define IDC_L_BLKALL     749   // every block again, bak_npc_life_blkall

// stage plan (STAGES tab)
#define IDC_TAB_STAGES   480
#define IDC_S_CARD       481
#define IDC_S_TRACK      482
#define IDC_S_LBL_ROWS   483
#define IDC_S_ROWS       484
#define IDC_S_LBL_CH     485
#define IDC_S_CHOICES    486
#define IDC_S_LINK       487
#define IDC_S_NEXT       488
#define IDC_S_UNLINK     489
#define IDC_S_TAKE       490
#define IDC_S_CLEAR      491
#define IDC_S_LBL_ALL    492
#define IDC_S_ALL        493
#define IDC_S_HELP       494

// aim row (all tabs)
#define IDC_AIM_NEXT     360
#define IDC_AIM_LOCK     361
#define IDC_AIM_ACT      362
#define IDC_AIM_FURN     363

// tests
#define IDC_T_FURN       350
#define IDC_T_CLONE      351
#define IDC_T_USE        352
#define IDC_T_HUB        353
#define IDC_T_VH         354
#define IDC_T_PH         355
#define IDC_T_VAR        356
#define IDC_T_CLEAR      357
#define IDC_T_LIST       358
#define IDC_T_HELP       359
#define IDC_T_NSCAN      430
#define IDC_T_NCOPY      431
#define IDC_T_NGIVE      432
#define IDC_T_NLINKS     433

// workspaces + sub-pages (phase 3)
#define IDC_WS_PERSON    600
#define IDC_WS_PLACES    601
#define IDC_WS_STORY     602
#define IDC_WS_TOOLS     603
#define IDC_SUB0         610
#define IDC_SUB1         611
#define IDC_SUB2         612
#define IDC_SUB3         613
// edit-stage picker + hub binding (PLACES / HUBS)
#define IDC_PS_LBL       620
#define IDC_PS_LIST      621
#define IDC_PS_PREVIEW   622
#define IDC_PS_BACK      623
#define IDC_PS_BIND      624
#define IDC_PS_UNBIND    625
#define IDC_PL_CURHUB    626
#define IDC_H_BLOCKNAME  627   // block rename box (own box; the hub name box is IDC_H_NAME)
// TOOLS
#define IDC_T_LBL_STORY  630
#define IDC_T_SETSTORY   631
#define IDC_T_SM_AUTO    632
#define IDC_T_SM_ON      633
#define IDC_T_SM_OFF     634
#define IDC_T_SM_APPLY   635
#define IDC_T_RSAVE      636
#define IDC_T_RLOAD      637
#define IDC_T_CRELOAD    638   // reload casts from bak_casts.txt
// phase 4+5: bulk hub-chain actions, "Where is he?", undo
#define IDC_H_CADD       650   // add the selected person to this hub + every later hub of its chain
#define IDC_H_CREM       651
#define IDC_H_CTASK      652   // copy his own tasks of this hub to the later hubs of the chain
#define IDC_H_MARK       653   // mark the selected block as source
#define IDC_H_PASTE      654   // paste the marked block's tasks into the selected hub
#define IDC_H_HMARK      658   // mark the selected HUB as source (whole-hub copy)
#define IDC_H_HPASTE     659   // paste the marked hub (blocks + tasks + people) into the selected hub
#define IDC_W_HDR        655
#define IDC_W_LIST       656
#define IDC_UNDO         657
// capacity + multi-block tasks (PLACES / TASKS)
#define IDC_H_CAPM       660   // places at once - 1
#define IDC_H_CAPP       661   // places at once + 1
#define IDC_H_CAPA       662   // places at once: back to automatic
#define IDC_H_CAPL       663   // text: "2 places (auto), 1 using"
#define IDC_H_LBL_BLK    664   // caption of the block toggles
#define IDC_H_BLK0       670   // block toggle buttons 670..681 (one per block of the hub, gold = the task is in that block)
#define NBLK             12
// visual pass: filter boxes + captions added to the big lists (new ids only)
#define IDC_F_ROSTER     700
#define IDC_F_HUBS       701
#define IDC_F_TASKS      702
#define IDC_F_CASTS      703
#define IDC_F_MEMB       704
#define IDC_F_WHERE      705
#define IDC_F_PROWS      706
#define IDC_F_PALL       707
#define IDC_F_STAGES     708
#define IDC_P_LBL_ROSTER 710
#define IDC_C_LBL_LIST   711
#define IDC_W_LBL        712
#define IDC_T_LBL_PROBES 713
#define IDC_T_LBL_SAVE   714

#define NPC_PALETTE_TIMER 2
#define NPC_MIN_H 600       // minimum window height (unscaled px, + status bar): every fixed row fits, lists at their minimum

// ---- state ----
static HINSTANCE g_hi = NULL;
static HWND      g_wnd = NULL;
static HFONT     g_font = NULL;
static HFONT     g_fontBold = NULL;
static HFONT     g_fontTitle = NULL;
static HBRUSH    g_bg = NULL;
static HBRUSH    g_fg_btn = NULL;
static HBRUSH    g_aimBrush = NULL;
static float     g_sc = 1.0f;
static int       g_dpi = 96;
static int       g_ws = 0;           // workspace: 0 PERSON, 1 PLACES, 2 STORY, 3 TOOLS (sub-page per workspace: g_sub)
static HWND      g_typing = NULL;    // edit control that has the keyboard right now (window is non-activating otherwise)
static HWND      g_prevFg = NULL;    // the game window, given the keyboard back when typing ends
static char      g_toasts[3][200];   // toast history, newest first
static int       g_toast_n = 0;
static HWND      g_emote = NULL;     // the EMOTE HERE picker window (NULL until first opened)
#define S(v)     ((int)((v) * g_sc + 0.5f))

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static HWND Scaled(HWND c)
{
    if (c && g_font) SendMessageA(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

// every button is owner-drawn in the shared dark/gold style (bak_theme.h); danger = red border
static HWND BtnX(HWND p, const char* text, int id, int danger)
{
    HWND b = Scaled(CreateWindowA("BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_CLIPSIBLINGS, 0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
    bt_btn_attach(b, danger);
    return b;
}
static HWND Btn(HWND p, const char* text, int id) { return BtnX(p, text, id, 0); }
static HWND BtnD(HWND p, const char* text, int id) { return BtnX(p, text, id, 1); }

static HWND Lbl(HWND p, const char* text, int id)
{
    return Scaled(CreateWindowA("STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | WS_CLIPSIBLINGS, 0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
}
// section caption: dim UPPERCASE text + thin line (owner-drawn)
static HWND Cap(HWND p, const char* text, int id)
{
    return Scaled(CreateWindowA("STATIC", text, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | WS_CLIPSIBLINGS, 0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
}
// read-only multi-line panel (person / cast / plan cards): wraps, scrolls when it overflows
static HWND Card(HWND p, const char* text, int id)
{
    HWND c = Scaled(CreateWindowA("EDIT", text, WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_CLIPSIBLINGS,
                                  0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
    bt_dark(c, 0);
    return c;
}
static HWND Edt(HWND p, const char* text, int id)
{
    HWND c = Scaled(CreateWindowA("EDIT", text, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_CLIPSIBLINGS,
                                  0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
    bt_dark(c, 1);
    return c;
}

static HWND List(HWND p, int id)
{
    HWND c = Scaled(CreateWindowA("LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                  LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | WS_CLIPSIBLINGS, 0, 0, 0, 0, p, (HMENU)(INT_PTR)id, g_hi, NULL));
    bt_dark(c, 0);
    return c;
}

// the lists that have a filter box above them (visual pass): list id <-> filter edit <-> caption
enum { FL_ROSTER, FL_HUBS, FL_TASKS, FL_CASTS, FL_MEMB, FL_WHERE, FL_PROWS, FL_PALL, FL_STAGES, FL_N };
static BtFlt     g_flt[FL_N];
static const int FL_LIST[FL_N] = { IDC_P_ROSTER, IDC_H_LIST, IDC_H_LINKS, IDC_C_LIST, IDC_C_MEMB, IDC_W_LIST, IDC_S_ROWS, IDC_S_ALL, IDC_PS_LIST };
static const int FL_EDIT[FL_N] = { IDC_F_ROSTER, IDC_F_HUBS, IDC_F_TASKS, IDC_F_CASTS, IDC_F_MEMB, IDC_F_WHERE, IDC_F_PROWS, IDC_F_PALL, IDC_F_STAGES };
static const int FL_CAP[FL_N]  = { IDC_P_LBL_ROSTER, IDC_H_LBL_HUBS, IDC_H_LBL_LINKS, IDC_C_LBL_LIST, IDC_C_LBL, IDC_W_LBL, IDC_S_LBL_ROWS, IDC_S_LBL_ALL, IDC_PS_LBL };
static int FlOfList(int id) { for (int i = 0; i < FL_N; i++) if (FL_LIST[i] == id) return i; return -1; }
static int FlOfEdit(int id) { for (int i = 0; i < FL_N; i++) if (FL_EDIT[i] == id) return i; return -1; }

static void PutCmd(const char* line) { bak_enq(line); }

static void PutCmdF(const char* fmt, ...)
{
    char line[512];
    va_list ap; va_start(ap, fmt);
    _vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    line[sizeof(line) - 1] = 0;
    bak_enq(line);
}

#define GAP   S(6)       // the one spacing unit
#define BH    S(26)      // the one button height
#define CAPR  S(22)      // caption row (the filter box lives in it)
#define FLTW  S(150)

static int g_dry = 0;    // layout dry run: measure only, do not move anything

static void Place(HWND h, int id, int x, int y, int w, int hh)
{
    if (g_dry) return;
    HWND c = GetDlgItem(h, id);
    if (c) bt_move(c, x, y, w, hh);
}

// lay out n buttons evenly across one row
static void Row(HWND h, const int* ids, int n, int x, int y, int W, int hh)
{
    int gap = GAP;
    int bw = (W - gap * (n - 1)) / n;
    for (int i = 0; i < n; i++) Place(h, ids[i], x + (bw + gap) * i, y, bw, hh);
}

// caption row, with its filter box on the right when it has one (flt != 0); returns the row height
static int CapRow(HWND h, int cap, int flt, int x, int y, int w)
{
    if (g_dry) return CAPR + S(2);
    HWND c = GetDlgItem(h, cap);
    if (c) { SetPropA(c, "bt_fw", (HANDLE)(INT_PTR)(flt ? FLTW : 0)); InvalidateRect(c, NULL, FALSE); }
    Place(h, cap, x, y, flt ? w - FLTW - GAP : w, CAPR - S(2));      // the caption never overlaps its filter box
    if (flt) Place(h, flt, x + w - FLTW, y - 1, FLTW, CAPR);
    return CAPR + S(2);
}

// exact height of a wrapped text control at width w (help lines never clip, whatever the window width)
static int TextH(HWND h, int id, int w)
{
    HWND c = GetDlgItem(h, id);
    char buf[2048] = { 0 };
    if (!c) return 0;
    GetWindowTextA(c, buf, sizeof(buf) - 1);
    HDC dc = GetDC(c);
    HFONT old = (HFONT)SelectObject(dc, g_font);
    RECT r = { 0, 0, w, 0 };
    DrawTextA(dc, buf, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(c, dc);
    return (r.bottom - r.top) + S(4);
}

// read-only card: as tall as its text (min..max lines), scrolls beyond that; returns its height
static int PlaceCard(HWND h, int id, int x, int y, int w, int minL, int maxL)
{
    HWND c = GetDlgItem(h, id);
    if (!c) return 0;
    int lh = S(16);
    if (!g_dry) MoveWindow(c, x, y, w, lh * maxL + S(8), TRUE);       // wrap at the final width first
    int lines = (int)SendMessageA(c, EM_GETLINECOUNT, 0, 0);
    if (lines < minL) lines = minL;
    int over = lines > maxL;
    if (over) lines = maxL;
    int hh = lines * lh + S(10);
    if (!g_dry) { MoveWindow(c, x, y, w, hh, TRUE); ShowScrollBar(c, SB_VERT, over); }
    return hh;
}

// ---- Persistence: bak_npcs.txt ---------------------------------------------
static char g_npcs_path[MAX_PATH] = { 0 };
// 1 MiB / 4 MiB (2026-11-01: bak_casts.txt reached 263,916 bytes, the 256 KiB buffer cut it and the hubs vanished).
// A file that does not fit is refused for saving (g_npcs_cut / g_casts_cut), never written back cut.
static char g_npcs_text[1024 * 1024];
static int  g_npcs_cut = 0;

static const char *NpcRosterPath(void)
{
    if (g_npcs_path[0]) return g_npcs_path;
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&NpcRosterPath, &self);
    char dir[MAX_PATH] = { 0 };
    if (self) GetModuleFileNameA(self, dir, MAX_PATH);
    char* s = strrchr(dir, '\\');
    if (s) s[1] = 0;
    _snprintf(g_npcs_path, sizeof(g_npcs_path), "%s\\bak_npcs.txt", dir);
    return g_npcs_path;
}

__declspec(dllexport) int bak_core_save_npcs(const char *text)
{
#ifdef BAK_RUNTIME_ONLY
    // Public build: the shipped bak_npcs.txt is read-only content. Cast people and cast hubs are filtered out of
    // the roster before it is saved (bak.CastFilterRoster) and are rebuilt from bak_casts.txt + the game save, so
    // the roster file holds only authored hub tasks. Returns 0 = "not written".
    (void)text;
    return 0;
#endif
    if (!text || !text[0]) return 0;
    if (g_npcs_cut) { bak_core_note("save_npcs: REFUSED - the roster file was larger than the buffer on load"); return 0; }
    FILE* f = fopen(NpcRosterPath(), "w");
    if (!f) { bak_core_note("save_npcs: cannot write %s", NpcRosterPath()); return 0; }
    fputs(text, f);
    fclose(f);
    // write-through copies: workspace saved_rosters and mod plugins directory (derived from the DLL location)
    char p_ws[MAX_PATH], p_mod[MAX_PATH];
    bak_ws_path(p_ws, sizeof(p_ws), "saved_rosters\\bak_npcs.txt");
    bak_ws_path(p_mod, sizeof(p_mod), "mod\\KCSE\\Plugins\\bak_npcs.txt");
    FILE* f_ws = fopen(p_ws, "w");
    if (f_ws) { fputs(text, f_ws); fclose(f_ws); }
    FILE* f_mod = fopen(p_mod, "w");
    if (f_mod) { fputs(text, f_mod); fclose(f_mod); }

    strncpy(g_npcs_text, text, sizeof(g_npcs_text) - 1);
    g_npcs_text[sizeof(g_npcs_text) - 1] = 0;
    bak_core_note("npcs saved to %s (%d bytes)", NpcRosterPath(), (int)strlen(text));
    return 1;
}

__declspec(dllexport) const char *bak_core_load_npcs(void)
{
    g_npcs_text[0] = 0;
    FILE* f = fopen(NpcRosterPath(), "rb");
    if (!f) {
        char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "saved_rosters\\bak_npcs.txt");
        f = fopen(p, "rb");
    }
    if (!f) {
        char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "mod\\KCSE\\Plugins\\bak_npcs.txt");
        f = fopen(p, "rb");
    }
    if (!f) { bak_core_note("load_npcs: no file at %s", NpcRosterPath()); return g_npcs_text; }
    size_t n = fread(g_npcs_text, 1, sizeof(g_npcs_text) - 1, f);
    g_npcs_cut = (n == sizeof(g_npcs_text) - 1 && fgetc(f) != EOF);
    fclose(f);
    g_npcs_text[n] = 0;
    bak_core_note("load_npcs: %d bytes read%s", (int)n, g_npcs_cut ? " - FILE LARGER THAN THE BUFFER: saving is OFF" : "");
    return g_npcs_text;
}

// ---- Persistence: bak_casts.txt (casts = people + hubs + trigger, shipped with the mod) ----
static char g_casts_text[4 * 1024 * 1024];
static int  g_casts_cut = 0;

static void CastsPath(char* out, size_t n)
{
    strncpy(out, NpcRosterPath(), n - 1); out[n - 1] = 0;
    char* s = strrchr(out, '\\'); if (s) s[1] = 0;
    strncat(out, "bak_casts.txt", n - strlen(out) - 1);
}

__declspec(dllexport) int bak_core_save_casts(const char *text)
{
#ifdef BAK_RUNTIME_ONLY
    // Public build: the shipped bak_casts.txt is read-only content. The mod folder is shared by every save game, so
    // writing per-save cast state (e.g. the Workers hub cleared after the cleanup quest) would leak into other saves.
    // Returns 0 = "not written"; the Lua side (bak.CastSaveFile) skips the call in public.
    (void)text;
    return 0;
#endif
    if (!text || !text[0]) return 0;
    if (g_casts_cut) { bak_core_note("save_casts: REFUSED - the casts file was larger than the buffer on load"); return 0; }
    char path[MAX_PATH]; CastsPath(path, sizeof(path));
    FILE* f = fopen(path, "w");
    if (!f) { bak_core_note("save_casts: cannot write %s", path); return 0; }
    fputs(text, f); fclose(f);
    char p_ws[MAX_PATH], p_mod[MAX_PATH];
    bak_ws_path(p_ws, sizeof(p_ws), "saved_rosters\\bak_casts.txt");
    bak_ws_path(p_mod, sizeof(p_mod), "mod\\KCSE\\Plugins\\bak_casts.txt");
    FILE* f_ws = fopen(p_ws, "w");
    if (f_ws) { fputs(text, f_ws); fclose(f_ws); }
    FILE* f_mod = fopen(p_mod, "w");
    if (f_mod) { fputs(text, f_mod); fclose(f_mod); }
    bak_core_note("casts saved to %s (%d bytes)", path, (int)strlen(text));
    return 1;
}

__declspec(dllexport) const char *bak_core_load_casts(void)
{
    g_casts_text[0] = 0;
    char path[MAX_PATH]; CastsPath(path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if (!f) { char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "saved_rosters\\bak_casts.txt"); f = fopen(p, "rb"); }
    if (!f) { char p[MAX_PATH]; bak_ws_path(p, sizeof(p), "mod\\KCSE\\Plugins\\bak_casts.txt"); f = fopen(p, "rb"); }
    if (!f) { bak_core_note("load_casts: no file at %s", path); return g_casts_text; }
    size_t n = fread(g_casts_text, 1, sizeof(g_casts_text) - 1, f);
    g_casts_cut = (n == sizeof(g_casts_text) - 1 && fgetc(f) != EOF);
    fclose(f);
    g_casts_text[n] = 0;
    bak_core_note("load_casts: %d bytes read%s", (int)n, g_casts_cut ? " - FILE LARGER THAN THE BUFFER: saving is OFF" : "");
    return g_casts_text;
}

// ---- Typing: the window never takes the keyboard (the game keeps it) - except while an
// edit field is being typed into. Click a field = keyboard here; Enter / Esc / clicking
// anything else = keyboard back to the game.
static void TypingOff(HWND h)
{
    if (!g_typing) return;
    g_typing = NULL;
    LONG ex = GetWindowLongA(h, GWL_EXSTYLE);
    SetWindowLongA(h, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
    if (g_prevFg && IsWindow(g_prevFg)) SetForegroundWindow(g_prevFg);
    g_prevFg = NULL;
}

static void TypingOn(HWND h, HWND edit)
{
    if (g_typing == edit) return;
    // typing moves between the Director and the emote picker: hand the first window back first,
    // so the keyboard returns to the GAME (not to the other tool window) when typing ends
    if (g_typing && GetAncestor(g_typing, GA_ROOT) != h) TypingOff(GetAncestor(g_typing, GA_ROOT));
    HWND fg = GetForegroundWindow();
    if (fg && fg != h) g_prevFg = fg;
    LONG ex = GetWindowLongA(h, GWL_EXSTYLE);
    SetWindowLongA(h, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
    SetForegroundWindow(h);
    SetActiveWindow(h);
    SetFocus(edit);
    g_typing = edit;
}

static int IsEditCtl(HWND c)
{
    char cls[16] = { 0 };
    return c && GetClassNameA(c, cls, sizeof(cls)) && !lstrcmpiA(cls, "Edit") && !(GetWindowLongA(c, GWL_STYLE) & ES_READONLY);
}

static void CleanArg(char* s)
{
    for (char* q = s; *q; q++) if (*q == '|' || *q == '\'' || *q == '"' || *q == ';' || *q == '\r' || *q == '\n') *q = ' ';
}

// ---- Outfit / weapon presets for the EDIT tab (npc_presets.txt, tools/npc/gen_presets.py) ----
#define PRESET_MAX 4200
static char  g_pre_kind[PRESET_MAX];
static char  g_pre_guid[PRESET_MAX][40];
static char  g_pre_name[PRESET_MAX][80];
static int   g_pre_n = 0, g_pre_loaded = 0;
static int   g_edit_mode = 0;               // 0 outfits, 1 weapons
static int   g_pre_rows[600];                // listbox row -> preset index
static int   g_pre_rows_n = 0;

static void LoadPresets(void)
{
    if (g_pre_loaded) return;
    g_pre_loaded = 1;
    char path[MAX_PATH];
    const char* roster = NpcRosterPath();
    strncpy(path, roster, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
    char* s = strrchr(path, '\\'); if (s) s[1] = 0;
    strncat(path, "npc_presets.txt", sizeof(path) - strlen(path) - 1);
    FILE* f = fopen(path, "rb");
    if (!f) { bak_core_note("palette_npc: no %s", path); return; }
    char line[256];
    while (fgets(line, sizeof(line), f) && g_pre_n < PRESET_MAX) {
        char* a = strchr(line, '|'); if (!a) continue;
        char* b = strchr(a + 1, '|'); if (!b) continue;
        *a = 0; *b = 0;
        char* nm = b + 1;
        size_t n = strlen(nm);
        while (n && (nm[n - 1] == '\n' || nm[n - 1] == '\r')) nm[--n] = 0;
        g_pre_kind[g_pre_n] = line[0];
        strncpy(g_pre_guid[g_pre_n], a + 1, 39); g_pre_guid[g_pre_n][39] = 0;
        strncpy(g_pre_name[g_pre_n], nm, 79); g_pre_name[g_pre_n][79] = 0;
        g_pre_n++;
    }
    fclose(f);
    bak_core_note("palette_npc: %d outfit/weapon presets", g_pre_n);
}

static void FillPresetList(HWND h)
{
    LoadPresets();
    char q[96] = { 0 };
    GetWindowTextA(GetDlgItem(h, IDC_E_SEARCH), q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
    HWND lb = GetDlgItem(h, IDC_E_LIST);
    SendMessageA(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    g_pre_rows_n = 0;
    char want = g_edit_mode ? 'W' : 'C';
    for (int i = 0; i < g_pre_n && g_pre_rows_n < 600; i++) {
        if (g_pre_kind[i] != want) continue;
        if (q[0]) {
            char low[80]; int k = 0;
            for (; g_pre_name[i][k] && k < 79; k++) { char c = g_pre_name[i][k]; low[k] = (c >= 'A' && c <= 'Z') ? c + 32 : c; }
            low[k] = 0;
            if (!strstr(low, q)) continue;
        }
        g_pre_rows[g_pre_rows_n++] = i;
        SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)g_pre_name[i]);
    }
    if (g_pre_rows_n == 0) SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)(g_pre_n ? "(no match - try soldier, noble, bandit, guard, lipa, peasant, sword ...)" : "(npc_presets.txt missing - run tools/npc/gen_presets.py)"));
    SendMessageA(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
    SetWindowTextA(GetDlgItem(h, IDC_E_M_OUTFIT), g_edit_mode ? "Outfits" : "> Outfits <");
    SetWindowTextA(GetDlgItem(h, IDC_E_M_WEAPON), g_edit_mode ? "> Weapons <" : "Weapons");
    SetWindowTextA(GetDlgItem(h, IDC_E_APPLY), g_edit_mode ? "Give selected weapons" : "Wear selected outfit");
}

static void ApplyPreset(HWND h)
{
    int sel = (int)SendMessageA(GetDlgItem(h, IDC_E_LIST), LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_pre_rows_n) return;
    int i = g_pre_rows[sel];
    PutCmdF("%s %s %s", g_edit_mode ? "bak_npc_weapon" : "bak_npc_outfit", g_pre_guid[i], g_pre_name[i]);
}

// ---- Animation library for the ANIMS tab (npc_anims.txt, tools/npc/gen_npc_anims.py) ----
#define ANIM_MAX 700
static char  g_an_name[ANIM_MAX][64];
static char  g_an_cat[ANIM_MAX][32];
static char  g_an_label[ANIM_MAX][64];
static int   g_an_free[ANIM_MAX], g_an_obj[ANIM_MAX];
static char  g_an_body[ANIM_MAX][3];       // 7th field: "M" men only, "F" women only, "MF" both, "" unknown (old files)
static int   g_an_n = 0, g_an_loaded = 0;
static char  g_an_cats[40][32];
static int   g_an_ncat = 0;
static int   g_an_rows[ANIM_MAX];
static int   g_an_rows_n = 0;

static void LoadAnims(void)
{
    if (g_an_loaded) return;
    g_an_loaded = 1;
    char path[MAX_PATH];
    const char* roster = NpcRosterPath();
    strncpy(path, roster, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
    char* s = strrchr(path, '\\'); if (s) s[1] = 0;
    strncat(path, "npc_anims.txt", sizeof(path) - strlen(path) - 1);
    FILE* f = fopen(path, "rb");
    if (!f) { bak_core_note("palette_npc: no %s", path); return; }
    char line[400];
    while (fgets(line, sizeof(line), f) && g_an_n < ANIM_MAX) {
        if (line[0] != 'A' || line[1] != '|') continue;
        char* fld[8] = { 0 }; int nf = 0;
        char* p = line + 2;
        while (p && nf < 8) { fld[nf++] = p; char* bar = strchr(p, '|'); if (bar) { *bar = 0; p = bar + 1; } else p = NULL; }
        if (nf < 3) continue;
        for (int i = 0; i < nf; i++) { size_t n = strlen(fld[i]); while (n && (fld[i][n-1] == '\n' || fld[i][n-1] == '\r')) fld[i][--n] = 0; }
        strncpy(g_an_name[g_an_n], fld[0], 63); g_an_name[g_an_n][63] = 0;
        strncpy(g_an_cat[g_an_n], fld[1], 31); g_an_cat[g_an_n][31] = 0;
        strncpy(g_an_label[g_an_n], nf > 2 ? fld[2] : fld[0], 63); g_an_label[g_an_n][63] = 0;
        g_an_free[g_an_n] = nf > 3 ? atoi(fld[3]) : 0;
        g_an_obj[g_an_n] = nf > 4 ? atoi(fld[4]) : 0;
        g_an_body[g_an_n][0] = 0;
        if (nf > 6 && (!strcmp(fld[6], "M") || !strcmp(fld[6], "F") || !strcmp(fld[6], "MF"))) strcpy(g_an_body[g_an_n], fld[6]);
        int k = 0;
        while (k < g_an_ncat && strcmp(g_an_cats[k], g_an_cat[g_an_n])) k++;
        if (k == g_an_ncat && g_an_ncat < 40) { strcpy(g_an_cats[g_an_ncat], g_an_cat[g_an_n]); g_an_ncat++; }
        g_an_n++;
    }
    fclose(f);
    bak_core_note("palette_npc: %d animations in %d categories", g_an_n, g_an_ncat);
}

// plain-text body mark appended right after the label ("" for both bodies / unknown)
static const char* AnimBodyMark(int i)
{
    if (!strcmp(g_an_body[i], "M")) return "  [men only]";
    if (!strcmp(g_an_body[i], "F")) return "  [women only]";
    return "";
}

static void FillAnimCats(HWND h)
{
    LoadAnims();
    HWND lb = GetDlgItem(h, IDC_A_CAT);
    if (SendMessageA(lb, LB_GETCOUNT, 0, 0) > 0) return;
    char row[64];
    _snprintf(row, sizeof(row), "(all)  %d", g_an_n);
    SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)row);
    for (int i = 0; i < g_an_ncat; i++) {
        int n = 0;
        for (int k = 0; k < g_an_n; k++) if (!strcmp(g_an_cat[k], g_an_cats[i])) n++;
        _snprintf(row, sizeof(row), "%s  %d", g_an_cats[i], n);
        SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)row);
    }
    SendMessageA(lb, LB_SETCURSEL, 0, 0);
}

static void FillAnimList(HWND h)
{
    LoadAnims();
    char q[96] = { 0 };
    GetWindowTextA(GetDlgItem(h, IDC_A_SEARCH), q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
    int ci = (int)SendMessageA(GetDlgItem(h, IDC_A_CAT), LB_GETCURSEL, 0, 0);
    const char* cat = (ci >= 1 && ci - 1 < g_an_ncat) ? g_an_cats[ci - 1] : NULL;
    HWND lb = GetDlgItem(h, IDC_A_LIST);
    SendMessageA(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    g_an_rows_n = 0;
    for (int i = 0; i < g_an_n && g_an_rows_n < ANIM_MAX; i++) {
        if (cat && strcmp(g_an_cat[i], cat)) continue;
        if (q[0]) {
            char hay[200]; int k = 0;
            _snprintf(hay, sizeof(hay), "%s %s %s", g_an_label[i], g_an_name[i], g_an_cat[i]);
            for (; hay[k]; k++) if (hay[k] >= 'A' && hay[k] <= 'Z') hay[k] += 32;
            if (!strstr(hay, q)) continue;
        }
        char row[200];
        _snprintf(row, sizeof(row), "%s%s%s   [%s]", g_an_label[i], AnimBodyMark(i),
                  (g_an_free[i] == 0 && g_an_obj[i] > 0) ? "  (best at an object)" : "", g_an_cat[i]);
        g_an_rows[g_an_rows_n++] = i;
        SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)row);
    }
    if (!g_an_rows_n) SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)(g_an_n ? "(nothing matches - try guard, lean, sit, pray, cook, look, drink ...)" : "(npc_anims.txt missing - run tools/npc/gen_npc_anims.py)"));
    SendMessageA(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
}

static void AnimCmd(HWND h, const char* op)
{
    int sel = (int)SendMessageA(GetDlgItem(h, IDC_A_LIST), LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_an_rows_n) return;
    int i = g_an_rows[sel];
    PutCmdF("%s %s %s", op, g_an_name[i], g_an_label[i]);
}

// ---------------------------------------------------------------------------
// Workspaces & layout (tool UI rework phase 3): 4 workspace buttons, sub-pages inside
//   PERSON  = shared roster + card on top; sub-pages ORDERS / LOOK / LIFE
//   PLACES  = HUBS (edit-stage picker + hub list + hub stage binding) / TASKS (blocks + tasks) / ANIMS
//   STORY   = CASTS / STAGE PLANS (per-person stage links)
//   TOOLS   = tests, story-stage override, roster save/load
// ---------------------------------------------------------------------------
static const int PG_SHARED[] = { IDC_P_LBL_ROSTER, IDC_F_ROSTER, IDC_P_ROSTER, IDC_P_CARD };
static const int PG_ORDERS[] = { IDC_P_LBL_NEW, IDC_P_GUARD, IDC_P_ARTISAN, IDC_P_VILLAGER, IDC_P_NOBLE, IDC_P_BANDIT,
    IDC_P_COPY, IDC_P_LBL_KID, IDC_P_KID_MINUS, IDC_P_KID_AGE, IDC_P_KID_PLUS, IDC_P_KID_BOY, IDC_P_KID_GIRL, IDC_P_SEND, IDC_P_FOLLOW, IDC_P_STAY, IDC_P_LIVE, IDC_P_BRING, IDC_P_REMOVE, IDC_P_REMOVEALL, IDC_P_HELP };
static const int PG_LOOK[] = { IDC_E_LBL_NAME, IDC_E_NAME, IDC_E_SETNAME, IDC_E_CHAR, IDC_E_LBL_ROLE, IDC_E_R_GUARD,
    IDC_E_R_ARTISAN, IDC_E_R_VILLAGER, IDC_E_R_NOBLE, IDC_E_R_BANDIT, IDC_E_M_OUTFIT, IDC_E_M_WEAPON, IDC_E_SEARCH,
    IDC_E_LIST, IDC_E_APPLY, IDC_E_STRIP, IDC_E_IMMORTAL, IDC_E_HELP };
static const int PG_LIFE[] = { IDC_L_CARD, IDC_L_LBL_MODE, IDC_L_M_HUB, IDC_L_M_VAN, IDC_L_M_MIX, IDC_L_HUBNEXT,
    IDC_L_JOIN, IDC_L_LEAVE, IDC_L_BLKNEXT, IDC_L_BLKTOG, IDC_L_BLKALL, IDC_L_LBL_DAY, IDC_L_DAY, IDC_L_LBL_SRC, IDC_L_SCAN, IDC_L_AIMSRC, IDC_L_SRC, IDC_L_GIVE,
    IDC_L_HELP };
static const int PG_HUBS[] = { IDC_PS_LBL, IDC_PS_LIST, IDC_PS_PREVIEW, IDC_PS_BACK, IDC_H_STAGE, IDC_PS_BIND,
    IDC_PS_UNBIND, IDC_H_LBL_HUBS, IDC_H_LIST, IDC_H_NAME, IDC_H_CREATE, IDC_H_DELETE, IDC_H_ADD, IDC_H_REMOVE,
    IDC_H_CADD, IDC_H_CREM, IDC_H_CTASK, IDC_H_MARK, IDC_H_PASTE, IDC_H_HMARK, IDC_H_HPASTE, IDC_H_LINKPROP, IDC_F_HUBS, IDC_F_STAGES };
static const int PG_WHERE[] = { IDC_W_HDR, IDC_W_LBL, IDC_F_WHERE, IDC_W_LIST };
static const int PG_TASKS[] = { IDC_PL_CURHUB, IDC_H_LBL_SLOTS, IDC_H_SLOTS, IDC_H_BLOCKNAME, IDC_H_S_REN, IDC_H_S_ADD,
    IDC_H_S_DEL, IDC_H_S_FROMM, IDC_H_S_FROMP, IDC_H_S_TOM, IDC_H_S_TOP, IDC_H_MODE, IDC_H_LBL_LINKS, IDC_H_LINKS,
    IDC_H_LINK, IDC_H_POST, IDC_H_EMOTE, IDC_H_DUTY, IDC_H_UNLINK, IDC_H_UP, IDC_H_DOWN, IDC_H_DWELLM, IDC_H_DWELLP, IDC_H_SIMPLE,
    IDC_H_ACT, IDC_H_ACTIV, IDC_H_ITEM, IDC_H_SLOT, IDC_H_OWNER, IDC_H_PEOPLE, IDC_H_SKIP, IDC_H_HELP, IDC_F_TASKS,
    IDC_H_CAPM, IDC_H_CAPP, IDC_H_CAPA, IDC_H_CAPL, IDC_H_LBL_BLK,
    IDC_H_BLK0 + 0, IDC_H_BLK0 + 1, IDC_H_BLK0 + 2, IDC_H_BLK0 + 3, IDC_H_BLK0 + 4, IDC_H_BLK0 + 5,
    IDC_H_BLK0 + 6, IDC_H_BLK0 + 7, IDC_H_BLK0 + 8, IDC_H_BLK0 + 9, IDC_H_BLK0 + 10, IDC_H_BLK0 + 11 };
static const int PG_ANIMS[] = { IDC_A_LBL, IDC_A_SEARCH, IDC_A_CAT, IDC_A_LIST, IDC_A_PLAY, IDC_A_STOP, IDC_A_TASK,
    IDC_A_CLEAR, IDC_A_HELP };
static const int PG_CASTS[] = { IDC_C_NAME, IDC_C_NEW, IDC_C_DEL, IDC_C_LIST, IDC_C_CARD, IDC_C_TRIG, IDC_C_FIRE,
    IDC_C_RESET, IDC_C_LBL, IDC_C_MEMB, IDC_C_ADD, IDC_C_REMOVE, IDC_C_REPL, IDC_C_HELP, IDC_C_LBL_LIST, IDC_F_CASTS, IDC_F_MEMB };
static const int PG_PLANS[] = { IDC_S_CARD, IDC_S_TRACK, IDC_S_LBL_ROWS, IDC_S_ROWS, IDC_S_LBL_CH, IDC_S_CHOICES,
    IDC_S_LINK, IDC_S_NEXT, IDC_S_UNLINK, IDC_S_TAKE, IDC_S_CLEAR, IDC_S_LBL_ALL, IDC_S_ALL, IDC_S_HELP, IDC_F_PROWS, IDC_F_PALL };
static const int PG_TOOLS[] = { IDC_T_FURN, IDC_T_CLONE, IDC_T_HUB, IDC_T_CLEAR, IDC_T_VH, IDC_T_PH, IDC_T_VAR,
    IDC_T_NSCAN, IDC_T_NLINKS, IDC_T_LBL_STORY, IDC_T_SETSTORY, IDC_T_SM_AUTO, IDC_T_SM_ON, IDC_T_SM_OFF,
    IDC_T_SM_APPLY, IDC_T_RSAVE, IDC_T_RLOAD, IDC_T_CRELOAD, IDC_T_HELP, IDC_T_LIST, IDC_T_LBL_PROBES, IDC_T_LBL_SAVE };
// controls that no longer have a place (duplicates of another button, see inventory section 6) - never shown
static const int PG_GONE[] = { IDC_E_CARD, IDC_L_BACK, IDC_L_COPY, IDC_T_USE, IDC_T_NCOPY, IDC_T_NGIVE };

typedef struct { const int* ids; int n; } PageDef;
#define PAGE(a) { a, (int)(sizeof(a) / sizeof((a)[0])) }
static const PageDef PAGES[] = { PAGE(PG_ORDERS), PAGE(PG_LOOK), PAGE(PG_LIFE), PAGE(PG_HUBS), PAGE(PG_TASKS),
    PAGE(PG_ANIMS), PAGE(PG_CASTS), PAGE(PG_PLANS), PAGE(PG_TOOLS), PAGE(PG_WHERE) };
#define NPAGES 10

static int IsCardCtl(HWND c)
{
    int id = c ? GetDlgCtrlID(c) : 0;
    return id == IDC_P_CARD || id == IDC_L_CARD || id == IDC_C_CARD || id == IDC_S_CARD || id == IDC_W_HDR;
}
static int IsHelpCtl(int id)
{
    return id == IDC_P_HELP || id == IDC_E_HELP || id == IDC_H_HELP || id == IDC_A_HELP || id == IDC_C_HELP ||
           id == IDC_L_HELP || id == IDC_S_HELP || id == IDC_T_HELP || id == IDC_EP_HELP;
}

static const char* WS_NAME[4] = { "PERSON", "PLACES", "STORY", "TOOLS" };
static const int   WS_IDS[4]  = { IDC_WS_PERSON, IDC_WS_PLACES, IDC_WS_STORY, IDC_WS_TOOLS };
static const char* SUB_NAME[4][4] = { { "ORDERS", "LOOK", "LIFE", NULL }, { "HUBS", "TASKS", "ANIMS", "WHERE?" },
                                      { "CASTS", "STAGE PLANS", NULL, NULL }, { NULL, NULL, NULL, NULL } };
static int g_sub[4] = { 0, 0, 0, 0 };
#define PAGE_WHERE 9

static int SubCount(int ws)
{
    int n = 0;
    while (n < 4 && SUB_NAME[ws][n]) n++;
    return n;
}

static int CurPage(void)
{
    if (g_ws == 0) return g_sub[0];
    if (g_ws == 1) return g_sub[1] == 3 ? PAGE_WHERE : 3 + g_sub[1];
    if (g_ws == 2) return 6 + g_sub[2];
    return 8;
}

static void ShowGroup(HWND h, const int* ids, int n, int show)
{
    for (int i = 0; i < n; i++) {
        HWND c = GetDlgItem(h, ids[i]);
        if (c) ShowWindow(c, show ? SW_SHOW : SW_HIDE);
    }
}

static void LayoutNpcPalette(HWND h);

// show the active workspace/sub-page, hide everything else, refresh the labels, lay out
static void ApplyView(HWND h)
{
    int cur = CurPage();
    for (int p = 0; p < NPAGES; p++) ShowGroup(h, PAGES[p].ids, PAGES[p].n, p == cur);
    ShowGroup(h, PG_SHARED, COUNT(PG_SHARED), g_ws == 0);
    ShowGroup(h, PG_GONE, COUNT(PG_GONE), 0);
    for (int i = 0; i < 4; i++) bt_btn_active(GetDlgItem(h, WS_IDS[i]), i == g_ws);
    int ns = SubCount(g_ws);
    for (int i = 0; i < 4; i++) {
        HWND b = GetDlgItem(h, IDC_SUB0 + i);
        if (!b) continue;
        if (i < ns) {
            SetWindowTextA(b, SUB_NAME[g_ws][i]);
            bt_btn_active(b, i == g_sub[g_ws]);
            ShowWindow(b, SW_SHOW);
        } else ShowWindow(b, SW_HIDE);
    }
    if (cur == 1) FillPresetList(h);
    if (cur == 5) { FillAnimCats(h); FillAnimList(h); }
    LayoutNpcPalette(h);
}

static int LayoutBody(HWND h, int ex, int dry);
// a page that needs more height than the window has (lists at their minimum) grows the window instead of clipping
static void GrowToPage(HWND h)
{
    if (!GetDlgItem(h, IDC_P_ROSTER)) return;
    RECT wr, cr; GetWindowRect(h, &wr); GetClientRect(h, &cr);
    int need = LayoutBody(h, 0, 1);
    if (cr.bottom < need) {
        SetWindowPos(h, NULL, 0, 0, wr.right - wr.left, (wr.bottom - wr.top) + (need - cr.bottom), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
static void SetWs(HWND h, int ws) { g_ws = ws; ApplyView(h); GrowToPage(h); }
static void SetSub(HWND h, int sub) { g_sub[g_ws] = sub; ApplyView(h); GrowToPage(h); }

// the three LIFE buttons: the person's current life is marked (Lua pushes its id: hub / vanilla / mixed)
static void MarkLife(HWND h, const char* id)
{
    SetWindowTextA(GetDlgItem(h, IDC_L_M_HUB), !strcmp(id, "hub")     ? "> Custom hub only <"     : "Custom hub only");
    SetWindowTextA(GetDlgItem(h, IDC_L_M_VAN), !strcmp(id, "vanilla") ? "> Vanilla day only <"    : "Vanilla day only");
    SetWindowTextA(GetDlgItem(h, IDC_L_M_MIX), !strcmp(id, "mixed")   ? "> Vanilla + hub tasks <" : "Vanilla + hub tasks");
}

// the STAGE PLANS track button: which list the person's plan follows (Lua pushes "map" / "quest")
static void MarkTrack(HWND h, const char* id)
{
    SetWindowTextA(GetDlgItem(h, IDC_S_TRACK), !strcmp(id, "quest") ? "Follows: QUEST STEPS  (click: map stages)"
                                                                    : "Follows: MAP STAGES  (click: quest steps)");
}

static int g_relayout = 0;     // a card changed height: lay out again after the timer pass

// PLACES / TASKS: the selected task's places-at-once and block ticks (Lua slot 28)
static int  g_nblk = 0;                       // blocks of the hub (0 = no task selected)
static char g_blkId[NBLK][64];                // block id behind each toggle button
static void MarkTaskCap(HWND h, const char* txt)
{
    char capText[160] = "(select a task)";
    int n = 0;
    const char* p = txt;
    while (*p) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[256];
        if (len > sizeof(line) - 1) len = sizeof(line) - 1;
        memcpy(line, p, len); line[len] = 0;
        if (len && line[len - 1] == '\r') line[len - 1] = 0;
        if (!strncmp(line, "cap|", 4)) { strncpy(capText, line + 4, sizeof(capText) - 1); capText[sizeof(capText) - 1] = 0; }
        else if (!strncmp(line, "blk|", 4) && n < NBLK) {
            char* a = line + 4;
            char* b = strchr(a, '|');
            char* c = b ? strchr(b + 1, '|') : NULL;
            if (b && c) {
                *b = 0; *c = 0;
                strncpy(g_blkId[n], a, sizeof(g_blkId[n]) - 1); g_blkId[n][sizeof(g_blkId[n]) - 1] = 0;
                SetWindowTextA(GetDlgItem(h, IDC_H_BLK0 + n), b + 1);
                bt_btn_active(GetDlgItem(h, IDC_H_BLK0 + n), c[1] == '1');
                n++;
            }
        }
        if (!e) break;
        p = e + 1;
    }
    g_nblk = n;
    SetWindowTextA(GetDlgItem(h, IDC_H_CAPL), capText);
    for (int i = 0; i < 3; i++) EnableWindow(GetDlgItem(h, IDC_H_CAPM + i), n > 0);
    g_relayout = 1;
}

// ---- one page each: all return the y below their last control (lists flex between H and the fixed rows) ----
static int PgOrders(HWND h, int x, int y, int w, int H)
{
    (void)H;
    y += CapRow(h, IDC_P_LBL_NEW, 0, x, y, w);
    { int ids[6] = { IDC_P_GUARD, IDC_P_ARTISAN, IDC_P_VILLAGER, IDC_P_NOBLE, IDC_P_BANDIT, IDC_P_COPY }; Row(h, ids, 6, x, y, w, BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_P_LBL_KID, 0, x, y, w);
    { int ids[5] = { IDC_P_KID_MINUS, IDC_P_KID_AGE, IDC_P_KID_PLUS, IDC_P_KID_BOY, IDC_P_KID_GIRL }; Row(h, ids, 5, x, y, w, BH); }
    y += BH + GAP;
    { int ids[4] = { IDC_P_SEND, IDC_P_FOLLOW, IDC_P_STAY, IDC_P_LIVE }; Row(h, ids, 4, x, y, w, S(30)); }
    y += S(30) + GAP;
    { int ids[3] = { IDC_P_BRING, IDC_P_REMOVE, IDC_P_REMOVEALL }; Row(h, ids, 3, x, y, w, S(30)); }
    y += S(30) + GAP;
    { int hh = TextH(h, IDC_P_HELP, w); Place(h, IDC_P_HELP, x, y, w, hh); y += hh; }
    return y;
}

static int PgLook(HWND h, int x, int y, int w, int H, int pad)
{
    int setW = S(84), chW = S(176), lblW = S(44);
    Place(h, IDC_E_LBL_NAME, x, y, lblW, BH);
    Place(h, IDC_E_NAME, x + lblW, y, w - lblW - setW - chW - GAP * 2, BH);
    Place(h, IDC_E_SETNAME, x + w - chW - GAP - setW, y, setW, BH);
    Place(h, IDC_E_CHAR, x + w - chW, y, chW, BH);
    y += BH + GAP;
    y += CapRow(h, IDC_E_LBL_ROLE, 0, x, y, w);
    { int ids[5] = { IDC_E_R_GUARD, IDC_E_R_ARTISAN, IDC_E_R_VILLAGER, IDC_E_R_NOBLE, IDC_E_R_BANDIT }; Row(h, ids, 5, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_E_M_OUTFIT, x, y, S(96), BH);
    Place(h, IDC_E_M_WEAPON, x + S(96) + GAP, y, S(96), BH);
    Place(h, IDC_E_SEARCH, x + (S(96) + GAP) * 2, y, w - (S(96) + GAP) * 2, BH);
    y += BH + GAP;
    int hh = TextH(h, IDC_E_HELP, w);
    int listH = H - y - (BH + GAP) - hh - GAP - pad;
    if (listH < S(60)) listH = S(60);
    Place(h, IDC_E_LIST, x, y, w, listH); y += listH + GAP;
    { int ids[3] = { IDC_E_APPLY, IDC_E_STRIP, IDC_E_IMMORTAL }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_E_HELP, x, y, w, hh);
    return y + hh;
}

static int PgLife(HWND h, int x, int y, int w, int H, int pad)
{
    y += PlaceCard(h, IDC_L_CARD, x, y, w, 2, 4) + GAP;
    y += CapRow(h, IDC_L_LBL_MODE, 0, x, y, w);
    { int ids[3] = { IDC_L_M_HUB, IDC_L_M_VAN, IDC_L_M_MIX }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    { int ids[3] = { IDC_L_HUBNEXT, IDC_L_JOIN, IDC_L_LEAVE }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    { int ids[3] = { IDC_L_BLKNEXT, IDC_L_BLKTOG, IDC_L_BLKALL }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    int hh = TextH(h, IDC_L_HELP, w);
    int fixed = (CAPR + S(2)) + GAP + (CAPR + S(2)) + (BH + GAP) + GAP + BH + GAP + hh;
    int flex = H - y - fixed - pad;
    if (flex < S(120)) flex = S(120);
    int dayH = flex * 2 / 5, srcH = flex - dayH;
    y += CapRow(h, IDC_L_LBL_DAY, 0, x, y, w);
    Place(h, IDC_L_DAY, x, y, w, dayH); y += dayH + GAP;
    y += CapRow(h, IDC_L_LBL_SRC, 0, x, y, w);
    { int ids[2] = { IDC_L_SCAN, IDC_L_AIMSRC }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_L_SRC, x, y, w, srcH); y += srcH + GAP;
    Place(h, IDC_L_GIVE, x, y, w, BH); y += BH + GAP;
    Place(h, IDC_L_HELP, x, y, w, hh);
    return y + hh;
}

static int PgHubs(HWND h, int x, int y, int w, int H, int pad)
{
    int below = (BH + GAP) * 2 + (CAPR + S(2));                 // preview row, bind row, hubs caption
    int tail = (BH + GAP) * 4 + BH;                              // name row, add/remove, chain, tasks, link-props
    int flex = H - y - (CAPR + S(2)) - below - tail - GAP * 2 - pad;
    if (flex < S(200)) flex = S(200);
    int stH = flex * 43 / 100; if (stH < S(76)) stH = S(76);
    int hubH = flex - stH; if (hubH < S(120)) hubH = S(120);
    y += CapRow(h, IDC_PS_LBL, IDC_F_STAGES, x, y, w);
    Place(h, IDC_PS_LIST, x, y, w, stH); y += stH + GAP;
    { int ids[2] = { IDC_PS_PREVIEW, IDC_PS_BACK }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    { int ids[3] = { IDC_H_STAGE, IDC_PS_BIND, IDC_PS_UNBIND }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_H_LBL_HUBS, IDC_F_HUBS, x, y, w);
    Place(h, IDC_H_LIST, x, y, w, hubH); y += hubH + GAP;
    Place(h, IDC_H_NAME, x, y, w - S(204) - GAP, BH);
    Place(h, IDC_H_CREATE, x + w - S(204), y, S(100), BH);
    Place(h, IDC_H_DELETE, x + w - S(100), y, S(100), BH);
    y += BH + GAP;
    { int ids[2] = { IDC_H_ADD, IDC_H_REMOVE }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_H_CADD, IDC_H_CREM }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    { int ids[3] = { IDC_H_CTASK, IDC_H_MARK, IDC_H_PASTE }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_H_HMARK, IDC_H_HPASTE }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_H_LINKPROP, x, y, w, BH);
    return y + BH;
}

static int PgTasks(HWND h, int x, int y, int w, int H, int pad)
{
    Place(h, IDC_PL_CURHUB, x, y, w, S(18)); y += S(20) + GAP;
    int hh = TextH(h, IDC_H_HELP, w);
    int blkRows = g_nblk > 0 ? (g_nblk + 3) / 4 : 1;
    int tail = (BH + GAP) * 5 + hh                                  // 5 button rows (incl. Activity / Item) + help
             + (BH + GAP) + (CAPR + S(2)) + (BH + GAP) * blkRows;    // places row + block toggles
    int fixed = (CAPR + S(2)) + (BH + GAP) * 2 + (CAPR + S(2)) + GAP + tail;
    int flex = H - y - fixed - pad;
    if (flex < S(190)) flex = S(190);
    int slotH = flex * 22 / 100; if (slotH < S(64)) slotH = S(64);
    int linkH = flex - slotH; if (linkH < S(110)) linkH = S(110);
    y += CapRow(h, IDC_H_LBL_SLOTS, 0, x, y, w);
    Place(h, IDC_H_SLOTS, x, y, w, slotH); y += slotH + GAP;
    Place(h, IDC_H_BLOCKNAME, x, y, w - S(104) - GAP, BH);
    Place(h, IDC_H_S_REN, x + w - S(104), y, S(104), BH);
    y += BH + GAP;
    { int ids[6] = { IDC_H_S_ADD, IDC_H_S_DEL, IDC_H_S_FROMM, IDC_H_S_FROMP, IDC_H_S_TOM, IDC_H_S_TOP };
      int ow = w * 27 / 100, rw = w - ow - GAP;
      int bw = (rw - GAP * 5) / 6;
      for (int i = 0; i < 6; i++) Place(h, ids[i], x + (bw + GAP) * i, y, bw, BH);
      Place(h, IDC_H_MODE, x + rw + GAP, y, ow, BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_H_LBL_LINKS, IDC_F_TASKS, x, y, w);
    Place(h, IDC_H_LINKS, x, y, w, linkH); y += linkH + GAP;
    { int ids[5] = { IDC_H_LINK, IDC_H_POST, IDC_H_EMOTE, IDC_H_DUTY, IDC_H_UNLINK }; Row(h, ids, 5, x, y, w, BH); }
    y += BH + GAP;
    { int ids[5] = { IDC_H_UP, IDC_H_DOWN, IDC_H_DWELLM, IDC_H_DWELLP, IDC_H_SIMPLE }; Row(h, ids, 5, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_H_ACT, x, y, w * 6 / 10 - GAP / 2, BH);
    Place(h, IDC_H_SLOT, x + w * 6 / 10 + GAP / 2, y, w - w * 6 / 10 - GAP / 2, BH);
    y += BH + GAP;
    Place(h, IDC_H_ACTIV, x, y, w / 2 - GAP / 2, BH);
    Place(h, IDC_H_ITEM, x + w / 2 + GAP / 2, y, w - w / 2 - GAP / 2, BH);
    y += BH + GAP;
    { int ids[3] = { IDC_H_OWNER, IDC_H_PEOPLE, IDC_H_SKIP }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    // places at once (auto from the object, +/- override) and the blocks the task is ticked into
    { int bw = S(84);
      Place(h, IDC_H_CAPL, x, y + S(4), w - (bw * 2 + S(60)) - GAP * 3, BH - S(4));
      Place(h, IDC_H_CAPM, x + w - bw * 2 - S(60) - GAP * 2, y, bw, BH);
      Place(h, IDC_H_CAPP, x + w - bw - S(60) - GAP, y, bw, BH);
      Place(h, IDC_H_CAPA, x + w - S(60), y, S(60), BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_H_LBL_BLK, 0, x, y, w);
    { int nb = g_nblk > 0 ? g_nblk : 0;
      int per = 4, bw = (w - GAP * (per - 1)) / per;
      for (int i = 0; i < NBLK; i++) {
          if (!g_dry) {
              HWND b = GetDlgItem(h, IDC_H_BLK0 + i);
              if (b) ShowWindow(b, i < nb ? SW_SHOW : SW_HIDE);
          }
          if (i < nb) Place(h, IDC_H_BLK0 + i, x + (bw + GAP) * (i % per), y + (BH + GAP) * (i / per), bw, BH);
      }
      y += (BH + GAP) * (nb > 0 ? (nb + per - 1) / per : 1); }
    Place(h, IDC_H_HELP, x, y, w, hh);
    return y + hh;
}

static int PgAnims(HWND h, int x, int y, int w, int H, int pad)
{
    y += CapRow(h, IDC_A_LBL, 0, x, y, w);
    Place(h, IDC_A_SEARCH, x, y, w, BH); y += BH + GAP;
    int hh = TextH(h, IDC_A_HELP, w);
    int listH = H - y - (BH + GAP) * 2 - hh - GAP - pad;
    if (listH < S(120)) listH = S(120);
    Place(h, IDC_A_CAT, x, y, S(150), listH);
    Place(h, IDC_A_LIST, x + S(150) + GAP, y, w - S(150) - GAP, listH);
    y += listH + GAP;
    { int ids[2] = { IDC_A_PLAY, IDC_A_STOP }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_A_TASK, IDC_A_CLEAR }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_A_HELP, x, y, w, hh);
    return y + hh;
}

static int PgWhere(HWND h, int x, int y, int w, int H, int pad)
{
    y += PlaceCard(h, IDC_W_HDR, x, y, w, 2, 4) + GAP;
    y += CapRow(h, IDC_W_LBL, IDC_F_WHERE, x, y, w);
    int listH = H - y - pad;
    if (listH < S(160)) listH = S(160);
    Place(h, IDC_W_LIST, x, y, w, listH);
    return y + listH + pad;
}

static int PgCasts(HWND h, int x, int y, int w, int H, int pad)
{
    Place(h, IDC_C_NAME, x, y, w - S(208) - GAP, BH);
    Place(h, IDC_C_NEW, x + w - S(208), y, S(102), BH);
    Place(h, IDC_C_DEL, x + w - S(102), y, S(102), BH);
    y += BH + GAP;
    int hh = TextH(h, IDC_C_HELP, w);
    int cardH = PlaceCard(h, IDC_C_CARD, x, 0, w, 3, 7);
    int fixed = (CAPR + S(2)) + GAP + cardH + GAP + (BH + GAP) + (CAPR + S(2)) + GAP + BH + GAP + hh;
    int flex = H - y - fixed - pad;
    if (flex < S(170)) flex = S(170);
    int castH = flex * 43 / 100; if (castH < S(64)) castH = S(64);
    int memH = flex - castH; if (memH < S(90)) memH = S(90);
    y += CapRow(h, IDC_C_LBL_LIST, IDC_F_CASTS, x, y, w);
    Place(h, IDC_C_LIST, x, y, w, castH); y += castH + GAP;
    y += PlaceCard(h, IDC_C_CARD, x, y, w, 3, 7) + GAP;
    { int ids[3] = { IDC_C_TRIG, IDC_C_FIRE, IDC_C_RESET }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_C_LBL, IDC_F_MEMB, x, y, w);
    Place(h, IDC_C_MEMB, x, y, w, memH); y += memH + GAP;
    { int ids[3] = { IDC_C_ADD, IDC_C_REMOVE, IDC_C_REPL }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_C_HELP, x, y, w, hh);
    return y + hh;
}

static int PgPlans(HWND h, int x, int y, int w, int H, int pad)
{
    y += PlaceCard(h, IDC_S_CARD, x, y, w, 2, 6) + GAP;
    Place(h, IDC_S_TRACK, x, y, w, BH); y += BH + GAP;
    int hh = TextH(h, IDC_S_HELP, w);
    int fixed = (CAPR + S(2)) * 3 + GAP * 3 + (BH + GAP) * 2 + hh;
    int flex = H - y - fixed - pad;
    if (flex < S(220)) flex = S(220);
    int rowsH = flex * 45 / 100, chH = flex * 25 / 100, allH = flex - rowsH - chH;
    y += CapRow(h, IDC_S_LBL_ROWS, IDC_F_PROWS, x, y, w);
    Place(h, IDC_S_ROWS, x, y, w, rowsH); y += rowsH + GAP;
    y += CapRow(h, IDC_S_LBL_CH, 0, x, y, w);
    Place(h, IDC_S_CHOICES, x, y, w, chH); y += chH + GAP;
    { int ids[3] = { IDC_S_LINK, IDC_S_NEXT, IDC_S_UNLINK }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_S_TAKE, IDC_S_CLEAR }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    y += CapRow(h, IDC_S_LBL_ALL, IDC_F_PALL, x, y, w);
    Place(h, IDC_S_ALL, x, y, w, allH); y += allH + GAP;
    Place(h, IDC_S_HELP, x, y, w, hh);
    return y + hh;
}

static int PgTools(HWND h, int x, int y, int w, int H, int pad)
{
    y += CapRow(h, IDC_T_LBL_PROBES, 0, x, y, w);
    { int ids[4] = { IDC_T_FURN, IDC_T_CLONE, IDC_T_HUB, IDC_T_CLEAR }; Row(h, ids, 4, x, y, w, BH); }
    y += BH + GAP;
    { int ids[3] = { IDC_T_VH, IDC_T_PH, IDC_T_VAR }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_T_NSCAN, IDC_T_NLINKS }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP * 2;
    y += CapRow(h, IDC_T_LBL_STORY, 0, x, y, w);
    Place(h, IDC_T_SETSTORY, x, y, w, BH); y += BH + GAP;
    { int ids[4] = { IDC_T_SM_AUTO, IDC_T_SM_ON, IDC_T_SM_OFF, IDC_T_SM_APPLY }; Row(h, ids, 4, x, y, w, BH); }
    y += BH + GAP * 2;
    y += CapRow(h, IDC_T_LBL_SAVE, 0, x, y, w);
    { int ids[3] = { IDC_T_RSAVE, IDC_T_RLOAD, IDC_T_CRELOAD }; Row(h, ids, 3, x, y, w, BH); }
    y += BH + GAP * 2;
    int hh = TextH(h, IDC_T_HELP, w);
    Place(h, IDC_T_HELP, x, y, w, hh); y += hh + GAP;
    int listH = H - y - pad;
    if (listH < S(120)) listH = S(120);
    Place(h, IDC_T_LIST, x, y, w, listH);
    return y + listH + pad;
}

// dry = measure only (H treated as 0 so every flexible list sits at its minimum); returns the y below the page + pad
static int LayoutBody(HWND h, int ex, int dry)
{
    RECT rc; GetClientRect(h, &rc);
    int W = rc.right - rc.left, Hreal = rc.bottom - rc.top;
    int H = dry ? 0 : Hreal - ex;
    int pad = S(8), x = pad, w = W - pad * 2, y = pad;
    g_dry = dry;

    Place(h, BAK_ID_STATUSBAR, x, y, w, bak_statusbar_height(h));      // shared status bar (slot 22)
    y += bak_statusbar_height(h) + GAP;
    // header row: title | undo | map editor - one height, vertically centred
    Place(h, IDC_TITLE, x, y, S(128), BH);
    Place(h, IDC_UNDO, x + S(134), y, w - S(134) - S(104) - GAP, BH);
    Place(h, IDC_OPEN_MAP, x + w - S(104), y, S(104), BH);
    y += BH + GAP;
    Place(h, IDC_AIM, x, y, w, S(40));
    y += S(40) + GAP;
    { int w1 = (w - GAP * 3) * 22 / 100, w2 = (w - GAP * 3) * 16 / 100, w3 = (w - GAP * 3) * 36 / 100, w4 = w - GAP * 3 - w1 - w2 - w3;
      Place(h, IDC_AIM_NEXT, x, y, w1, BH);
      Place(h, IDC_AIM_LOCK, x + w1 + GAP, y, w2, BH);
      Place(h, IDC_AIM_ACT, x + w1 + w2 + GAP * 2, y, w3, BH);
      Place(h, IDC_AIM_FURN, x + w1 + w2 + w3 + GAP * 3, y, w4, BH); }
    y += BH + GAP;
    Place(h, IDC_TOAST, x, y, w, S(15) * 3 + S(6));       // up to 3 toast lines, newest first
    y += S(15) * 3 + S(6) + GAP;
    Row(h, WS_IDS, 4, x, y, w, S(30));
    y += S(30) + GAP;
    if (g_ws == 0) {                              // PERSON: roster + card are shared by every sub-page
        y += CapRow(h, IDC_P_LBL_ROSTER, IDC_F_ROSTER, x, y, w);
        int rosterH = S(80) + ex;
        Place(h, IDC_P_ROSTER, x, y, w, rosterH); y += rosterH + GAP;
        y += PlaceCard(h, IDC_P_CARD, x, y, w, 2, 6) + GAP;
    }
    {
        int ns = SubCount(g_ws);
        if (ns) {
            int ids[4] = { IDC_SUB0, IDC_SUB1, IDC_SUB2, IDC_SUB3 };
            Row(h, ids, ns, x, y, w, S(26));
            y += S(26) + GAP;
        }
    }
    int end = y;
    switch (CurPage()) {
    case 0: end = PgOrders(h, x, y, w, H); break;
    case 1: end = PgLook(h, x, y, w, H, pad); break;
    case 2: end = PgLife(h, x, y, w, H, pad); break;
    case 3: end = PgHubs(h, x, y, w, H, pad); break;
    case 4: end = PgTasks(h, x, y, w, H, pad); break;
    case 5: end = PgAnims(h, x, y, w, H, pad); break;
    case 6: end = PgCasts(h, x, y, w, H, pad); break;
    case 7: end = PgPlans(h, x, y, w, H, pad); break;
    case 8: end = PgTools(h, x, y, w, H, pad); break;
    case 9: end = PgWhere(h, x, y, w, H, pad); break;
    }
    g_dry = 0;
    return end + pad;
}

static void LayoutNpcPalette(HWND h)
{
    RECT rc; GetClientRect(h, &rc);
    if (rc.bottom <= 0) return;
    int ex = 0;
    if (g_ws == 0) {                              // PERSON: spare height goes to the roster (ORDERS: all of it, LOOK/LIFE: 40 %)
        int need = LayoutBody(h, 0, 1);
        int extra = rc.bottom - need;
        if (extra > 0) ex = g_sub[0] == 0 ? extra : extra * 40 / 100;
    }
    SendMessageA(h, WM_SETREDRAW, FALSE, 0);
    LayoutBody(h, ex, 0);
    SendMessageA(h, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_ERASE);
}

// replace a listbox's rows with the lines of text, keeping the selection index. Lists with a filter box go through
// the BtFlt (the displayed rows may be a subset; SelIndex() maps a click back to the original row)
static void FillList(HWND lb, const char* text)
{
    if (!lb || !text) return;
    int fk = FlOfList(GetDlgCtrlID(lb));
    if (fk >= 0) { g_flt[fk].lb = lb; bt_flt_set(&g_flt[fk], text); return; }
    int sel = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    int topIdx = (int)SendMessageA(lb, LB_GETTOPINDEX, 0, 0);
    SendMessageA(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    char line[512];
    const char* p = text;
    while (*p) {
        const char* nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > sizeof(line) - 1) len = sizeof(line) - 1;
        memcpy(line, p, len); line[len] = 0;
        if (len && line[len - 1] == '\r') line[len - 1] = 0;
        if (line[0]) SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)line);
        if (!nl) break;
        p = nl + 1;
    }
    int n = (int)SendMessageA(lb, LB_GETCOUNT, 0, 0);
    if (sel >= 0 && sel < n) SendMessageA(lb, LB_SETCURSEL, sel, 0);
    if (topIdx >= 0 && topIdx < n) SendMessageA(lb, LB_SETTOPINDEX, topIdx, 0);
    bt_list_extent(lb, g_font, g_fontBold);
    SendMessageA(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
}

// static text: Lua uses \n, Win32 statics want \r\n
static void SetStaticText(HWND c, const char* text)
{
    if (!c || !text) return;
    char buf[4096]; int o = 0;
    for (const char* p = text; *p && o < (int)sizeof(buf) - 3; p++) {
        if (*p == '\n') buf[o++] = '\r';
        buf[o++] = *p;
    }
    buf[o] = 0;
    char cur[4096] = { 0 };
    GetWindowTextA(c, cur, sizeof(cur) - 1);
    if (!strcmp(cur, buf)) return;
    SetWindowTextA(c, buf);
}

// selected row of a list as the ORIGINAL (Lua) row index - filtered lists map the displayed row back
static int SelIndex(HWND h, int id)
{
    int sel = (int)SendMessageA(GetDlgItem(h, id), LB_GETCURSEL, 0, 0);
    int fk = FlOfList(id);
    return fk >= 0 ? bt_flt_orig(&g_flt[fk], sel) : sel;
}

// roster rows start with "* " (selected) or "  ", then the entity name
static void SelectRosterRow(HWND h)
{
    HWND lb = GetDlgItem(h, IDC_P_ROSTER);
    int sel = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    if (sel < 0) return;
    char line[512] = { 0 };
    SendMessageA(lb, LB_GETTEXT, sel, (LPARAM)line);
    char* p = line;
    while (*p == '*' || *p == ' ' || *p == '\t' || *p == '>') p++;
    char name[96] = { 0 };
    int i = 0;
    while (p[i] && p[i] != ' ' && i < (int)sizeof(name) - 1) { name[i] = p[i]; i++; }
    if (name[0] && name[0] != '(') PutCmdF("bak_npc_select %s", name);
}

// ---------------------------------------------------------------------------
// EMOTE HERE picker (2026-10-26, author request: "an emote hub ... like the patrol point: play emote here
// and select the emote"). Its own topmost window, opened from HUBS > "+ Emote here...":
//   * lists ONLY what plays without a smart object (npc_anims.txt free uses > 0, plus the
//     item interactions @r:* - those carry their own tool and, for the object-only work
//     animations like digging, a free loop fragment). An emote task is a 'post' and plays
//     free, so object-only animations would silently fall back to a plain idle there;
//   * "Place at crosshair" = NEW task (bak_npc_emote) in the hub + block selected in HUBS,
//     facing the way you look;  "Use for selected task" = CHANGE the selected task
//     (bak_npc_anim_task);  "Try on selected person" = preview (bak_npc_anim_play).
// ---------------------------------------------------------------------------
static int  g_ep_rows[ANIM_MAX];        // emote list row -> animation index
static int  g_ep_rows_n = 0;
static int  g_ep_cat[40];               // category list row (after "(all)") -> g_an_cats index
static int  g_ep_ncat = 0;
static char g_ep_st[ANIM_MAX];          // per animation: 0 unknown, 1 plays, 2 refused (Lua slot 21)
static char g_ep_rowtext[ANIM_MAX][200]; // rendered rows, added after the sort

// 2026-10-26, measured: the item interactions (@r:*) can NEVER be an emote - their tools are
// <NPCTool> scheduler props (not inventory items) and every tool animation is refused without the
// scheduler's own reservation, so they only work as a task on a real object. Listing them here just
// produced tasks that stand around, so the picker shows free animations only.
static int EmotePlayable(int i)
{
    return g_an_free[i] > 0 && strncmp(g_an_name[i], "@r:", 3) != 0;
}

static void EmoteFillCats(HWND h)
{
    LoadAnims();
    HWND lb = GetDlgItem(h, IDC_EP_CAT);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    int total = 0;
    for (int k = 0; k < g_an_n; k++) if (EmotePlayable(k)) total++;
    char row[64];
    _snprintf(row, sizeof(row), "(all)  %d", total);
    SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)row);
    g_ep_ncat = 0;
    for (int i = 0; i < g_an_ncat && g_ep_ncat < 40; i++) {
        int n = 0;
        for (int k = 0; k < g_an_n; k++) if (EmotePlayable(k) && !strcmp(g_an_cat[k], g_an_cats[i])) n++;
        if (!n) continue;                               // a category with nothing playable here
        _snprintf(row, sizeof(row), "%s  %d", g_an_cats[i], n);
        SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)row);
        g_ep_cat[g_ep_ncat++] = i;
    }
    SendMessageA(lb, LB_SETCURSEL, 0, 0);
}

// slot 21: the engine only accepts some animations (author note: "only certain animations work"), so the
// picker marks what has been tried in this session and puts the refused ones last
static void EmoteApplyState(const char* text)
{
    memset(g_ep_st, 0, sizeof(g_ep_st));
    const char* p = text;
    while (*p) {
        const char* nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 3 && p[2] == '|' && (len - 3) < sizeof(g_an_name[0])) {   // "OK|<name>" / "NO|<name>"
            char nm[64]; size_t n = len - 3;
            memcpy(nm, p + 3, n); nm[n] = 0;
            char c = (p[0] == 'O' && p[1] == 'K') ? 1 : (p[0] == 'N' && p[1] == 'O') ? 2 : 0;
            if (c) for (int i = 0; i < g_an_n; i++) if (!strcmp(g_an_name[i], nm)) { g_ep_st[i] = c; break; }
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static int EmoteRank(int i) { return g_ep_st[i] == 2 ? 1 : 0; }   // refused last, everything else in file order

static void EmoteFillList(HWND h)
{
    LoadAnims();
    char q[96] = { 0 };
    GetWindowTextA(GetDlgItem(h, IDC_EP_SEARCH), q, sizeof(q) - 1);
    for (char* p = q; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 32;
    int ci = (int)SendMessageA(GetDlgItem(h, IDC_EP_CAT), LB_GETCURSEL, 0, 0);
    const char* cat = (ci >= 1 && ci - 1 < g_ep_ncat) ? g_an_cats[g_ep_cat[ci - 1]] : NULL;
    HWND lb = GetDlgItem(h, IDC_EP_LIST);
    SendMessageA(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    g_ep_rows_n = 0;
    for (int i = 0; i < g_an_n && g_ep_rows_n < ANIM_MAX; i++) {
        if (!EmotePlayable(i)) continue;
        if (cat && strcmp(g_an_cat[i], cat)) continue;
        if (q[0]) {
            char hay[200]; int k = 0;
            _snprintf(hay, sizeof(hay), "%s %s %s", g_an_label[i], g_an_name[i], g_an_cat[i]);
            for (; hay[k]; k++) if (hay[k] >= 'A' && hay[k] <= 'Z') hay[k] += 32;
            if (!strstr(hay, q)) continue;
        }
        char row[200];
        const char* mark = g_ep_st[i] == 1 ? "  (plays)" : g_ep_st[i] == 2 ? "  (REFUSED)" : "";
        if (cat) _snprintf(row, sizeof(row), "%s%s%s", g_an_label[i], AnimBodyMark(i), mark);
        else     _snprintf(row, sizeof(row), "%s%s%s   [%s]", g_an_label[i], AnimBodyMark(i), mark, g_an_cat[i]);
        strncpy(g_ep_rowtext[g_ep_rows_n], row, sizeof(g_ep_rowtext[0]) - 1);
        g_ep_rowtext[g_ep_rows_n][sizeof(g_ep_rowtext[0]) - 1] = 0;
        g_ep_rows[g_ep_rows_n++] = i;
    }
    // sort the collected rows (refused last) - the row TEXT travels with its animation index, so the
    // listbox order and g_ep_rows stay the same permutation
    for (int a = 1; a < g_ep_rows_n; a++)
        for (int b = a; b > 0 && EmoteRank(g_ep_rows[b]) < EmoteRank(g_ep_rows[b - 1]); b--) {
            int t = g_ep_rows[b]; g_ep_rows[b] = g_ep_rows[b - 1]; g_ep_rows[b - 1] = t;
            char tmp[200]; memcpy(tmp, g_ep_rowtext[b], sizeof(tmp));
            memcpy(g_ep_rowtext[b], g_ep_rowtext[b - 1], sizeof(tmp));
            memcpy(g_ep_rowtext[b - 1], tmp, sizeof(tmp));
        }
    for (int k = 0; k < g_ep_rows_n; k++) SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)g_ep_rowtext[k]);
    if (!g_ep_rows_n) SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)(g_an_n ? "(nothing matches - try kneel, pray, look, sit, cheer, dig, sweep ...)" : "(npc_anims.txt missing - run tools/npc/gen_npc_anims.py)"));
    SendMessageA(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
    SetWindowTextA(GetDlgItem(h, IDC_EP_PICKED), "Picked: (nothing yet - click an emote)");
}

// the picked emote, or -1 (and a hint on the picker) when none is picked
static int EmotePicked(HWND h)
{
    int sel = (int)SendMessageA(GetDlgItem(h, IDC_EP_LIST), LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_ep_rows_n) {
        SetWindowTextA(GetDlgItem(h, IDC_EP_PICKED), "Picked: (nothing - click an emote in the list first)");
        return -1;
    }
    return g_ep_rows[sel];
}

static void EmoteShowPicked(HWND h)
{
    int sel = (int)SendMessageA(GetDlgItem(h, IDC_EP_LIST), LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_ep_rows_n) return;
    int i = g_ep_rows[sel];
    char t[200];
    _snprintf(t, sizeof(t), "Picked: %s   (%s)", g_an_label[i], g_an_name[i]);
    SetWindowTextA(GetDlgItem(h, IDC_EP_PICKED), t);
}

static void EmoteCmd(HWND h, const char* op)
{
    int i = EmotePicked(h);
    if (i < 0) return;
    PutCmdF("%s %s %s", op, g_an_name[i], g_an_label[i]);
}

static void LayoutEmote(HWND h)
{
    RECT rc; GetClientRect(h, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    int pad = S(8), x = pad, w = W - pad * 2, y = pad;
    Place(h, BAK_ID_STATUSBAR, x, y, w, bak_statusbar_height(h));      // shared status bar (slot 22)
    y += bak_statusbar_height(h) + GAP;
    Place(h, IDC_EP_TITLE, x, y, w - S(70) - GAP, BH);
    Place(h, IDC_EP_CLOSE, W - pad - S(64), y, S(64), BH);
    y += BH + GAP;
    { int ih = TextH(h, IDC_EP_INFO, w); if (ih < S(18)) ih = S(18); if (ih > S(36)) ih = S(36);
      Place(h, IDC_EP_INFO, x, y, w, ih); y += ih + GAP; }
    y += CapRow(h, IDC_EP_LBL, 0, x, y, w);
    Place(h, IDC_EP_SEARCH, x, y, w, BH); y += BH + GAP;
    int help = TextH(h, IDC_EP_HELP, w);
    int listH = H - y - S(20) - GAP - (BH + GAP) * 3 - help - GAP - pad;
    if (listH < S(120)) listH = S(120);
    Place(h, IDC_EP_CAT, x, y, S(150), listH);
    Place(h, IDC_EP_LIST, x + S(150) + GAP, y, w - S(150) - GAP, listH);
    y += listH + GAP;
    Place(h, IDC_EP_PICKED, x, y, w, S(20)); y += S(20) + GAP;
    Place(h, IDC_EP_PLACE, x, y, w, S(30)); y += S(30) + GAP;
    { int ids[2] = { IDC_EP_TASK, IDC_EP_CLEAR }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    { int ids[2] = { IDC_EP_PLAY, IDC_EP_STOP }; Row(h, ids, 2, x, y, w, BH); }
    y += BH + GAP;
    Place(h, IDC_EP_HELP, x, y, w, help);
}

static LRESULT CALLBACK EmotePickerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        bak_statusbar_create(hwnd, g_hi, BAK_ID_STATUSBAR);
        HWND t = Scaled(CreateWindowA("STATIC", "EMOTE HERE - what he does at the spot", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | WS_CLIPSIBLINGS,
                                      0, 0, 0, 0, hwnd, (HMENU)IDC_EP_TITLE, g_hi, NULL));
        if (t && g_fontTitle) SendMessageA(t, WM_SETFONT, (WPARAM)g_fontTitle, TRUE);
        Btn(hwnd, "Close", IDC_EP_CLOSE);
        Lbl(hwnd, "", IDC_EP_INFO);
        Cap(hwnd, "Emotes that play anywhere - type to search", IDC_EP_LBL);
        { HWND e = Edt(hwnd, "", IDC_EP_SEARCH); SendMessageA(e, EM_SETCUEBANNER, TRUE, (LPARAM)L"search emotes"); }
        List(hwnd, IDC_EP_CAT);
        List(hwnd, IDC_EP_LIST);
        Scaled(CreateWindowA("STATIC", "Picked: (nothing yet - click an emote)", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS,
                             0, 0, 0, 0, hwnd, (HMENU)IDC_EP_PICKED, g_hi, NULL));
        Btn(hwnd, "+ Place emote at crosshair (new task in the selected block)", IDC_EP_PLACE);
        Btn(hwnd, "Use for selected task", IDC_EP_TASK);
        Btn(hwnd, "Task: back to its activity", IDC_EP_CLEAR);
        Btn(hwnd, "Try on selected person", IDC_EP_PLAY);
        Btn(hwnd, "Stop try", IDC_EP_STOP);
        Lbl(hwnd, "1  PLACES: pick the hub (HUBS) and the block (TASKS).\r\n"
                  "2  Stand on the spot, look the way he should face.\r\n"
                  "3  Pick an emote, then + Place (or double-click it).\r\n"
                  "Use for selected task = change the emote of the task picked in TASKS. Tool work (dig, chop, sweep) needs the real object. "
                  "(plays) / (REFUSED) = tried this session; refused ones sort last.", IDC_EP_HELP);
        EmoteFillCats(hwnd);
        EmoteFillList(hwnd);
        return 0;
    }
    case WM_PARENTNOTIFY:
        if (LOWORD(wp) == WM_LBUTTONDOWN) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            HWND c = ChildWindowFromPointEx(hwnd, pt, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
            if (IsEditCtl(c)) TypingOn(hwnd, c);
            else if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        }
        break;
    case WM_LBUTTONDOWN:
        if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && g_typing && GetAncestor(g_typing, GA_ROOT) == hwnd) {
            g_typing = NULL;
            LONG ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
            SetWindowLongA(hwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
            g_prevFg = NULL;
        }
        break;
    case WM_SIZE:
        LayoutEmote(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lp;
        bt_minmax(mmi, S(440), S(500) + bak_statusbar_height(hwnd));
        return 0;
    }
    case WM_EXITSIZEMOVE:
        bt_ui_save("emote", hwnd);
        return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)lp;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(20)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)lp;
        if (di->CtlType == ODT_BUTTON) { bt_draw_button(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_STATIC) { bt_draw_caption(di, g_font); return TRUE; }
        break;
    }
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcA(hwnd, msg, wp, lp);
        if (hit == HTCLIENT) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            ScreenToClient(hwnd, &pt);
            if (pt.y < S(8) + bak_statusbar_height(hwnd) + S(30) && pt.x < S(360)) return HTCAPTION;    // drag by the bar / title row
        }
        return hit;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORDLG: {
        HDC hdc = (HDC)wp;
        int cid = lp ? GetDlgCtrlID((HWND)lp) : 0;
        SetBkColor(hdc, BT_BG);
        SetTextColor(hdc, cid == IDC_EP_INFO ? BT_GREEN : cid == IDC_EP_PICKED ? BT_GOLD_HI : cid == IDC_EP_TITLE ? BT_GOLD_HI : IsHelpCtl(cid) ? BT_DIM : BT_TEXT);
        return (LRESULT)g_bg;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, BT_TEXT);
        SetBkColor(hdc, BT_PANEL);
        return (LRESULT)g_fg_btn;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        switch (id) {
        case IDC_EP_CLOSE:  ShowWindow(hwnd, SW_HIDE); break;
        case IDC_EP_SEARCH: if (code == EN_CHANGE) EmoteFillList(hwnd); break;
        case IDC_EP_CAT:    if (code == LBN_SELCHANGE) EmoteFillList(hwnd); break;
        case IDC_EP_LIST:
            if (code == LBN_SELCHANGE) EmoteShowPicked(hwnd);
            else if (code == LBN_DBLCLK) EmoteCmd(hwnd, "bak_npc_emote");
            break;
        case IDC_EP_PLACE:  EmoteCmd(hwnd, "bak_npc_emote"); break;
        case IDC_EP_TASK:   EmoteCmd(hwnd, "bak_npc_anim_task"); break;
        case IDC_EP_CLEAR:  PutCmd("bak_npc_anim_clear"); break;
        case IDC_EP_PLAY:   EmoteCmd(hwnd, "bak_npc_anim_play"); break;
        case IDC_EP_STOP:   PutCmd("bak_npc_anim_stop"); break;
        }
        return 0;
    }
    case WM_CLOSE:
        bt_ui_save("emote", hwnd);
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_DESTROY:
        g_emote = NULL;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// open (or bring back) the picker, docked to the right of the NPC Director window
static void OpenEmotePicker(HWND owner)
{
    if (!g_emote) {
        static int reg = 0;
        if (!reg) {
            WNDCLASSEXA wc;
            memset(&wc, 0, sizeof(wc));
            wc.cbSize        = sizeof(wc);
            wc.lpfnWndProc   = EmotePickerProc;
            wc.hInstance     = g_hi;
            wc.lpszClassName = "BakNpcEmotePickerClass";
            wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
            wc.hbrBackground = g_bg;
            RegisterClassExA(&wc);
            reg = 1;
        }
        RECT r; GetWindowRect(owner, &r);
        int ex = r.right + S(6), ey = r.top, ew = S(470), eh = S(700);
        bt_ui_load("emote", &ex, &ey, &ew, &eh);
        g_emote = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                  "BakNpcEmotePickerClass", "bakNPC - Emote here",
                                  WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                                  ex, ey, ew, eh, NULL, NULL, g_hi, NULL);
        bak_core_note("palette_npc: emote picker up hwnd=%p", (void*)g_emote);
    }
    ShowWindow(g_emote, SW_SHOWNOACTIVATE);
    SetWindowPos(g_emote, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    // the toast line is the confirmation channel (Lua: "Emote task in 'Workers': ...")
    (void)owner;
    SetWindowTextA(GetDlgItem(g_emote, IDC_EP_INFO), g_toasts[0]);
}


// ---------------------------------------------------------------------------
// GUARD DUTY window (2026-10-30, author request: "set up my guards like in the base game ... make it easier, more intuitive").
// Everything is about the guard picked in the list:
//   1 pick a guard   2 Day or Night watch   3 "He stands HERE" (his post where you look) or walk his route and
//   click "+ Stop HERE" at each stop   (or click a route someone else walks to share it).
// Lua: bak_duty.lua. Buttons send "bak_npc_duty_<op>" (only bak_npc* lines reach the NPC code); state on text slot 29:
//   H|header   G|n|row|sel   D|description of the selected guard   T|i|stop row|sel   R|i|route row|sel
// ---------------------------------------------------------------------------
static HWND g_duty = NULL;
static void DutyFill(HWND lb, const char* txt, char kind)
{
    if (!lb) return;
    int top = (int)SendMessageA(lb, LB_GETTOPINDEX, 0, 0), sel = -1, n = 0;
    SendMessageA(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    const char* p = txt;
    while (*p) {
        const char* nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 2 && p[0] == kind && p[1] == '|') {
            char line[400]; size_t k = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
            memcpy(line, p, k); line[k] = 0;
            char* a = strchr(line + 2, '|');                 // after the row number
            char* b = a ? strrchr(a + 1, '|') : NULL;         // before the selected flag
            if (a && b) {
                *b = 0;
                SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)(a + 1));
                if (b[1] == '1') sel = n;
                n++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    if (!n && kind == 'T') SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)"(no stops - he has a post, or no duty yet)");
    if (!n && kind == 'R') SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)"(no routes in this stage yet)");
    if (sel >= 0) SendMessageA(lb, LB_SETCURSEL, sel, 0);
    if (top < n) SendMessageA(lb, LB_SETTOPINDEX, top, 0);
    SendMessageA(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
}
static void DutyLine(HWND h, int id, const char* txt, char kind)
{
    const char* p = txt;
    while (*p) {
        const char* nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 2 && p[0] == kind && p[1] == '|') {
            char b[400]; size_t k = len - 2 < sizeof(b) - 1 ? len - 2 : sizeof(b) - 1;
            memcpy(b, p + 2, k); b[k] = 0;
            SetWindowTextA(GetDlgItem(h, id), b);
            return;
        }
        if (!nl) break;
        p = nl + 1;
    }
}
static void DutyApply(const char* txt)
{
    if (!g_duty || !txt) return;
    DutyLine(g_duty, IDC_GD_TITLE, txt, 'H');
    DutyLine(g_duty, IDC_GD_DESC, txt, 'D');
    DutyFill(GetDlgItem(g_duty, IDC_GD_GUARDS), txt, 'G');
    DutyFill(GetDlgItem(g_duty, IDC_GD_POINTS), txt, 'T');
    DutyFill(GetDlgItem(g_duty, IDC_GD_ROUTES), txt, 'R');
}

static void LayoutDuty(HWND h)
{
    RECT rc; GetClientRect(h, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    int pad = S(8), x = pad, w = W - pad * 2, y = pad;
    Place(h, BAK_ID_STATUSBAR, x, y, w, bak_statusbar_height(h));
    y += bak_statusbar_height(h) + GAP;
    Place(h, IDC_GD_TITLE, x, y, w - S(70) - GAP, BH);
    Place(h, IDC_GD_CLOSE, W - pad - S(64), y, S(64), BH);
    y += BH + GAP;
    Place(h, IDC_GD_INFO, x, y, w, S(20)); y += S(20) + GAP;
    int help = TextH(h, IDC_GD_HELP, w);
    int fixed = (CAPR + GAP) * 3 + (BH + GAP) * 7 + S(40) + GAP + help + pad + S(190) + GAP;   // the guard list: up to 10 rows (MQ5)
    int lh = H - y - fixed; if (lh < S(90)) lh = S(90);
    y += CapRow(h, IDC_GD_LBL_G, 0, x, y, w);
    Place(h, IDC_GD_GUARDS, x, y, w, S(190)); y += S(190) + GAP;
    { int ids[2] = { IDC_GD_DAY, IDC_GD_NIGHT }; Row(h, ids, 2, x, y, w, BH); } y += BH + GAP;
    Place(h, IDC_GD_DESC, x, y, w, S(40)); y += S(40) + GAP;
    { int ids[3] = { IDC_GD_HERE, IDC_GD_MYROUTE, IDC_GD_CLEAR }; Row(h, ids, 3, x, y, w, BH); } y += BH + GAP;
    Place(h, IDC_GD_FACE, x, y, w, BH); y += BH + GAP;
    y += CapRow(h, IDC_GD_LBL_T, 0, x, y, w);
    Place(h, IDC_GD_POINTS, x, y, w, lh * 6 / 10); y += lh * 6 / 10 + GAP;
    { int ids[3] = { IDC_GD_ADDT, IDC_GD_UNDO, IDC_GD_RMODE }; Row(h, ids, 3, x, y, w, BH); } y += BH + GAP;
    { int ids[3] = { IDC_GD_ACT, IDC_GD_DWM, IDC_GD_DWP }; Row(h, ids, 3, x, y, w, BH); } y += BH + GAP;
    y += CapRow(h, IDC_GD_LBL_R, 0, x, y, w);
    Place(h, IDC_GD_ROUTES, x, y, w, lh * 4 / 10); y += lh * 4 / 10 + GAP;
    Place(h, IDC_GD_COPY, x, y, w, BH); y += BH + GAP;
    Place(h, IDC_GD_HELP, x, y, w, help);
}

static LRESULT CALLBACK DutyProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        bak_statusbar_create(hwnd, g_hi, BAK_ID_STATUSBAR);
        HWND t = Scaled(CreateWindowA("STATIC", "GUARD DUTY - the watch of Maleshov", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | SS_ENDELLIPSIS | WS_CLIPSIBLINGS,
                                      0, 0, 0, 0, hwnd, (HMENU)IDC_GD_TITLE, g_hi, NULL));
        if (t && g_fontTitle) SendMessageA(t, WM_SETFONT, (WPARAM)g_fontTitle, TRUE);
        Btn(hwnd, "Close", IDC_GD_CLOSE);
        Lbl(hwnd, "", IDC_GD_INFO);
        Cap(hwnd, "1  Pick a guard", IDC_GD_LBL_G);
        List(hwnd, IDC_GD_GUARDS);
        Btn(hwnd, "2  Day shift  (duty in Morning + Work)", IDC_GD_DAY);
        Btn(hwnd, "2  Night shift  (duty in Free time + Sleep)", IDC_GD_NIGHT);
        Lbl(hwnd, "", IDC_GD_DESC);
        Btn(hwnd, "3  He stands HERE  (where you look)", IDC_GD_HERE);
        Btn(hwnd, "3  He walks a new route", IDC_GD_MYROUTE);
        BtnD(hwnd, "No duty", IDC_GD_CLEAR);
        Btn(hwnd, "4  He faces where I look  (his post, or the picked stop)", IDC_GD_FACE);
        Cap(hwnd, "His route - walk it and add a stop where you look", IDC_GD_LBL_T);
        List(hwnd, IDC_GD_POINTS);
        Btn(hwnd, "+ Stop HERE", IDC_GD_ADDT);
        BtnD(hwnd, "Remove last stop", IDC_GD_UNDO);
        Btn(hwnd, "Round / forth & back", IDC_GD_RMODE);
        Btn(hwnd, "At the picked stop: what he does >", IDC_GD_ACT);
        Btn(hwnd, "- 1 min", IDC_GD_DWM);
        Btn(hwnd, "+ 1 min", IDC_GD_DWP);
        Cap(hwnd, "Or click a route to let him walk it too", IDC_GD_LBL_R);
        List(hwnd, IDC_GD_ROUTES);
        Btn(hwnd, "Copy the guards' setup of the earlier stage", IDC_GD_COPY);
        Lbl(hwnd, "The hub drives the day. Day shift: on duty in the hub's Morning + Work blocks, Free time and Sleep from the hub. "
                  "Night shift: on duty in Free time + Sleep, free in Morning, sleeps through Work in the hub's Sleep beds (the day shift's, in turn). "
                  "Guards never take the hub's Work tasks. "
                  "Poleaxe men hold the poleaxe on watch and stand at attention; sword men keep the sword sheathed. "
                  "Each construction stage has its own setup.", IDC_GD_HELP);
        PutCmd("bak_npc_duty_sel guard 1");
        return 0;
    }
    case WM_PARENTNOTIFY:
        if (LOWORD(wp) == WM_LBUTTONDOWN) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            HWND c = ChildWindowFromPointEx(hwnd, pt, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
            if (IsEditCtl(c)) TypingOn(hwnd, c);
            else if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        }
        break;
    case WM_LBUTTONDOWN:
        if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        break;
    case WM_SIZE:
        LayoutDuty(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lp;
        bt_minmax(mmi, S(520), S(700) + bak_statusbar_height(hwnd));
        return 0;
    }
    case WM_EXITSIZEMOVE:
        bt_ui_save("duty", hwnd);
        return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)lp;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(22)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)lp;
        if (di->CtlType == ODT_BUTTON) { bt_draw_button(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_STATIC) { bt_draw_caption(di, g_font); return TRUE; }
        break;
    }
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcA(hwnd, msg, wp, lp);
        if (hit == HTCLIENT) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            ScreenToClient(hwnd, &pt);
            if (pt.y < S(8) + bak_statusbar_height(hwnd) + S(30) && pt.x < S(380)) return HTCAPTION;
        }
        return hit;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORDLG: {
        HDC hdc = (HDC)wp;
        int cid = lp ? GetDlgCtrlID((HWND)lp) : 0;
        SetBkColor(hdc, BT_BG);
        SetTextColor(hdc, cid == IDC_GD_INFO ? BT_GREEN : (cid == IDC_GD_TITLE || cid == IDC_GD_DESC) ? BT_GOLD_HI : cid == IDC_GD_HELP ? BT_DIM : BT_TEXT);
        return (LRESULT)g_bg;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, BT_TEXT);
        SetBkColor(hdc, BT_PANEL);
        return (LRESULT)g_fg_btn;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        int sel = -1;
        if (code == LBN_SELCHANGE) sel = (int)SendMessageA((HWND)lp, LB_GETCURSEL, 0, 0) + 1;
        switch (id) {
        case IDC_GD_CLOSE:   ShowWindow(hwnd, SW_HIDE); break;
        case IDC_GD_GUARDS:  if (sel > 0) PutCmdF("bak_npc_duty_sel guard %d", sel); break;
        case IDC_GD_POINTS:  if (sel > 0) PutCmdF("bak_npc_duty_sel point %d", sel); break;
        case IDC_GD_ROUTES:  if (sel > 0) PutCmdF("bak_npc_duty_share %d", sel); break;
        case IDC_GD_DAY:     PutCmd("bak_npc_duty_setwatch day"); break;
        case IDC_GD_NIGHT:   PutCmd("bak_npc_duty_setwatch night"); break;
        case IDC_GD_HERE:    PutCmd("bak_npc_duty_here"); break;
        case IDC_GD_MYROUTE: PutCmd("bak_npc_duty_myroute"); break;
        case IDC_GD_CLEAR:   PutCmd("bak_npc_duty_clear"); break;
        case IDC_GD_FACE:    PutCmd("bak_npc_duty_face"); break;
        case IDC_GD_ADDT:    PutCmd("bak_npc_duty_addpoint"); break;
        case IDC_GD_UNDO:    PutCmd("bak_npc_duty_undopoint"); break;
        case IDC_GD_RMODE:   PutCmd("bak_npc_duty_routemode"); break;
        case IDC_GD_ACT:     PutCmd("bak_npc_duty_act"); break;
        case IDC_GD_DWM:     PutCmd("bak_npc_duty_dwell -1"); break;
        case IDC_GD_DWP:     PutCmd("bak_npc_duty_dwell 1"); break;
        case IDC_GD_COPY:    PutCmd("bak_npc_duty_copyprev"); break;
        }
        return 0;
    }
    case WM_CLOSE:
        bt_ui_save("duty", hwnd);
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_DESTROY:
        g_duty = NULL;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void OpenDuty(HWND owner)
{
    if (!g_duty) {
        static int reg = 0;
        if (!reg) {
            WNDCLASSEXA wc;
            memset(&wc, 0, sizeof(wc));
            wc.cbSize        = sizeof(wc);
            wc.lpfnWndProc   = DutyProc;
            wc.hInstance     = g_hi;
            wc.lpszClassName = "BakNpcGuardDutyClass";
            wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
            wc.hbrBackground = g_bg;
            RegisterClassExA(&wc);
            reg = 1;
        }
        RECT r; GetWindowRect(owner, &r);
        int ex = r.right + S(6), ey = r.top, ew = S(560), eh = S(800);
        bt_ui_load("duty", &ex, &ey, &ew, &eh);
        g_duty = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                 "BakNpcGuardDutyClass", "bakNPC - Guard Duty",
                                 WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                                 ex, ey, ew, eh, NULL, NULL, g_hi, NULL);
        bak_core_note("palette_npc: guard duty window up hwnd=%p", (void*)g_duty);
    }
    ShowWindow(g_duty, SW_SHOWNOACTIVATE);
    SetWindowPos(g_duty, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    PutCmd("bak_npc_duty_status");
    { int rev = 0; const char* txt = bak_core_get_npc_text(TXT_DUTY, &rev); if (txt) DutyApply(txt); }
}

// ---------------------------------------------------------------------------
// Edit-stage picker (slot 23) and live values of the cycling buttons (slot 24)
// ---------------------------------------------------------------------------
static char g_st_name[64][128];
static int  g_st_n = 0;

static const char* SelStageName(HWND h);
static void ApplyStageText(HWND h, const char* txt)
{
    HWND lb = GetDlgItem(h, IDC_PS_LIST);
    char keep[128] = { 0 };
    { const char* kn = SelStageName(h); if (kn) strncpy(keep, kn, sizeof(keep) - 1); }
    static char rows[64 * 320];
    rows[0] = 0;
    g_st_n = 0;
    char hubName[128] = "-", hubStage[128] = "-", hubMode[24] = "-";
    int first = 1, newSel = -1;
    const char* p = txt;
    while (*p) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[400];
        if (len > sizeof(line) - 1) len = sizeof(line) - 1;
        memcpy(line, p, len); line[len] = 0;
        if (len && line[len - 1] == '\r') line[len - 1] = 0;
        if (first) {                                   // hub|<name>|<stage or ->|<from/only/always>
            char* f1 = strchr(line, '|');
            char* f2 = f1 ? strchr(f1 + 1, '|') : NULL;
            char* f3 = f2 ? strchr(f2 + 1, '|') : NULL;
            if (f1 && f2 && f3) {
                *f1 = 0; *f2 = 0; *f3 = 0;
                strncpy(hubName, f1 + 1, sizeof(hubName) - 1);
                strncpy(hubStage, f2 + 1, sizeof(hubStage) - 1);
                strncpy(hubMode, f3 + 1, sizeof(hubMode) - 1);
            }
        } else if (line[0] && g_st_n < 64) {           // <E or -><S or ->|<stage>|<label>
            char* b1 = strchr(line, '|');
            char* b2 = b1 ? strchr(b1 + 1, '|') : NULL;
            if (b1) {
                int isE = line[0] == 'E', isS = line[1] == 'S';
                *b1 = 0;
                if (b2) *b2 = 0;
                strncpy(g_st_name[g_st_n], b1 + 1, 127); g_st_name[g_st_n][127] = 0;
                char row[300];
                _snprintf(row, sizeof(row), "%s%s%s%s%s", b1 + 1, isE ? "   [EDIT]" : "", isS ? "   [STORY]" : "",
                          (b2 && b2[1]) ? "   - " : "", (b2 && b2[1]) ? b2 + 1 : "");
                row[sizeof(row) - 1] = 0;
                strcat(rows, row); strcat(rows, "\n");
                if (keep[0] && !strcmp(keep, g_st_name[g_st_n])) newSel = g_st_n;
                g_st_n++;
            }
        }
        first = 0;
        if (!e) break;
        p = e + 1;
    }
    if (!g_st_n) strcpy(rows, "(no stages committed yet - Map Editor: commit stage)\n");
    g_flt[FL_STAGES].lb = lb;
    bt_flt_set(&g_flt[FL_STAGES], rows);
    if (newSel >= 0) {
        for (int k = 0; k < g_flt[FL_STAGES].mapn; k++)
            if (g_flt[FL_STAGES].map[k] == newSel) { SendMessageA(lb, LB_SETCURSEL, k, 0); break; }
    }
    char t[220];
    if (!strcmp(hubName, "-")) _snprintf(t, sizeof(t), "Stage: (select a hub)");
    else if (!strcmp(hubStage, "-")) _snprintf(t, sizeof(t), "Stage: always on");
    else _snprintf(t, sizeof(t), "Stage: %.40s %s >", hubStage + (strncmp(hubStage, "stage", 5) == 0 ? 5 : 0), hubMode);
    t[sizeof(t) - 1] = 0;
    SetWindowTextA(GetDlgItem(h, IDC_H_STAGE), t);
}

// the name of the selected row of the stage picker, or NULL
static const char* SelStageName(HWND h)
{
    int s = bt_flt_orig(&g_flt[FL_STAGES], (int)SendMessageA(GetDlgItem(h, IDC_PS_LIST), LB_GETCURSEL, 0, 0));
    return (s >= 0 && s < g_st_n) ? g_st_name[s] : NULL;
}
static const char* SelStage(HWND h) { return SelStageName(h); }

typedef struct { const char* key; int id; const char* fmt; } ValDef;
static const ValDef VALDEFS[] = {
    { "order",   IDC_H_MODE,    "Order: %s >" },
    { "taskact", IDC_H_ACT,     "Task activity: %s >" },
    { "activity", IDC_H_ACTIV,  "Activity: %s >" },
    { "item",    IDC_H_ITEM,    "Item: %s >" },
    { "aimact",  IDC_AIM_ACT,   "Aim activity: %s >" },
    { "trig",    IDC_C_TRIG,    "Trigger: %s >" },
    { "takes",   IDC_C_REPL,    "Takes over: %s >" },
    { "char",    IDC_E_CHAR,    "Character: %s >" },
    { "hub",     IDC_L_HUBNEXT, "Hub: %s >" },
    { "lifeblk", IDC_L_BLKNEXT, "Block: %s >" },
    { "lifeblkon", IDC_L_BLKTOG, "Follows it: %s" },
    { "chainn",  IDC_H_CADD,    "Add to this + %s later in chain" },
    { "chainn",  IDC_H_CREM,    "Remove from this + %s later" },
    { "chainn",  IDC_H_CTASK,   "Copy tasks -> %s later" },
    { "marked",  IDC_H_MARK,    "Mark block (src: %s)" },
    { "hubmarked", IDC_H_HMARK, "Mark hub (src: %s)" },
    { "hub",     IDC_PL_CURHUB, "HUB: %s" },
};

static void ApplyValues(HWND h, const char* txt)
{
    char val[COUNT(VALDEFS)][96];
    for (int i = 0; i < COUNT(VALDEFS); i++) strcpy(val[i], "-");
    const char* p = txt;
    while (*p) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[200];
        if (len > sizeof(line) - 1) len = sizeof(line) - 1;
        memcpy(line, p, len); line[len] = 0;
        if (len && line[len - 1] == '\r') line[len - 1] = 0;
        char* b = strchr(line, '|');
        if (b) {
            *b = 0;
            for (int i = 0; i < COUNT(VALDEFS); i++)
                if (!strcmp(line, VALDEFS[i].key)) { strncpy(val[i], b + 1, 40); val[i][40] = 0; }
        }
        if (!e) break;
        p = e + 1;
    }
    for (int i = 0; i < COUNT(VALDEFS); i++) {
        char t[200];
        _snprintf(t, sizeof(t), VALDEFS[i].fmt, val[i]);
        t[sizeof(t) - 1] = 0;
        SetWindowTextA(GetDlgItem(h, VALDEFS[i].id), t);
    }
}

// toast history: the last 3 toasts, newest first (one line each, drawn as 3 lines: newest bright, older dimmer)
static void PushToast(HWND h, const char* txt)
{
    if (!txt || !txt[0]) return;
    char one[200];
    strncpy(one, txt, sizeof(one) - 1); one[sizeof(one) - 1] = 0;
    for (char* q = one; *q; q++) if (*q == '\n' || *q == '\r') *q = ' ';
    if (g_toast_n && !strcmp(g_toasts[0], one)) return;
    for (int i = 2; i > 0; i--) memcpy(g_toasts[i], g_toasts[i - 1], sizeof(g_toasts[0]));
    strcpy(g_toasts[0], one);
    if (g_toast_n < 3) g_toast_n++;
    InvalidateRect(GetDlgItem(h, IDC_TOAST), NULL, FALSE);
}

// toast lines: newest bright green, older ones dimmer
static void DrawToasts(const DRAWITEMSTRUCT* di)
{
    HDC dc = di->hDC; RECT r = di->rcItem;
    bt_fill(dc, &r, BT_BG);
    SetBkMode(dc, TRANSPARENT);
    HFONT old = (HFONT)SelectObject(dc, g_font);
    int lh = S(15);
    static const COLORREF col[3] = { RGB(150, 230, 170), RGB(110, 165, 125), RGB(78, 112, 88) };
    for (int i = 0; i < 3; i++) {
        if (i >= g_toast_n) break;
        RECT t = { r.left + S(2), r.top + S(2) + lh * i, r.right - S(2), r.top + S(2) + lh * (i + 1) };
        SetTextColor(di->hDC, col[i]);
        DrawTextA(dc, g_toasts[i], -1, &t, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(dc, old);
}

// AIMING AT box: 2 bold gold lines on a panel
static void DrawAim(const DRAWITEMSTRUCT* di)
{
    HDC dc = di->hDC; RECT r = di->rcItem;
    char t[600] = { 0 };
    GetWindowTextA(di->hwndItem, t, sizeof(t) - 1);
    bt_fill(dc, &r, RGB(36, 38, 48));
    RECT bar = { r.left, r.top, r.left + S(3), r.bottom };
    bt_fill(dc, &bar, BT_GOLD);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 214, 120));
    HFONT old = (HFONT)SelectObject(dc, g_fontBold);
    RECT tr = { r.left + S(10), r.top + S(2), r.right - S(6), r.bottom - S(2) };
    DrawTextA(dc, t, -1, &tr, DT_WORDBREAK | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

// ---------------------------------------------------------------------------
// Window procedure
// ---------------------------------------------------------------------------
static LRESULT CALLBACK NpcPaletteProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        bak_statusbar_create(hwnd, g_hi, BAK_ID_STATUSBAR);
        { HWND t = Scaled(CreateWindowA("STATIC", "bakNPC Director", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd, (HMENU)IDC_TITLE, g_hi, NULL));
          if (t && g_fontTitle) SendMessageA(t, WM_SETFONT, (WPARAM)g_fontTitle, TRUE); }
        Btn(hwnd, "Map Editor", IDC_OPEN_MAP);
        Btn(hwnd, "Undo: nothing", IDC_UNDO);
        Cap(hwnd, "AIMING AT: (look at something in the world)", IDC_AIM);
        Btn(hwnd, "Next target >", IDC_AIM_NEXT);
        Btn(hwnd, "Lock target", IDC_AIM_LOCK);
        Btn(hwnd, "Aim activity: - >", IDC_AIM_ACT);
        Btn(hwnd, "Furniture on/off", IDC_AIM_FURN);
        Cap(hwnd, "", IDC_TOAST);
        Btn(hwnd, "PERSON", IDC_WS_PERSON);
        Btn(hwnd, "PLACES", IDC_WS_PLACES);
        Btn(hwnd, "STORY", IDC_WS_STORY);
        Btn(hwnd, "TOOLS", IDC_WS_TOOLS);
        Btn(hwnd, "", IDC_SUB0);
        Btn(hwnd, "", IDC_SUB1);
        Btn(hwnd, "", IDC_SUB2);
        Btn(hwnd, "", IDC_SUB3);

        // PEOPLE
        Cap(hwnd, "New person at crosshair", IDC_P_LBL_NEW);
        Btn(hwnd, "Guard", IDC_P_GUARD);
        Btn(hwnd, "Artisan", IDC_P_ARTISAN);
        Btn(hwnd, "Villager", IDC_P_VILLAGER);
        Btn(hwnd, "Noble", IDC_P_NOBLE);
        Btn(hwnd, "Bandit", IDC_P_BANDIT);
        Btn(hwnd, "Copy villager", IDC_P_COPY);
        Cap(hwnd, "New child at crosshair", IDC_P_LBL_KID);
        Btn(hwnd, "- 1 year", IDC_P_KID_MINUS);
        { char t[32]; _snprintf(t, sizeof(t) - 1, "Age %d", g_kidAge); t[sizeof(t) - 1] = 0; Btn(hwnd, t, IDC_P_KID_AGE); }
        Btn(hwnd, "+ 1 year", IDC_P_KID_PLUS);
        Btn(hwnd, "Spawn boy", IDC_P_KID_BOY);
        Btn(hwnd, "Spawn girl", IDC_P_KID_GIRL);
        List(hwnd, IDC_P_ROSTER);
        Card(hwnd, "Select a person in the list above.", IDC_P_CARD);
        Btn(hwnd, "Send to crosshair", IDC_P_SEND);
        Btn(hwnd, "Follow me", IDC_P_FOLLOW);
        Btn(hwnd, "Stay here", IDC_P_STAY);
        Btn(hwnd, "Back to his life", IDC_P_LIVE);
        BtnD(hwnd, "Remove", IDC_P_REMOVE);
        Btn(hwnd, "Bring to me", IDC_P_BRING);
        BtnD(hwnd, "Remove ALL", IDC_P_REMOVEALL);
        Lbl(hwnd, "Send / Follow / Stay / Bring are orders on top of his life; 'Back to his life' ends them.\r\nCopy villager = new person with the day of the aimed (or LIFE-picked) villager.\r\nNew child: pick the age (4-17), then Spawn boy / Spawn girl. Children cannot be hurt and do not sit, sleep or work.", IDC_P_HELP);

        // HUBS
        Edt(hwnd, "Garrison", IDC_H_NAME);
        Btn(hwnd, "Create hub", IDC_H_CREATE);
        BtnD(hwnd, "Delete hub", IDC_H_DELETE);
        List(hwnd, IDC_H_LIST);
        Cap(hwnd, "Day plan - time blocks", IDC_H_LBL_SLOTS);
        List(hwnd, IDC_H_SLOTS);
        Btn(hwnd, "+ Block", IDC_H_S_ADD);
        BtnD(hwnd, "Delete", IDC_H_S_DEL);
        Btn(hwnd, "Rename block", IDC_H_S_REN);
        Btn(hwnd, "Start -", IDC_H_S_FROMM);
        Btn(hwnd, "Start +", IDC_H_S_FROMP);
        Btn(hwnd, "End -", IDC_H_S_TOM);
        Btn(hwnd, "End +", IDC_H_S_TOP);
        Btn(hwnd, "Order: - >", IDC_H_MODE);
        Cap(hwnd, "Tasks of the block", IDC_H_LBL_LINKS);
        List(hwnd, IDC_H_LINKS);
        Btn(hwnd, "+ Aimed object/spot", IDC_H_LINK);
        Btn(hwnd, "+ Patrol point here", IDC_H_POST);
        Btn(hwnd, "+ Emote here...", IDC_H_EMOTE);
        Btn(hwnd, "Guard Duty...", IDC_H_DUTY);
        BtnD(hwnd, "Remove task", IDC_H_UNLINK);
        Btn(hwnd, "Up", IDC_H_UP);
        Btn(hwnd, "Down", IDC_H_DOWN);
        Btn(hwnd, "Task activity: - >", IDC_H_ACT);
        Btn(hwnd, "Activity: - >", IDC_H_ACTIV);
        Btn(hwnd, "Item: - >", IDC_H_ITEM);
        Btn(hwnd, "Stay -", IDC_H_DWELLM);
        Btn(hwnd, "Stay +", IDC_H_DWELLP);
        Btn(hwnd, "Anim only", IDC_H_SIMPLE);
        Btn(hwnd, "Move to next block", IDC_H_SLOT);
        Btn(hwnd, "Only for selected person", IDC_H_OWNER);
        Btn(hwnd, "+ Add person to this", IDC_H_PEOPLE);
        Btn(hwnd, "Person: next task now", IDC_H_SKIP);
        Lbl(hwnd, "(select a task)", IDC_H_CAPL);
        Btn(hwnd, "Places -", IDC_H_CAPM);
        Btn(hwnd, "Places +", IDC_H_CAPP);
        Btn(hwnd, "Auto", IDC_H_CAPA);
        Cap(hwnd, "This task is in these blocks (click = tick / untick)", IDC_H_LBL_BLK);
        for (int bi = 0; bi < NBLK; bi++) Btn(hwnd, "-", IDC_H_BLK0 + bi);
        Btn(hwnd, "Link placed props: off", IDC_H_LINKPROP);
        Cap(hwnd, "Hubs", IDC_H_LBL_HUBS);
        Btn(hwnd, "Add to this + later in chain", IDC_H_CADD);
        BtnD(hwnd, "Remove from this + later", IDC_H_CREM);
        Btn(hwnd, "Copy tasks -> later", IDC_H_CTASK);
        Btn(hwnd, "Mark block (src: -)", IDC_H_MARK);
        Btn(hwnd, "Paste block tasks here", IDC_H_PASTE);
        Btn(hwnd, "Mark hub (src: -)", IDC_H_HMARK);
        Btn(hwnd, "Paste whole hub here", IDC_H_HPASTE);
        Card(hwnd, "", IDC_W_HDR);
        List(hwnd, IDC_W_LIST);
        Btn(hwnd, "Add selected person to hub", IDC_H_ADD);
        BtnD(hwnd, "Remove person from hub", IDC_H_REMOVE);
        Btn(hwnd, "Stage: (select a hub)", IDC_H_STAGE);
        Cap(hwnd, "Edit stage (dbl-click = preview)", IDC_PS_LBL);
        List(hwnd, IDC_PS_LIST);
        Btn(hwnd, "Preview selected", IDC_PS_PREVIEW);
        Btn(hwnd, "Back to story stage", IDC_PS_BACK);
        Btn(hwnd, "Bind hub to selected", IDC_PS_BIND);
        BtnD(hwnd, "Unbind (always on)", IDC_PS_UNBIND);
        Scaled(CreateWindowA("STATIC", "HUB: -", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd, (HMENU)IDC_PL_CURHUB, g_hi, NULL));
        Edt(hwnd, "Work", IDC_H_BLOCKNAME);

        // ANIMS
        Cap(hwnd, "Task animations (dbl-click = play)", IDC_A_LBL);
        Edt(hwnd, "", IDC_A_SEARCH);
        List(hwnd, IDC_A_CAT);
        List(hwnd, IDC_A_LIST);
        Btn(hwnd, "Play on selected person", IDC_A_PLAY);
        Btn(hwnd, "Stop (back to his day)", IDC_A_STOP);
        Btn(hwnd, "Use for selected task (TASKS)", IDC_A_TASK);
        Btn(hwnd, "Task: back to its activity", IDC_A_CLEAR);
        Lbl(hwnd, "Try with Play, then pick a task on TASKS and press Use for selected task. Posts face the way you looked when placing them.", IDC_A_HELP);

        // EDIT NPC
        Lbl(hwnd, "", IDC_E_CARD);
        Cap(hwnd, "Role & faction (respawns him, keeps gear)", IDC_E_LBL_ROLE);
        Btn(hwnd, "Guard", IDC_E_R_GUARD);
        Btn(hwnd, "Artisan", IDC_E_R_ARTISAN);
        Btn(hwnd, "Villager", IDC_E_R_VILLAGER);
        Btn(hwnd, "Noble", IDC_E_R_NOBLE);
        Btn(hwnd, "Bandit (hostile)", IDC_E_R_BANDIT);
        Btn(hwnd, "> Outfits <", IDC_E_M_OUTFIT);
        Btn(hwnd, "Weapons", IDC_E_M_WEAPON);
        Edt(hwnd, "", IDC_E_SEARCH);
        List(hwnd, IDC_E_LIST);
        Btn(hwnd, "Wear selected outfit", IDC_E_APPLY);
        BtnD(hwnd, "Remove all items", IDC_E_STRIP);
        Btn(hwnd, "Immortal on/off", IDC_E_IMMORTAL);
        Lbl(hwnd, "Search: soldier, lipa, noble, bandit, peasant, monk / sword, halberd, bow. Double-click = apply. Gear is saved and re-applied after every load.", IDC_E_HELP);
        Lbl(hwnd, "1 Pick a block.  2 Aim, then + Aimed / + Patrol / + Emote.  3 Order: cycle, forth & back, random, stay.  4 Select a person, + Add person.\r\nLink placed props (HUBS): every usable you place in the Map Editor becomes a task of the selected hub.\r\nActivity = eat / drink / drunk / dance / cheer / play lute or flute with the right animation for his body, item in hand and marker; Item = what he holds (auto picks it).", IDC_H_HELP);

        // EDIT NPC: name
        Scaled(CreateWindowA("STATIC", "Name", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERYIMAGE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd, (HMENU)IDC_E_LBL_NAME, g_hi, NULL));
        Edt(hwnd, "", IDC_E_NAME);
        Btn(hwnd, "Set name", IDC_E_SETNAME);
        Btn(hwnd, "Character: - >", IDC_E_CHAR);

        // CASTS
        Edt(hwnd, "maleshov_arrival", IDC_C_NAME);
        Btn(hwnd, "New cast", IDC_C_NEW);
        BtnD(hwnd, "Delete cast", IDC_C_DEL);
        List(hwnd, IDC_C_LIST);
        Card(hwnd, "Make a cast: type a name, New cast, then add people.", IDC_C_CARD);
        Btn(hwnd, "Trigger: - >", IDC_C_TRIG);
        Btn(hwnd, "Fire now (test)", IDC_C_FIRE);
        Btn(hwnd, "Reset (this save)", IDC_C_RESET);
        Cap(hwnd, "Members", IDC_C_LBL);
        List(hwnd, IDC_C_MEMB);
        Btn(hwnd, "+ Add selected person", IDC_C_ADD);
        BtnD(hwnd, "Remove member", IDC_C_REMOVE);
        Btn(hwnd, "Takes over: - >", IDC_C_REPL);
        Lbl(hwnd, "Set up people and hubs first (one hub per stage). Trigger = when the cast appears (story flag / quest call). Takes over = the member replaces a scene NPC. Fire now = test in this save; Reset = remove it. Every change autosaves bak_casts.txt.", IDC_C_HELP);

        // LIFE
        Card(hwnd, "Select a person in the roster first.", IDC_L_CARD);
        Cap(hwnd, "Daily life", IDC_L_LBL_MODE);
        Btn(hwnd, "Custom hub only", IDC_L_M_HUB);
        Btn(hwnd, "Vanilla day only", IDC_L_M_VAN);
        Btn(hwnd, "Vanilla + hub tasks", IDC_L_M_MIX);
        Btn(hwnd, "Hub: - >", IDC_L_HUBNEXT);
        Btn(hwnd, "Join hub", IDC_L_JOIN);
        BtnD(hwnd, "Leave hub", IDC_L_LEAVE);
        Btn(hwnd, "Block: - >", IDC_L_BLKNEXT);
        Btn(hwnd, "Follows it: -", IDC_L_BLKTOG);
        Btn(hwnd, "All blocks", IDC_L_BLKALL);
        Btn(hwnd, "Back to his life", IDC_L_BACK);
        Cap(hwnd, "His day (HUB / VANILLA, > = now)", IDC_L_LBL_DAY);
        List(hwnd, IDC_L_DAY);
        Cap(hwnd, "Vanilla day sources (best first)", IDC_L_LBL_SRC);
        Btn(hwnd, "Scan villagers (150 m)", IDC_L_SCAN);
        Btn(hwnd, "Use aimed villager", IDC_L_AIMSRC);
        List(hwnd, IDC_L_SRC);
        Btn(hwnd, "Spawn copy at crosshair", IDC_L_COPY);
        Btn(hwnd, "Give to selected person", IDC_L_GIVE);
        Lbl(hwnd, "Hub only = his hub blocks. Vanilla only = the picked villager's day. Vanilla + hub = villager's day plus hub tasks in blocks that have some for him; 'Block >' + 'Follows it' pick which blocks (by name, in all his hubs) - the others are his vanilla day. Pick a FULL DAY source - NO DAY people just stand.", IDC_L_HELP);

        // STAGES
        Card(hwnd, "Select a person in the roster (PERSON) or in the list at the bottom to plan his stages.", IDC_S_CARD);
        Btn(hwnd, "Follows: MAP STAGES  (click: quest steps)", IDC_S_TRACK);
        Cap(hwnd, "1  Stage -> what he does", IDC_S_LBL_ROWS);
        List(hwnd, IDC_S_ROWS);
        Cap(hwnd, "2  Connect to (dbl-click = link)", IDC_S_LBL_CH);
        List(hwnd, IDC_S_CHOICES);
        Btn(hwnd, "Link", IDC_S_LINK);
        Btn(hwnd, "Link, then next stage", IDC_S_NEXT);
        BtnD(hwnd, "Remove link", IDC_S_UNLINK);
        Btn(hwnd, "Use his life now for this stage", IDC_S_TAKE);
        BtnD(hwnd, "Clear all his links", IDC_S_CLEAR);
        Cap(hwnd, "Everyone's stage links", IDC_S_LBL_ALL);
        List(hwnd, IDC_S_ALL);
        Lbl(hwnd, "DEFAULT holds before his first link and when no stage runs. Links autosave (bak_npcs.txt / casts). A stage link beats the hub's own stage setting. LIFE buttons on a planned person change the link of the running stage.", IDC_S_HELP);

        // TESTS
        Btn(hwnd, "Scan furniture", IDC_T_FURN);
        Btn(hwnd, "Clone aimed", IDC_T_CLONE);
        Btn(hwnd, "Use aimed", IDC_T_USE);
        Btn(hwnd, "Probe hubs", IDC_T_HUB);
        Btn(hwnd, "Spawn @vanilla hub", IDC_T_VH);
        Btn(hwnd, "Spawn @probe hub", IDC_T_PH);
        Btn(hwnd, "Spawn var-name", IDC_T_VAR);
        BtnD(hwnd, "Clear tests", IDC_T_CLEAR);
        Btn(hwnd, "Day sources here", IDC_T_NSCAN);
        Btn(hwnd, "Copy vanilla life", IDC_T_NCOPY);
        Btn(hwnd, "Give vanilla life", IDC_T_NGIVE);
        Btn(hwnd, "Copy links (E2)", IDC_T_NLINKS);
        Lbl(hwnd, "Probes. Everyday vanilla-life actions: PERSON > LIFE and ORDERS. Results below and in kcd.log ([BAK_NPC]).", IDC_T_HELP);
        List(hwnd, IDC_T_LIST);
        Cap(hwnd, "Story stage (game) vs edit stage (preview)", IDC_T_LBL_STORY);
        Btn(hwnd, "Set story stage = edit stage   (press twice)", IDC_T_SETSTORY);
        Btn(hwnd, "Story auto", IDC_T_SM_AUTO);
        Btn(hwnd, "Story on", IDC_T_SM_ON);
        Btn(hwnd, "Story off", IDC_T_SM_OFF);
        Btn(hwnd, "Apply story now", IDC_T_SM_APPLY);
        Btn(hwnd, "Save roster", IDC_T_RSAVE);
        Btn(hwnd, "Load roster", IDC_T_RLOAD);
        Btn(hwnd, "Reload casts from file", IDC_T_CRELOAD);


        Cap(hwnd, "People", IDC_P_LBL_ROSTER);
        Cap(hwnd, "Casts", IDC_C_LBL_LIST);
        Cap(hwnd, "Hubs he is in (dbl-click = go to it)", IDC_W_LBL);
        Cap(hwnd, "Probes", IDC_T_LBL_PROBES);
        Cap(hwnd, "Roster / casts files", IDC_T_LBL_SAVE);
        for (int k = 0; k < FL_N; k++) {                 // filter boxes (on top of the caption rows), then wire the filter table
            HWND e = Edt(hwnd, "", FL_EDIT[k]);
            SendMessageA(e, EM_SETCUEBANNER, TRUE, (LPARAM)L"type to filter");
            g_flt[k].lb = GetDlgItem(hwnd, FL_LIST[k]); g_flt[k].ed = e; g_flt[k].f = g_font; g_flt[k].fb = g_fontBold; g_flt[k].q[0] = 0;
        }

        ApplyView(hwnd);
        SetTimer(hwnd, NPC_PALETTE_TIMER, 200, NULL);
        return 0;
    }

    case WM_PARENTNOTIFY:
        if (LOWORD(wp) == WM_LBUTTONDOWN) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            HWND c = ChildWindowFromPointEx(hwnd, pt, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
            if (IsEditCtl(c)) TypingOn(hwnd, c);
            else if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        }
        break;

    case WM_LBUTTONDOWN:
        if (g_typing) TypingOff(GetAncestor(g_typing, GA_ROOT));
        break;

    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && g_typing && GetAncestor(g_typing, GA_ROOT) == hwnd) {
            g_typing = NULL;
            LONG ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
            SetWindowLongA(hwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
            g_prevFg = NULL;
        }
        break;

    case WM_SIZE:
        LayoutNpcPalette(hwnd);
        return 0;

    case WM_GETMINMAXINFO: {
        // minimum height = what the current page needs with every list at its minimum (dry layout), never clipped
        int minH = S(NPC_MIN_H) + bak_statusbar_height(hwnd);
        if (GetDlgItem(hwnd, IDC_P_ROSTER)) {
            RECT wr, cr; GetWindowRect(hwnd, &wr); GetClientRect(hwnd, &cr);
            int need = LayoutBody(hwnd, 0, 1) + (wr.bottom - wr.top) - (cr.bottom - cr.top);
            if (need > minH) minH = need;
        }
        bt_minmax((MINMAXINFO*)lp, S(480), minH);
        return 0;
    }
    case WM_EXITSIZEMOVE:
        bt_ui_save("npc", hwnd);
        return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)lp;
        if (mi->CtlType == ODT_LISTBOX) { bt_measure(mi, S(20)); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)lp;
        if (di->CtlType == ODT_BUTTON) { bt_draw_button(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_LISTBOX) { bt_draw_list(di, g_font, g_fontBold); return TRUE; }
        if (di->CtlType == ODT_STATIC) {
            if (di->CtlID == IDC_TOAST) { DrawToasts(di); return TRUE; }
            if (di->CtlID == IDC_AIM) { DrawAim(di); return TRUE; }
            bt_draw_caption(di, g_font);
            return TRUE;
        }
        break;
    }

    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcA(hwnd, msg, wp, lp);
        if (hit == HTCLIENT) {
            POINT pt; pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            ScreenToClient(hwnd, &pt);
            if (pt.y < S(8) + bak_statusbar_height(hwnd) + S(30)) return HTCAPTION;
        }
        return hit;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORDLG: {
        HDC hdc = (HDC)wp;
        HWND c = (HWND)lp;
        int cid = c ? GetDlgCtrlID(c) : 0;
        if (IsCardCtl(c)) {                            // read-only multi-line panels
            SetTextColor(hdc, BT_TEXT); SetBkColor(hdc, BT_PANEL);
            return (LRESULT)g_fg_btn;
        }
        SetBkColor(hdc, BT_BG);
        if (cid == IDC_TITLE) SetTextColor(hdc, BT_GOLD_HI);
        else if (IsHelpCtl(cid)) SetTextColor(hdc, BT_DIM);
        else if (cid == IDC_PL_CURHUB) SetTextColor(hdc, BT_GOLD_HI);
        else SetTextColor(hdc, BT_TEXT);
        return (LRESULT)g_bg;
    }

    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, BT_TEXT);
        SetBkColor(hdc, BT_PANEL);
        return (LRESULT)g_fg_btn;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        if (code == EN_CHANGE) { int fk = FlOfEdit(id); if (fk >= 0) { bt_flt_edit_changed(&g_flt[fk]); return 0; } }
        if (id >= IDC_H_BLK0 && id < IDC_H_BLK0 + NBLK) {
            if (id - IDC_H_BLK0 < g_nblk) PutCmdF("bak_npc_task_block %s", g_blkId[id - IDC_H_BLK0]);
            return 0;
        }
        switch (id) {
        case IDC_OPEN_MAP:
            if (bak_core_dev_flag()) bak_palette_start();
            else PushToast(hwnd, "DevMode is off - Ctrl+Shift+F12");
            break;
        case IDC_WS_PERSON:  SetWs(hwnd, 0); break;
        case IDC_WS_PLACES:  SetWs(hwnd, 1); break;
        case IDC_WS_STORY:   SetWs(hwnd, 2); break;
        case IDC_WS_TOOLS:   SetWs(hwnd, 3); break;
        case IDC_SUB0:       SetSub(hwnd, 0); break;
        case IDC_SUB1:       SetSub(hwnd, 1); break;
        case IDC_SUB2:       SetSub(hwnd, 2); break;
        case IDC_SUB3:       SetSub(hwnd, 3); break;
        case IDC_PS_LIST:
            if (code == LBN_DBLCLK) { const char* n = SelStage(hwnd); if (n) PutCmdF("bak_npc_stage_preview %s", n); }
            break;
        case IDC_PS_PREVIEW: { const char* n = SelStage(hwnd); if (n) PutCmdF("bak_npc_stage_preview %s", n); else PushToast(hwnd, "Select a stage in the list first"); break; }
        case IDC_PS_BACK:    PutCmd("bak_npc_stage_back"); break;
        case IDC_PS_BIND:    { const char* n = SelStage(hwnd); if (n) PutCmdF("bak_npc_hub_stage_set %s", n); else PushToast(hwnd, "Select a stage in the list first"); break; }
        case IDC_PS_UNBIND:  PutCmd("bak_npc_hub_stage_set -"); break;
        case IDC_T_SETSTORY: PutCmd("bak_npc_stage_setstory"); break;
        case IDC_T_SM_AUTO:  PutCmd("bak_npc_storymode auto"); break;
        case IDC_T_SM_ON:    PutCmd("bak_npc_storymode on"); break;
        case IDC_T_SM_OFF:   PutCmd("bak_npc_storymode off"); break;
        case IDC_T_SM_APPLY: PutCmd("bak_npc_storymode apply"); break;
        case IDC_T_RSAVE:    PutCmd("bak_npc_save"); break;
        case IDC_T_RLOAD:    PutCmd("bak_npc_load"); break;
        case IDC_S_ROWS:     if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_S_ROWS); if (s >= 0) PutCmdF("bak_npc_plan_stage %d", s + 1); } break;
        case IDC_S_CHOICES:
            if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_S_CHOICES); if (s >= 0) PutCmdF("bak_npc_plan_choice %d", s + 1); }
            else if (code == LBN_DBLCLK) PutCmd("bak_npc_plan link");
            break;
        case IDC_S_ALL:      if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_S_ALL); if (s >= 0) PutCmdF("bak_npc_plan_person %d", s + 1); } break;
        case IDC_S_TRACK:    PutCmd("bak_npc_plan track"); break;
        case IDC_S_LINK:     PutCmd("bak_npc_plan link"); break;
        case IDC_S_NEXT:     PutCmd("bak_npc_plan next"); break;
        case IDC_S_UNLINK:   PutCmd("bak_npc_plan unlink"); break;
        case IDC_S_TAKE:     PutCmd("bak_npc_plan take"); break;
        case IDC_S_CLEAR:    PutCmd("bak_npc_plan clear"); break;
        case IDC_L_M_HUB:    PutCmd("bak_npc_life hub"); break;
        case IDC_L_M_VAN:    PutCmd("bak_npc_life vanilla"); break;
        case IDC_L_M_MIX:    PutCmd("bak_npc_life mixed"); break;
        case IDC_L_HUBNEXT:  PutCmd("bak_npc_life_hubnext"); break;
        case IDC_L_BLKNEXT:  PutCmd("bak_npc_life_blknext"); break;
        case IDC_L_BLKTOG:   PutCmd("bak_npc_life_blktog"); break;
        case IDC_L_BLKALL:   PutCmd("bak_npc_life_blkall"); break;
        case IDC_L_JOIN:     PutCmd("bak_npc_hub_add"); break;
        case IDC_L_LEAVE:    PutCmd("bak_npc_hub_remove"); break;
        case IDC_L_BACK:     PutCmd("bak_npc_back"); break;
        case IDC_L_SCAN:     PutCmd("bak_npc_src_scan"); break;
        case IDC_L_AIMSRC:   PutCmd("bak_npc_src_aim"); break;
        case IDC_L_SRC:      if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_L_SRC); if (s >= 0) PutCmdF("bak_npc_src_select %d", s + 1); } break;
        case IDC_L_COPY:     PutCmd("bak_npc_src_copy"); break;
        case IDC_L_GIVE:     PutCmd("bak_npc_src_give"); break;
        case IDC_E_SETNAME: {
            char name[96] = "";
            GetWindowTextA(GetDlgItem(hwnd, IDC_E_NAME), name, sizeof(name));
            CleanArg(name);
            PutCmdF("bak_npc_name %s", name);
            TypingOff(hwnd);
            break;
        }
        case IDC_E_CHAR:   PutCmd("bak_npc_char"); break;
        case IDC_C_NEW: {
            char name[64] = "";
            GetWindowTextA(GetDlgItem(hwnd, IDC_C_NAME), name, sizeof(name));
            CleanArg(name);
            PutCmdF("bak_npc_cast_new %s", name[0] ? name : "cast");
            TypingOff(hwnd);
            break;
        }
        case IDC_C_DEL:    PutCmd("bak_npc_cast_delete"); break;
        case IDC_C_LIST:   if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_C_LIST); if (s >= 0) PutCmdF("bak_npc_cast_select %d", s + 1); } break;
        case IDC_C_MEMB:   if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_C_MEMB); if (s >= 0) PutCmdF("bak_npc_cast_member %d", s + 1); } break;
        case IDC_C_TRIG:   PutCmd("bak_npc_cast_trigger"); break;
        case IDC_C_FIRE:   PutCmd("bak_npc_cast_fire"); break;
        case IDC_C_RESET:  PutCmd("bak_npc_cast_reset"); break;
        case IDC_C_ADD:    PutCmd("bak_npc_cast_add"); break;
        case IDC_C_REMOVE: PutCmd("bak_npc_cast_remove"); break;
        case IDC_C_REPL:   PutCmd("bak_npc_cast_replace"); break;
        case IDC_E_R_GUARD:    PutCmd("bak_npc_role guard"); break;
        case IDC_E_R_ARTISAN:  PutCmd("bak_npc_role artisan"); break;
        case IDC_E_R_VILLAGER: PutCmd("bak_npc_role villager"); break;
        case IDC_E_R_NOBLE:    PutCmd("bak_npc_role noble"); break;
        case IDC_E_R_BANDIT:   PutCmd("bak_npc_role bandit"); break;
        case IDC_E_M_OUTFIT:   g_edit_mode = 0; FillPresetList(hwnd); break;
        case IDC_E_M_WEAPON:   g_edit_mode = 1; FillPresetList(hwnd); break;
        case IDC_E_SEARCH:     if (code == EN_CHANGE) FillPresetList(hwnd); break;
        case IDC_E_LIST:       if (code == LBN_DBLCLK) ApplyPreset(hwnd); break;
        case IDC_E_APPLY:      ApplyPreset(hwnd); break;
        case IDC_E_STRIP:      PutCmd("bak_npc_strip"); break;
        case IDC_E_IMMORTAL:   PutCmd("bak_npc_immortal"); break;
        case IDC_H_STAGE:      PutCmd("bak_npc_hub_stage_mode"); break;
        case IDC_H_UP:         PutCmd("bak_npc_link_move -1"); break;
        case IDC_H_DOWN:       PutCmd("bak_npc_link_move 1"); break;
        case IDC_H_MODE:       PutCmd("bak_npc_slot_mode"); break;
        case IDC_H_SIMPLE:     PutCmd("bak_npc_task_simple"); break;
        case IDC_H_SKIP:       PutCmd("bak_npc_task_skip"); break;
        case IDC_A_SEARCH:     if (code == EN_CHANGE) FillAnimList(hwnd); break;
        case IDC_A_CAT:        if (code == LBN_SELCHANGE) FillAnimList(hwnd); break;
        case IDC_A_LIST:       if (code == LBN_DBLCLK) AnimCmd(hwnd, "bak_npc_anim_play"); break;
        case IDC_A_PLAY:       AnimCmd(hwnd, "bak_npc_anim_play"); break;
        case IDC_A_STOP:       PutCmd("bak_npc_anim_stop"); break;
        case IDC_A_TASK:       AnimCmd(hwnd, "bak_npc_anim_task"); break;
        case IDC_A_CLEAR:      PutCmd("bak_npc_anim_clear"); break;
        case IDC_H_DWELLM:     PutCmd("bak_npc_dwell -1"); break;
        case IDC_H_DWELLP:     PutCmd("bak_npc_dwell 1"); break;
        case IDC_AIM_NEXT:   PutCmd("bak_npc_aim_next"); break;
        case IDC_AIM_LOCK:   PutCmd("bak_npc_aim_lock"); break;
        case IDC_AIM_ACT:    PutCmd("bak_npc_act_next aim"); break;
        case IDC_AIM_FURN:   PutCmd("bak_npc_aim_furn"); break;

        // people
        case IDC_P_GUARD:    PutCmd("bak_npc_spawn guard"); break;
        case IDC_P_ARTISAN:  PutCmd("bak_npc_spawn artisan"); break;
        case IDC_P_VILLAGER: PutCmd("bak_npc_spawn villager"); break;
        case IDC_P_NOBLE:    PutCmd("bak_npc_spawn noble"); break;
        case IDC_P_BANDIT:   PutCmd("bak_npc_spawn bandit"); break;
        case IDC_P_ROSTER:   if (code == LBN_SELCHANGE) SelectRosterRow(hwnd); break;
        case IDC_P_SEND:     PutCmd("bak_npc_send"); break;
        case IDC_P_FOLLOW:   PutCmd("bak_npc_follow"); break;
        case IDC_P_STAY:     PutCmd("bak_npc_guard"); break;
        case IDC_P_LIVE:     PutCmd("bak_npc_back"); break;
        case IDC_P_COPY:     PutCmd("bak_npc_src_copy"); break;
        case IDC_P_KID_MINUS:
        case IDC_P_KID_PLUS:
        case IDC_P_KID_AGE:
        {
            // - / + step one year; the age button itself also steps up and wraps 17 -> 4
            if (id == IDC_P_KID_MINUS) g_kidAge = g_kidAge > KID_AGE_MIN ? g_kidAge - 1 : KID_AGE_MIN;
            else if (id == IDC_P_KID_PLUS) g_kidAge = g_kidAge < KID_AGE_MAX ? g_kidAge + 1 : KID_AGE_MAX;
            else g_kidAge = g_kidAge < KID_AGE_MAX ? g_kidAge + 1 : KID_AGE_MIN;
            char t[32]; _snprintf(t, sizeof(t) - 1, "Age %d", g_kidAge); t[sizeof(t) - 1] = 0;
            SetWindowTextA(GetDlgItem(hwnd, IDC_P_KID_AGE), t);
            InvalidateRect(GetDlgItem(hwnd, IDC_P_KID_AGE), NULL, FALSE);
            break;
        }
        case IDC_P_KID_BOY:  PutCmdF("bak_npc_spawn_child boy %d", g_kidAge); break;
        case IDC_P_KID_GIRL: PutCmdF("bak_npc_spawn_child girl %d", g_kidAge); break;
        case IDC_P_REMOVE:   PutCmd("bak_npc_dismiss"); break;
        case IDC_P_BRING:    PutCmd("bak_npc_bring"); break;
        case IDC_P_REMOVEALL: PutCmd("bak_npc_remove_all"); break;

        // hubs
        case IDC_H_CREATE: {
            char name[64] = "Hub";
            GetWindowTextA(GetDlgItem(hwnd, IDC_H_NAME), name, sizeof(name));
            for (char* q = name; *q; q++) if (*q == '|' || *q == '\'' || *q == '"') *q = ' ';
            PutCmdF("bak_npc_hub_new %s", name[0] ? name : "Hub");
            break;
        }
        case IDC_H_DELETE: PutCmd("bak_npc_hub_delete"); break;
        case IDC_H_LIST:   if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_H_LIST); if (s >= 0) PutCmdF("bak_npc_hub_select %d", s + 1); } break;
        case IDC_H_LINKS:  if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_H_LINKS); if (s >= 0) PutCmdF("bak_npc_link_select %d", s + 1); } break;
        case IDC_H_LINK:   PutCmd("bak_npc_task_add"); break;
        case IDC_H_SLOT:   PutCmd("bak_npc_hub_slot"); break;
        case IDC_H_CAPM:   PutCmd("bak_npc_task_cap -1"); break;
        case IDC_H_CAPP:   PutCmd("bak_npc_task_cap 1"); break;
        case IDC_H_CAPA:   PutCmd("bak_npc_task_cap auto"); break;
        case IDC_H_UNLINK: PutCmd("bak_npc_hub_unlink"); break;
        case IDC_H_OWNER:  PutCmd("bak_npc_hub_owner"); break;
        case IDC_H_PEOPLE: PutCmd("bak_npc_link_person"); break;
        case IDC_H_CADD:   PutCmd("bak_npc_chain_add"); break;
        case IDC_H_CREM:   PutCmd("bak_npc_chain_remove"); break;
        case IDC_H_CTASK:  PutCmd("bak_npc_chain_tasks"); break;
        case IDC_H_MARK:   PutCmd("bak_npc_block_mark"); break;
        case IDC_H_PASTE:  PutCmd("bak_npc_block_paste"); break;
        case IDC_H_HMARK:  PutCmd("bak_npc_hub_mark"); break;
        case IDC_H_HPASTE: PutCmd("bak_npc_hub_paste"); break;
        case IDC_UNDO:     PutCmd("bak_npc_undo"); break;
        case IDC_T_CRELOAD: PutCmd("bak_npc_casts_reload"); break;
        case IDC_W_LIST:
            if (code == LBN_DBLCLK) {
                int sel = SelIndex(hwnd, IDC_W_LIST);
                char row[512] = { 0 };
                if (sel >= 0 && SendMessageA(GetDlgItem(hwnd, IDC_W_LIST), LB_GETTEXT, sel, (LPARAM)row) > 0) {
                    char* bar = strstr(row, " | ");
                    if (bar) *bar = 0;
                    if (row[0] && row[0] != '(') {
                        PutCmdF("bak_npc_where_goto %s", row);
                        g_sub[1] = 0; ApplyView(hwnd);              // show it in PLACES / HUBS
                    }
                }
            }
            break;
        case IDC_H_ADD:    PutCmd("bak_npc_hub_add"); break;
        case IDC_H_REMOVE: PutCmd("bak_npc_hub_remove"); break;
        case IDC_H_POST:   PutCmd("bak_npc_patrol_point"); break;
        case IDC_H_EMOTE:  OpenEmotePicker(hwnd); break;
        case IDC_H_DUTY:   OpenDuty(hwnd); break;
        case IDC_H_LINKPROP: PutCmd("bak_npc_linkprop"); break;
        case IDC_H_ACT:    PutCmd("bak_npc_act_next link"); break;
        case IDC_H_ACTIV:  PutCmd("bak_npc_act_preset"); break;
        case IDC_H_ITEM:   PutCmd("bak_npc_task_item"); break;
        case IDC_H_SLOTS:  if (code == LBN_SELCHANGE) { int s = SelIndex(hwnd, IDC_H_SLOTS); if (s >= 0) PutCmdF("bak_npc_slot_select %d", s + 1); } break;
        case IDC_H_S_ADD:  PutCmd("bak_npc_slot_add"); break;
        case IDC_H_S_DEL:  PutCmd("bak_npc_slot_del"); break;
        case IDC_H_S_REN: {
            char name[64] = "";
            GetWindowTextA(GetDlgItem(hwnd, IDC_H_BLOCKNAME), name, sizeof(name));
            for (char* q = name; *q; q++) if (*q == '|' || *q == '\'' || *q == '"' || *q == ';') *q = ' ';
            PutCmdF("bak_npc_slot_rename %s", name[0] ? name : "Slot");
            TypingOff(hwnd);
            break;
        }
        case IDC_H_S_FROMM: PutCmd("bak_npc_slot_time from -1"); break;
        case IDC_H_S_FROMP: PutCmd("bak_npc_slot_time from 1"); break;
        case IDC_H_S_TOM:   PutCmd("bak_npc_slot_time to -1"); break;
        case IDC_H_S_TOP:   PutCmd("bak_npc_slot_time to 1"); break;

        // tests
        case IDC_T_FURN:   PutCmd("bak_npc_probe furniture"); break;
        case IDC_T_CLONE:  PutCmd("bak_npc_probe clone"); break;
        case IDC_T_USE:    PutCmd("bak_npc_send"); break;
        case IDC_T_HUB:    PutCmd("bak_npc_probe hub"); break;
        case IDC_T_VH:     PutCmd("bak_npc_probe spawn vhub"); break;
        case IDC_T_PH:     PutCmd("bak_npc_probe spawn phub"); break;
        case IDC_T_VAR:    PutCmd("bak_npc_probe spawn var"); break;
        case IDC_T_CLEAR:  PutCmd("bak_npc_probe clear"); break;
        case IDC_T_NSCAN:  PutCmd("bak_npc_native scan"); break;
        case IDC_T_NCOPY:  PutCmd("bak_npc_src_copy"); break;
        case IDC_T_NGIVE:  PutCmd("bak_npc_src_give"); break;
        case IDC_T_NLINKS: PutCmd("bak_npc_native links"); break;
        }
        return 0;
    }

    case WM_TIMER: {
        static int last[NPC_TEXT_SLOTS];
        static int lastInit = 0;
        if (!lastInit) { for (int k = 0; k < NPC_TEXT_SLOTS; k++) last[k] = -1; lastInit = 1; }
        for (int s = 0; s < NPC_TEXT_SLOTS; s++) {
            int rev = 0;
            const char* txt = bak_core_get_npc_text(s, &rev);
            if (rev == last[s] || !txt) continue;
            last[s] = rev;
            switch (s) {
            case TXT_AIM:    SetStaticText(GetDlgItem(hwnd, IDC_AIM), txt); break;
            case TXT_DUTY:   DutyApply(txt); break;
            case TXT_TOAST:
                PushToast(hwnd, txt);
                if (g_duty) SetStaticText(GetDlgItem(g_duty, IDC_GD_INFO), txt);
                if (g_emote) SetStaticText(GetDlgItem(g_emote, IDC_EP_INFO), txt);
                if (g_emote) LayoutEmote(g_emote);
                break;
            case TXT_STAGES: ApplyStageText(hwnd, txt); break;
            case TXT_VALS:   ApplyValues(hwnd, txt); break;
            case TXT_TASKCAP: MarkTaskCap(hwnd, txt); break;
            case TXT_WHERE:  FillList(GetDlgItem(hwnd, IDC_W_LIST), txt); break;
            case TXT_WHEREH: SetStaticText(GetDlgItem(hwnd, IDC_W_HDR), txt); g_relayout = 1; break;
            case TXT_UNDO:   { char b[160]; _snprintf(b, sizeof(b), "%s", txt); b[sizeof(b) - 1] = 0; SetWindowTextA(GetDlgItem(hwnd, IDC_UNDO), b); break; }
            case TXT_ANIMST:
                LoadAnims();
                EmoteApplyState(txt);
                if (g_emote) EmoteFillList(g_emote);
                break;
            case TXT_LINKARM: {
                char b[128];
                if (txt[0]) _snprintf(b, sizeof(b), "> Link props: %s <", txt);
                else        _snprintf(b, sizeof(b), "Link placed props: off");
                b[sizeof(b) - 1] = 0;
                SetWindowTextA(GetDlgItem(hwnd, IDC_H_LINKPROP), b);
                break;
            }
            case TXT_CARD:   SetStaticText(GetDlgItem(hwnd, IDC_P_CARD), txt); SetStaticText(GetDlgItem(hwnd, IDC_E_CARD), txt); g_relayout = 1; break;
            case TXT_ROSTER: FillList(GetDlgItem(hwnd, IDC_P_ROSTER), txt); break;
            case TXT_HUBS:   FillList(GetDlgItem(hwnd, IDC_H_LIST), txt); break;
            case TXT_LINKS:  FillList(GetDlgItem(hwnd, IDC_H_LINKS), txt); break;
            case TXT_TESTS:  FillList(GetDlgItem(hwnd, IDC_T_LIST), txt); break;
            case TXT_SLOTS:  FillList(GetDlgItem(hwnd, IDC_H_SLOTS), txt); break;
            case TXT_CASTS:  FillList(GetDlgItem(hwnd, IDC_C_LIST), txt); break;
            case TXT_CMEMB:  FillList(GetDlgItem(hwnd, IDC_C_MEMB), txt); break;
            case TXT_CCARD:  SetStaticText(GetDlgItem(hwnd, IDC_C_CARD), txt); g_relayout = 1; break;
            case TXT_LIFE:   SetStaticText(GetDlgItem(hwnd, IDC_L_CARD), txt); g_relayout = 1; break;
            case TXT_DAY:    FillList(GetDlgItem(hwnd, IDC_L_DAY), txt); break;
            case TXT_SRC:    FillList(GetDlgItem(hwnd, IDC_L_SRC), txt); break;
            case TXT_LIFEID: MarkLife(hwnd, txt); break;
            case TXT_PLAN:    SetStaticText(GetDlgItem(hwnd, IDC_S_CARD), txt); g_relayout = 1; break;
            case TXT_PROWS:   FillList(GetDlgItem(hwnd, IDC_S_ROWS), txt); break;
            case TXT_PCHOICE: FillList(GetDlgItem(hwnd, IDC_S_CHOICES), txt); break;
            case TXT_POVER:   FillList(GetDlgItem(hwnd, IDC_S_ALL), txt); break;
            case TXT_PTRACK:  MarkTrack(hwnd, txt); break;
            }
        }
        if (g_relayout) { g_relayout = 0; LayoutNpcPalette(hwnd); }
        return 0;
    }

    case WM_CLOSE:
        bt_ui_save("npc", hwnd);
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, NPC_PALETTE_TIMER);
        g_wnd = NULL;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Thread Entry & Export
// ---------------------------------------------------------------------------
static DWORD WINAPI NpcPaletteThread(LPVOID param)
{
    g_hi = (HINSTANCE)param;
    g_bg = CreateSolidBrush(BT_BG);
    g_fg_btn = CreateSolidBrush(BT_PANEL);

    // DPI scale
    HDC scdc = GetDC(NULL);
    if (scdc) {
        g_dpi = GetDeviceCaps(scdc, LOGPIXELSY);
        ReleaseDC(NULL, scdc);
        g_sc = (float)g_dpi / 96.0f;
    }
    g_font = bt_font(BT_PX_BODY, g_dpi, 0);
    g_fontBold = bt_font(BT_PX_BODY, g_dpi, 1);
    g_fontTitle = bt_font(BT_PX_TITLE, g_dpi, 1);
    g_aimBrush = CreateSolidBrush(RGB(28, 34, 48));

    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = NpcPaletteProc;
    wc.hInstance     = g_hi;
    wc.lpszClassName = "BakNpcPaletteClass";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_bg;
    RegisterClassExA(&wc);

    int W = S(680);
    int H = S(1000);
    int X = S(60);
    int Y = S(40);
    {   // default = roomy, but never bigger than the work area (a saved size in bak_ui.ini still wins below)
        RECT wa = { 0 };
        if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0)) {
            if (W > wa.right - wa.left - S(20)) W = wa.right - wa.left - S(20);
            if (H > wa.bottom - wa.top - S(20)) H = wa.bottom - wa.top - S(20);
            X = wa.left + S(60); Y = wa.top + S(10);
            if (X + W > wa.right) X = wa.right - W;
        }
    }
    bt_ui_load("npc", &X, &Y, &W, &H);              // size + position of the last session

    g_wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, "bakNPC - People & Hubs",
                            WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                            X, Y, W, H, NULL, NULL, g_hi, NULL);

    bak_core_note("palette_npc: window up hwnd=%p", (void*)g_wnd);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && g_typing && msg.hwnd == g_typing &&
            (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE)) {
            if (msg.wParam == VK_RETURN) {
                int id = GetDlgCtrlID(g_typing);
                int btn = id == IDC_E_NAME ? IDC_E_SETNAME : id == IDC_C_NAME ? IDC_C_NEW : id == IDC_H_NAME ? IDC_H_CREATE
                        : id == IDC_H_BLOCKNAME ? IDC_H_S_REN : 0;
                if (btn) SendMessageA(g_wnd, WM_COMMAND, MAKEWPARAM(btn, BN_CLICKED), (LPARAM)GetDlgItem(g_wnd, btn));
            }
            TypingOff(GetAncestor(g_typing, GA_ROOT));
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}

__declspec(dllexport) void bak_npc_palette_start(void)
{
    bak_core_note("palette_npc: start requested (existing hwnd=%p)", (void*)g_wnd);
    if (g_wnd) {
        ShowWindow(g_wnd, SW_SHOW);
        SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        return;
    }
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&NpcPaletteThread, &self);
    CloseHandle(CreateThread(NULL, 0, NpcPaletteThread, (LPVOID)self, 0, NULL));
}

__declspec(dllexport) void bak_npc_palette_toggle(void)
{
    if (g_wnd && IsWindowVisible(g_wnd)) {
        ShowWindow(g_wnd, SW_HIDE);
    } else {
        bak_npc_palette_start();
    }
}

__declspec(dllexport) void bak_npc_palette_close(void)
{
    if (g_emote && IsWindow(g_emote)) {
        ShowWindow(g_emote, SW_HIDE);                 // DevMode off closes the emote picker too
    }
    if (g_wnd && IsWindow(g_wnd)) {
        ShowWindow(g_wnd, SW_HIDE);
    }
}
