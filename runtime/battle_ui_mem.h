/* The Enhanced battle UI, rendered deterministically from game RAM.
 *
 * Unlike battle_ui.c, this module never reads the bottom screen. State, cursors, counts and
 * contents come from the game's own memory; labels come from bui_name() (ROM text in the port,
 * sample data in the PC harness). Boxes are drawn with ui_panel_in so they exist on every frame.
 *
 * The input contract is unchanged: BuiHit rectangles are handed to display.c/main.c, where a
 * command tap writes COMMAND_CUR and injects A, an entry tap writes TOP/CUR and injects a touch.
 */
#ifndef EGG_BATTLE_UI_MEM_H
#define EGG_BATTLE_UI_MEM_H

#include <stddef.h>
#include <stdint.h>

#include "battle_ui.h"

enum { BUI_NAME_ITEM, BUI_NAME_TECH, BUI_NAME_TARGET, BUI_NAME_MEMBER };
/* A label for ordinal `index` (an inventory ordinal, a tech row, an enemy or a party slot).
 * Implemented by battle_ui_names.c in the port; the PC harness supplies sample names. */
void bui_name(int kind, int index, char *buf, size_t n);

/* Render the battle UI into a w x h ABGR8888 layer (0 = transparent). Returns the number of
 * hits written; 0 and a clear layer outside a battle. *state receives the RAM-derived state. */
int bui_mem_compose(uint32_t *layer, int w, int h, BuiHit *hits, int max_hits, BuiState *state);

/* The RAM-derived state, usable on its own (no rendering). */
BuiState bui_mem_state(void);

/* Optional art source: the game's 256x192 bottom screen, used ONLY as a read-only atlas for
 * the 16x16 portraits and the run glyph, at fixed source rectangles selected by RAM indices.
 * It never scans, detects or interprets those pixels. NULL (the default) draws the portraits
 * itself; the corner layout, text and gauges are ours either way. */
void bui_mem_set_art(const uint32_t *bottom);

#endif
