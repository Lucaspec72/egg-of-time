/* The Enhanced battle UI (battle_ui_v2.c): in a battle shown on one screen, the game's DS-mode battle menu is
 * rebuilt from the game's own data and art on a layer of their own, edge-anchored as the harness drew it
 * (tools/battle_ui_preview/v2). Nothing reads the bottom screen: the state and the numbers come from overlay
 * RAM, the frames, cursors, portraits and icons from the ROM's cells, the text in the game's message font, the
 * names from the .msg files. */
#ifndef EGG_BATTLE_UI_H
#define EGG_BATTLE_UI_H

#include <stdint.h>

/* The battle menu's states, from overlay-0 RAM. */
typedef enum { BUI_NONE, BUI_IDLE, BUI_COMMANDS, BUI_TECHS, BUI_ITEMS, BUI_TARGETS } BuiState;

/* A place of the layer that answers a tap. RUN presses L+R; BACK presses B; COMMAND: a command of the member
 * being commanded, bx its place in the column (0 Attack, 1 Tech, 2 Item): the game's cursor onto it, then A.
 * SWITCH: a ready member's card, one touch at (bx, by) of the bottom screen (as on the DS, it makes the member
 * the one commanded). TOUCH: a tap at (bx, by) of the bottom screen (a tech row, an item cell, a target),
 * lit: the one the game has chosen. */
enum { BUI_HIT_NONE, BUI_HIT_TOUCH, BUI_HIT_RUN, BUI_HIT_BACK, BUI_HIT_ENTRY, BUI_HIT_SWITCH, BUI_HIT_COMMAND , BUI_HIT_AUTO };
typedef struct BuiHit { short x0, y0, x1, y1; short action; short bx, by; char lit, arrow; } BuiHit;

/* A finger scrolling a list: offset follows it (up: the later entries), let go moving, it flings on and slows
 * down. A press that moved under BUI_DRAG_START rows is a tap. Zeroed before the first use; one update per
 * frame (down: the finger at row ly; ms: now). Returns 1 while the finger drags. (The shop/equipment lists and
 * the touch menu scroll with it.) */
enum { BUI_DRAG_START = 6 };
typedef struct BuiScroll {
    char down, dragging;
    float y, vel; /* the finger's last row; the list's speed (rows per ms, + later entries) */
    uint64_t t;
} BuiScroll;
int battle_ui_scroll(BuiScroll *s, float *offset, float max, int down, float ly, uint64_t ms);

/* The layer's size over a picture showing cw x ch pixels: those, or with zoom_ui (Zoomed out text at Original
 * size) 192 rows and the picture's ratio; never under the DS screen's 256 x 192. */
void bui2_size(int cw, int ch, int zoom_ui, int *w, int *h);
/* Composes the layer (w x h, ABGR, 0 = transparent) and returns the hits (at most max_hits); 0 and a clear
 * layer outside a battle menu (BUI_NONE). *state (when not NULL): the menu's state. */
int bui2_compose(uint32_t *layer, int w, int h, BuiHit *hits, int max_hits, BuiState *state);
/* The element at that point of the bottom screen is the one the game has chosen. */
int bui2_lit_at(int bx, int by);
/* A command tapped (0 Attack, 1 Tech, 2 Item): the game's cursor onto it; bui2_command_written says once it is
 * (for A to pick it). */
void bui2_command(int row);
int bui2_command_written(void);
/* Per-frame upkeep on the game thread (VBlank): the messages held at the top of the screen, pending writes. */
void bui2_vblank(void);
/* Per-frame state hunt (main thread, any layout): RAM + bottom-screen captures while a battle runs. */
void bui2_diag(const uint32_t *bottom);

#endif
