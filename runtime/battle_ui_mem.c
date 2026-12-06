/* The Enhanced battle UI, drawn from game RAM only (see battle_ui_mem.h).
 *
 * The layer is a wide landscape picture (the harness uses 341x192). Its middle is left black:
 * the battle action lives there. Only four corners are occupied:
 *   top-left     a small square run/help icon and a long message bar
 *   bottom-left  the party cards (portrait, PW/PM values, blue HP gauge)
 *   bottom-right the three command buttons, or a compact three-row list, and Back
 *
 * No read of the bottom screen decides anything: state, acting member, cursors, counts, HP/MP
 * and the inventory all come from the emulated game's memory. The game's own names are looked
 * up by bui_name(); in the PC harness that function returns sample labels. bui_mem_set_art()
 * is an OPTIONAL art source: when supplied, only the 16x16 portraits and the run glyph are
 * copied from fixed DS rectangles; all geometry, text and gauges are drawn by us.
 */
#include <stdio.h>
#include <string.h>

#include "rt.h"
#include "dispatch.h"

#include "battle_ui_mem.h"
#include "ui_font.h"
#include "ui_panel.h"
#include "ui_text.h"

/* ov000 BSS: the authoritative menu state (see BATTLE_HOOKS.md). */
#define BU_WON    GAME_ADDR(0x02119520u, 0x02119540u)
#define BU_ACTIVE GAME_ADDR(0x0211afb8u, 0x0211afd8u)
#define BU_SLOT   GAME_ADDR(0x0211af6bu, 0x0211af8bu)
#define BU_TARGET GAME_ADDR(0x0211af89u, 0x0211afa9u)
#define BU_LIST   GAME_ADDR(0x0211af71u, 0x0211af91u)
#define COMMAND_CUR GAME_ADDR(0x0211af72u, 0x0211af92u)
#define TECH_ROW    GAME_ADDR(0x0211af75u, 0x0211af95u)
#define TECH_TOP    GAME_ADDR(0x0211af7eu, 0x0211af9eu)
#define TECH_COUNT  GAME_ADDR(0x0211b0a2u, 0x0211b0c2u)
#define ITEM_CUR    GAME_ADDR(0x0211af7bu, 0x0211af9bu)
#define ITEM_TOP    GAME_ADDR(0x0211af7cu, 0x0211af9cu)
#define TARGET_CUR  GAME_ADDR(0x0211af93u, 0x0211afb3u)
#define INVENTORY   GAME_ADDR(0x02072fc0u, 0x02072fe0u) /* u16 id, u16 count */
#define STATS       GAME_ADDR(0x0207291cu, 0x0207293cu) /* +0 maxHP, +2 HP, +4 maxMP, +6 MP */
#define PARTY       (STATS - 0x20u)                     /* character ids, 0x80 empty */
#define ENEMIES     GAME_ADDR(0x02119c00u, 0x02119c20u) /* 0x80 stride; HP at +3 (unaligned u16) */

/* Fixed source rectangles on the DS bottom screen (256x192) for the OPTIONAL art atlas.
 * Selected by RAM indices, never detected by their pixels. */
enum { DS_W = 256, DS_H = 192 };
#define DS_PANEL_X(m) (8 + 84 * (m))       /* 8 / 92 / 176 */

static const uint32_t *art;
void bui_mem_set_art(const uint32_t *bottom) { art = bottom; }

/* Copy one fixed art cell into the layer, cropped to the destination. Nonzero art pixels
 * only: the cell never punches a hole in what we drew underneath. */
static void art_cell(uint32_t *l, int w, int h, int sx, int sy, int sw, int sh, int dx, int dy) {
    if (!art) return;
    for (int y = 0; y < sh; y++) {
        int Y = dy + y;
        if (Y < 0 || Y >= h || sy + y < 0 || sy + y >= DS_H) continue;
        for (int x = 0; x < sw; x++) {
            int X = dx + x;
            if (X < 0 || X >= w || sx + x < 0 || sx + x >= DS_W) continue;
            uint32_t p = art[(sy + y) * DS_W + sx + x];
            if (p) l[Y * w + X] = p;
        }
    }
}

/* Corner geometry. Everything else on the layer stays black. */
enum {
    M = 6,
    RUN_S = 26,                       /* top-left square run/help icon */
    HELP_GAP = 3, HELP_W = 210, HELP_H = 24,
    PARTY_W = 110, PARTY_H = 30, PARTY_GAP = 2,
    PORTRAIT = 16,
    CMD_W = 84, CMD_H = 18, CMD_GAP = 3,   /* three wide, short buttons bottom-right */
    LIST_ROWS = 3, BACK_W = 48, BACK_H = 14, BACK_GAP = 2
};
#define UI_BLUE ui_rgb(56, 126, 214)  /* the party panel's HP gauge */

BuiState bui_mem_state(void) {
    if (!rt_overlay_resident(3) || rt_r8(BU_WON)) return BUI_NONE;
    if (rt_r8(BU_ACTIVE) != 3 || rt_r8(BU_SLOT) == 0xFF) return BUI_IDLE;
    if (rt_r8(BU_TARGET)) return BUI_TARGETS;
    int list = (int)rt_r8(BU_LIST);
    if (list == 1) return BUI_TECHS;
    if (list == 2) return BUI_ITEMS;
    return BUI_COMMANDS;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void add_hit(BuiHit *hits, int *n, int max, int x0, int y0, int x1, int y1,
                    int action, int bx, int by, int lit) {
    if (*n >= max) return;
    BuiHit *h = &hits[(*n)++];
    h->x0 = (short)x0, h->y0 = (short)y0, h->x1 = (short)x1, h->y1 = (short)y1;
    h->action = (short)action, h->bx = (short)bx, h->by = (short)by;
    h->lit = (char)lit, h->arrow = 0;
}

static void fill(uint32_t *l, int w, int h, int x, int y, int bw, int bh, uint32_t color) {
    int x0 = clampi(x, 0, w), y0 = clampi(y, 0, h);
    int x1 = clampi(x + bw, 0, w), y1 = clampi(y + bh, 0, h);
    for (int Y = y0; Y < y1; Y++)
        for (int X = x0; X < x1; X++) l[Y * w + X] = color;
}

static void frame(uint32_t *l, int w, int h, int x, int y, int bw, int bh) {
    /* ui_frame_in is unclipped; keep the box inside the layer. */
    if (x < 0 || y < 0 || x + bw > w || y + bh > h) return;
    ui_frame_in(l, w, (UiRect){x, y, bw, bh}, UI_TEAL);
}

/* A button/card: the panel is always drawn, never conditional on the game's pixels. */
static void box(uint32_t *l, int w, int h, int x, int y, int bw, int bh, int lit, BuiHit *hits,
                int *n, int max, int action, int bx, int by) {
    if (x < 0 || y < 0 || x + bw > w || y + bh > h) return;
    UiRect r = {x, y, bw, bh};
    ui_panel_in(l, w, r, lit ? &UI_BUTTON_LIT : &UI_BUTTON);
    if (lit) frame(l, w, h, x, y, bw, bh);
    if (hits) add_hit(hits, n, max, x, y, x + bw, y + bh, action, bx, by, lit);
}

static void label(uint32_t *l, int w, const char *s, int x, int y, uint32_t color) {
    ui_draw_text_in(l, w, s, x, y, color);
}

static void center_label(uint32_t *l, int w, int x, int y, int bw, const char *s, uint32_t color) {
    int tw = ui_text_width(s);
    label(l, w, s, x + (bw - tw) / 2, y, color);
}

static int usable_item_slot(int ordinal) {
    uint32_t base = INVENTORY;
    int seen = 0;
    for (int i = 0; i < 32; i++) {
        uint32_t id = rt_r16(base + (uint32_t)i * 4);
        uint32_t qty = rt_r16(base + (uint32_t)i * 4 + 2);
        if ((id >> 8) != 0x40 || !qty) continue;
        if (seen++ == ordinal) return i;
    }
    return -1;
}

static int item_count(void) {
    int n = 0;
    while (n < 32 && usable_item_slot(n) >= 0) n++;
    return n;
}

static int tech_count(int slot) {
    int n = (int)rt_r8(TECH_COUNT + (uint32_t)slot);
    return n > 0 && n <= 24 ? n : 0;
}

static int target_count(void) {
    int n = 0;
    for (int i = 0; i < 8; i++) {
        uint32_t a = ENEMIES + (uint32_t)i * 0x80 + 3;
        uint32_t hp = rt_r8(a) | ((uint32_t)rt_r8(a + 1) << 8);
        if (hp) n++;
    }
    return n;
}

/* The party as the game lists it: slot i's character id and stats are at PARTY[i] / STATS[i]. */
static int party_members(int *slots, int max) {
    int n = 0;
    for (int i = 0; i < 3 && n < max; i++) {
        uint32_t ch = rt_r8(PARTY + (uint32_t)i);
        if (ch == 0x80) continue;
        slots[n++] = i;
    }
    return n;
}

static void draw_portrait(uint32_t *l, int w, int h, int x, int y, int slot) {
    static const uint32_t faces[] = {0xFFC86830u, 0xFFE0A860u, 0xFF8060A0u};
    fill(l, w, h, x, y, PORTRAIT, PORTRAIT, ui_rgb(28, 32, 40));
    fill(l, w, h, x + 2, y + 2, PORTRAIT - 4, PORTRAIT - 4, faces[slot % 3]);
    fill(l, w, h, x + 4, y + 6, 3, 2, ui_rgb(16, 18, 22));
    fill(l, w, h, x + 9, y + 6, 3, 2, ui_rgb(16, 18, 22));
    fill(l, w, h, x + 5, y + 11, 6, 1, ui_rgb(90, 50, 40));
}

/* Top-left: the square run/help icon and the long message bar. */
static void draw_run_and_help(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max, BuiState st) {
    int x = M, y = M;
    box(l, w, h, x, y, RUN_S, RUN_S, 0, hits, n, max, BUI_HIT_RUN, 0, 0);
    art_cell(l, w, h, 0, 166, RUN_S, 24, x, y + 1);
    center_label(l, w, x, y + 8, RUN_S, "L+R", UI_WHITE);

    int bx = x + RUN_S + HELP_GAP;
    ui_panel_in(l, w, (UiRect){bx, y, HELP_W, HELP_H}, &UI_BAR);

    int slot = (int)rt_r8(BU_SLOT);
    if (slot < 0 || slot > 2) slot = 0;
    char name[32], msg[80];
    unsigned hp, maxhp;
    if (st == BUI_TARGETS) {
        int cur = clampi((int)rt_r8(TARGET_CUR), 0, 7);
        bui_name(BUI_NAME_TARGET, cur, name, sizeof name);
        uint32_t a = ENEMIES + (uint32_t)cur * 0x80 + 3;
        hp = rt_r8(a) | ((uint32_t)rt_r8(a + 1) << 8);
        maxhp = hp;
    } else {
        uint32_t s = STATS + (uint32_t)slot * 0x60;
        bui_name(BUI_NAME_MEMBER, slot, name, sizeof name);
        hp = rt_r16(s + 2);
        maxhp = rt_r16(s);
    }
    snprintf(msg, sizeof msg, "%s PV %u/%u", name, hp, maxhp);
    label(l, w, msg, bx + 5, y + 8, UI_WHITE);
}

/* Bottom-left: wide cards, portrait + two value lines + blue gauge. No group box. */
static void draw_party(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max) {
    int slots[3], nm = party_members(slots, 3);
    int acting = (int)rt_r8(BU_SLOT);
    int total = nm * PARTY_H + (nm - 1) * PARTY_GAP;
    for (int k = 0; k < nm; k++) {
        uint32_t s = STATS + (uint32_t)slots[k] * 0x60;
        unsigned hp = rt_r16(s + 2), maxhp = rt_r16(s), mp = rt_r16(s + 6), maxmp = rt_r16(s + 4);
        int y = h - M - total + k * (PARTY_H + PARTY_GAP);
        int lit = slots[k] == acting;
        box(l, w, h, M, y, PARTY_W, PARTY_H, lit, hits, n, max, BUI_HIT_SWITCH, slots[k], 0);

        draw_portrait(l, w, h, M + 4, y + 3, slots[k]);
        art_cell(l, w, h, DS_PANEL_X(slots[k]) + 3, 3, PORTRAIT, PORTRAIT, M + 4, y + 3);

        char buf[32];
        snprintf(buf, sizeof buf, "PW %u/ %u", hp, maxhp);
        label(l, w, buf, M + 23, y + 2, UI_WHITE);
        snprintf(buf, sizeof buf, "PM %u/ %u", mp, maxmp);
        label(l, w, buf, M + 23, y + 12, UI_YELLOW);

        /* Blue gauge along the bottom of the card. */
        int gx = M + 4, gy = y + PARTY_H - 6, gw = PARTY_W - 8;
        fill(l, w, h, gx, gy, gw, 3, ui_rgb(18, 22, 28));
        int filled = maxhp ? (int)((long long)gw * hp / maxhp) : 0;
        filled = clampi(filled, 0, gw);
        if (filled) fill(l, w, h, gx, gy, filled, 3, UI_BLUE);
        if (lit) frame(l, w, h, M, y, PARTY_W, PARTY_H);
    }
}

/* Bottom-right: one compact stack of wide, short rows. All list states use it, so the
 * middle of the picture is never filled with a grid of detached boxes. */
static int stack_y(int h) { return h - M - (3 * CMD_H + 2 * CMD_GAP + BACK_GAP + BACK_H); }

static void draw_back(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max, int x, int y) {
    box(l, w, h, x + CMD_W - BACK_W, y, BACK_W, BACK_H, 0, hits, n, max, BUI_HIT_BACK, 0, 0);
    center_label(l, w, x + CMD_W - BACK_W, y + 3, BACK_W, ui_text("Back"), UI_WHITE);
}

static void draw_page(uint32_t *l, int w, int x, int y, int page, int pages) {
    char buf[32];
    snprintf(buf, sizeof buf, "%d/%d", page + 1, pages);
    label(l, w, buf, x, y, UI_YELLOW);
}

static void draw_commands(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max) {
    int slot = clampi((int)rt_r8(BU_SLOT), 0, 2);
    int cur = clampi((int)rt_r8(COMMAND_CUR + (uint32_t)slot), 0, 2);
    int x = w - M - CMD_W, y0 = h - M - (3 * CMD_H + 2 * CMD_GAP);
    static const char *const keys[] = {"Attack", "Tech", "Item"};
    for (int row = 0; row < 3; row++) {
        int y = y0 + row * (CMD_H + CMD_GAP);
        box(l, w, h, x, y, CMD_W, CMD_H, row == cur, hits, n, max, BUI_HIT_COMMAND, row, 0);
        center_label(l, w, x, y + 5, CMD_W, ui_text(keys[row]), UI_WHITE);
    }
}

static void draw_techs(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max) {
    int slot = clampi((int)rt_r8(BU_SLOT), 0, 2);
    int count = tech_count(slot);
    int pages = (count + LIST_ROWS - 1) / LIST_ROWS;
    if (pages < 1) pages = 1;
    int top = clampi((int)rt_r8(TECH_TOP + (uint32_t)slot), 0, (pages - 1) * LIST_ROWS);
    int row = clampi((int)rt_r8(TECH_ROW + (uint32_t)slot), 0, LIST_ROWS - 1);
    int x = w - M - CMD_W, y0 = stack_y(h);
    for (int i = 0; i < LIST_ROWS; i++) {
        int ordinal = top + i;
        if (ordinal >= count) break;
        int y = y0 + i * (CMD_H + CMD_GAP);
        box(l, w, h, x, y, CMD_W, CMD_H, i == row, hits, n, max, BUI_HIT_ENTRY, ordinal, 0);
        char name[40];
        bui_name(BUI_NAME_TECH, ordinal, name, sizeof name);
        center_label(l, w, x, y + 5, CMD_W, name, UI_WHITE);
    }
    draw_page(l, w, x, y0 - 9, top / LIST_ROWS, pages);
    draw_back(l, w, h, hits, n, max, x, y0 + LIST_ROWS * (CMD_H + CMD_GAP) - CMD_GAP + BACK_GAP);
}

static void draw_items(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max) {
    int count = item_count();
    int pages = (count + LIST_ROWS - 1) / LIST_ROWS;
    if (pages < 1) pages = 1;
    int page = clampi((int)rt_r8(ITEM_TOP) / LIST_ROWS, 0, pages - 1);
    int cur = clampi((int)rt_r8(ITEM_CUR), 0, LIST_ROWS - 1);
    int top = page * LIST_ROWS;
    int x = w - M - CMD_W, y0 = stack_y(h);
    for (int i = 0; i < LIST_ROWS; i++) {
        int ordinal = top + i;
        if (ordinal >= count) break;
        int y = y0 + i * (CMD_H + CMD_GAP);
        box(l, w, h, x, y, CMD_W, CMD_H, i == cur, hits, n, max, BUI_HIT_ENTRY, ordinal, 0);
        int slot = usable_item_slot(ordinal);
        int id = slot >= 0 ? (int)rt_r16(INVENTORY + (uint32_t)slot * 4) : -1;
        char name[40];
        if (id >= 0) bui_name(BUI_NAME_ITEM, id, name, sizeof name);
        else snprintf(name, sizeof name, "---");
        center_label(l, w, x, y + 5, CMD_W, name, UI_WHITE);
    }
    draw_page(l, w, x, y0 - 9, page, pages);
    draw_back(l, w, h, hits, n, max, x, y0 + LIST_ROWS * (CMD_H + CMD_GAP) - CMD_GAP + BACK_GAP);
}

static void draw_targets(uint32_t *l, int w, int h, BuiHit *hits, int *n, int max) {
    int count = target_count(), shown = count < LIST_ROWS ? count : LIST_ROWS;
    int cur = clampi((int)rt_r8(TARGET_CUR), 0, shown - 1);
    int x = w - M - CMD_W, y0 = stack_y(h);
    for (int i = 0; i < shown; i++) {
        int y = y0 + i * (CMD_H + CMD_GAP);
        box(l, w, h, x, y, CMD_W, CMD_H, i == cur, hits, n, max, BUI_HIT_ENTRY, i, 0);
        char name[40];
        bui_name(BUI_NAME_TARGET, i, name, sizeof name);
        center_label(l, w, x, y + 5, CMD_W, name, UI_WHITE);
    }
    draw_page(l, w, x, y0 - 9, 0, 1);
    draw_back(l, w, h, hits, n, max, x, y0 + LIST_ROWS * (CMD_H + CMD_GAP) - CMD_GAP + BACK_GAP);
}

int bui_mem_compose(uint32_t *layer, int w, int h, BuiHit *hits, int max_hits, BuiState *state) {
    BuiState st = bui_mem_state();
    if (state) *state = st;
    for (int i = 0; i < w * h; i++) layer[i] = 0;
    if (st == BUI_NONE || h < 192 || w < 256) return 0;
    int n = 0;
    draw_run_and_help(layer, w, h, hits, &n, max_hits, st);
    draw_party(layer, w, h, hits, &n, max_hits);
    switch (st) {
    case BUI_COMMANDS: draw_commands(layer, w, h, hits, &n, max_hits); break;
    case BUI_TECHS:    draw_techs(layer, w, h, hits, &n, max_hits); break;
    case BUI_ITEMS:    draw_items(layer, w, h, hits, &n, max_hits); break;
    case BUI_TARGETS:  draw_targets(layer, w, h, hits, &n, max_hits); break;
    default: break; /* idle: only the two left corners are occupied */
    }
    return n;
}
