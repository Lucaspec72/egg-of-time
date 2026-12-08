#include "battle_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "dispatch.h"
#include "gfx_font.h"
#include "gfx_rom.h"
#include "rt.h"
#include "steam_text.h"
#include "single_screen.h"
#include "ui_text.h"

/* Overlay RAM (USA; Japan +0x20 where the docs know it, the USA address where they do not). */
#define BU_WON        GAME_ADDR(0x02119520u, 0x02119540u)
#define STATS         GAME_ADDR(0x0207291cu, 0x0207293cu) /* +0 max HP, +2 HP, +4 max MP, +6 MP; 0x60 a member */
#define INVENTORY     GAME_ADDR(0x02072fc0u, 0x02072fe0u) /* (u16 id, u16 qty); 0x40xx = consumable */
#define PARTY         (STATS - 0x20u)                     /* character ids, 0x80 empty */
#define ITEM_BASE     0x0205fb2cu                         /* main: u16 by kind, the kind's first name entry */
#define MESSAGE_PLACE GAME_ADDR(0x02075e30u, 0x02075e50u) /* the messages: 0 bottom, 1 top */

/* The battle-work base: *(0x02072888) (ov000 BSS). The traced state bytes sit at BW+0x236B..0x24A2
 * (BATTLE_HOOKS: "In battle *(0x02072888) == 0x02118C00 (ov000 BSS), which is why the traced bytes
 * 0x0211AF6B..0x0211B0A2 sit at BW+0x236B..0x24A2"). The base moves between battles, so every battle byte
 * derives from it - the traced addresses themselves are only that base's one placement. */
/* The game context's holder and, inside it, the battle-work base pointer (main 0x0202a480 reads exactly
 * this chain: ctx = *0x02072088, base = *+0x532c). */
#define BW_CTX GAME_ADDR(0x02072088u, 0x020720a8u)
static uint32_t bw; /* the battle-work base of this frame */

static int bw_ok(void) {
    uint32_t v = 0;
    uint32_t ctx = rt_r32(BW_CTX);
    if (ctx >= 0x02000000u && ctx < 0x02400000u && !(ctx & 3u)) {
        uint32_t p = rt_r32(ctx + 0x532cu);
        if (p >= 0x02000000u && p < 0x02400000u && !(p & 3u)) v = p;
    }
    if (v) {
        if (bw != v) rt_log("battle UI: battle-work base = %08x", v);
        bw = v;
        return 1;
    }
    static int said;
    if (!said) rt_log("battle UI: battle-work base unknown; using the traced placement"), said = 1;
    bw = 0x02118c00u; /* the traced placement - the log will tell whether it still holds */
    return 1;
}

/* The layout, DS pixels on the main picture's own size (the harness's constants). */
enum {
    M = 4,
    MSG_W = 234,                            /* the message box: a 1080p screenshot gave ~1317 px at the
                                             * picture's x5.625 (the main is 340 x 192) */
    CARD_W = 80, CARD_H = 32, CARD_PITCH = 35,
    CMD_W = 56, BTN_H = 19, BTN_PITCH = 24, CMD_COUNT = 3,
    CELL_W = 116, CELL_H = 23, ITEM_PX = 124, ITEM_PY = 28, ITEM_COUNT = 8,
    TGT_W = 92, TGT_PX = 100, TGT_H = 31, TGT_PITCH = 34, TGT_COUNT = 6,
    TECH_W = 135, TECH_PITCH = 28, TECH_SHOWN = 3,
    BOX_W = 32, BOX_H = 23,
};

/* ---------------------------------------------------------------- art cache */

typedef struct { uint32_t *px; int w, h; } Art;
static void art_free(Art *a) { free(a->px), a->px = NULL, a->w = a->h = 0; }

static uint32_t pixel_of(const GfxPalette *pal, int v, int force_row) {
    int index = v & 15, row = force_row >= 0 ? force_row : v >> 4;
    if (!(v & 15)) return 0; /* 0: transparent */
    const SDL_Color *c = &pal->c[row * 16 + index];
    return (uint32_t)c->r | (uint32_t)c->g << 8 | (uint32_t)c->b << 16 | 0xFF000000u;
}

/* Cell `cell` of a .NCER, its pixels as ABGR, its palette row forced (force_row < 0: the tiles' own). */
static int art_cell(const char *ncer, const char *ncgr, const char *nclr, uint32_t cell, int force_row, Art *a) {
    const GfxFile *nf = gfx_find(ncer), *tf = gfx_find(ncgr), *pf = gfx_find(nclr);
    if (!nf || !tf || !pf) return 0;
    GfxBlob nb = gfx_open(nf), tb = gfx_open(tf);
    GfxPalette pal;
    GfxLayout l;
    GfxTiles t;
    int ok = gfx_read_palette(pf, &pal) && gfx_cell_layout(&nb, cell, &l) && gfx_read_tiles(&tb, &t) && l.w && l.h;
    if (ok) {
        uint8_t *idx = malloc((size_t)l.w * l.h);
        ok = idx != NULL;
        if (ok) {
            gfx_draw(&l, &t, idx);
            a->w = l.w, a->h = l.h;
            a->px = malloc((size_t)l.w * l.h * 4);
            ok = a->px != NULL;
            if (ok)
                for (int i = 0; i < l.w * l.h; i++) a->px[i] = pixel_of(&pal, idx[i], force_row);
            free(idx);
        }
    }
    free(l.tiles);
    gfx_close(&nb), gfx_close(&tb);
    return ok;
}

static Art box_art[2];     /* obj_win_btl[1], palette rows 0/1: the window frame, 32x23 */
static Art cmd_cur;        /* btcursor[0]: the command bracket, 76x36 */
static Art rail_cur;       /* btcursor[3]: the tech row's rail, 240x32 */
static Art item_cur;       /* btcursor[4]: the item cell's bracket, 120x32 */
static Art tgt_cur;        /* btcursor[5]: the target cell's bracket, 117x32 */
static Art arrow_down;     /* btcursor[9] */
static Art cmd_pair, rail_pair_src, item_pair, tgt_pair, arrow_pair; /* the blink frames: cells 1/2/5/4/8 */
static Art chr[7];         /* chricon[0..6]: the heroes' emblems, 16x16 */
static Art run_ic, b_ic, hp_ic, mp_ic; /* bticon[35/29/37/38] */
static Art rail, rail_pair;         /* the tech rail rebuilt at the row's size; _pair: its blink frame */
static Art tgt_brk, tgt_brk_pair;   /* the target bracket rebuilt at the cell's size; the pair from cell 4 */
static Art item_brk, item_brk_pair; /* the item bracket rebuilt at the cell's size; the pair from cell 5 */
static Art cmd_brk, cmd_brk_pair;   /* the command bracket rebuilt at CMD_W x BTN_H + 1; the pair from cell 1 */
static int art_ready, art_failed;

/* The cursor arts rebuilt at any size (the harness's rail_art/cmd_bracket/target_bracket, unified): the top
 * band = the source's rows 0..3, the bottom band = the source's rows bot_band..bot_band+3, the side rails
 * between them, the middle sampling the source's middle column. */
static void art_wrap(const Art *src, int w, int h, int bot_band, Art *o) {
    o->w = w, o->h = h;
    o->px = calloc((size_t)w * h, 4);
    if (!o->px) return;
    int mid = src->w / 2;
    for (int y = 0; y < h; y++) {
        int sy;
        if (y < 4) sy = y;
        else if (y >= h - 4) sy = bot_band + (y - (h - 4));
        else sy = 4 + (y - 4) % (bot_band > 4 ? bot_band - 4 : 1);
        for (int x = 0; x < w; x++) {
            if (y >= 4 && y < h - 4 && x >= 4 && x < w - 4) continue; /* the open interior */
            int sx = x < 8 ? x : x >= w - 8 ? src->w - (w - x) : mid;
            o->px[y * w + x] = src->px[sy * src->w + sx];
        }
    }
}

static void load_art(void) {
    static const char *win_n = "menu/obj/obj_win_btl.NCER", *win_g = "menu/obj/obj_win_btl.NCGR",
                      *win_p = "menu/plt/win_1_ncl.bin";
    static const char *cur_n = "menu/obj/btcursor.NCER", *cur_g = "menu/obj/btcursor.NCGR",
                      *cur_p = "menu/obj/cursor_1.NCLR";
    static const char *chr_n = "menu/obj/chricon.NCER", *chr_g = "menu/obj/chricon.NCGR",
                      *chr_p = "menu/obj/chara_00.NCLR";
    static const char *bti_n = "menu/obj/bticon.NCER", *bti_g = "menu/obj/bticon.NCGR",
                      *bti_p = "menu/obj/bticon.NCLR";
    int ok = art_cell(win_n, win_g, win_p, 1, 0, &box_art[0]) && art_cell(win_n, win_g, win_p, 1, 1, &box_art[1]);
    ok = ok && art_cell(cur_n, cur_g, cur_p, 0, -1, &cmd_cur) && art_cell(cur_n, cur_g, cur_p, 3, -1, &rail_cur) &&
         art_cell(cur_n, cur_g, cur_p, 4, -1, &item_cur) && art_cell(cur_n, cur_g, cur_p, 5, -1, &tgt_cur) &&
         art_cell(cur_n, cur_g, cur_p, 9, -1, &arrow_down);
    ok = ok && art_cell(cur_n, cur_g, cur_p, 1, -1, &cmd_pair) && art_cell(cur_n, cur_g, cur_p, 2, -1, &rail_pair_src) &&
         art_cell(cur_n, cur_g, cur_p, 5, -1, &item_pair) && art_cell(cur_n, cur_g, cur_p, 4, -1, &tgt_pair) &&
         art_cell(cur_n, cur_g, cur_p, 8, -1, &arrow_pair);
    for (int i = 0; i < 7 && ok; i++) ok = art_cell(chr_n, chr_g, chr_p, (uint32_t)i, i, &chr[i]);
    ok = ok && art_cell(bti_n, bti_g, bti_p, 35, -1, &run_ic) && art_cell(bti_n, bti_g, bti_p, 29, -1, &b_ic) &&
         art_cell(bti_n, bti_g, bti_p, 37, -1, &hp_ic) && art_cell(bti_n, bti_g, bti_p, 38, -1, &mp_ic);
    if (!ok) {
        art_failed = 1;
        return;
    }
    for (int i = 0; i < 2; i++) /* the frame art is the cell's first 23 rows; row 23 is the shadow */
        if (box_art[i].h > BOX_H) box_art[i].h = BOX_H;
    /* the submenus at three-quarter scale: their boxes and cursors built to match */
    art_wrap(&rail_cur, TECH_W, CELL_H + 1, 20, &rail);
    art_wrap(&tgt_cur, TGT_W + 1, TGT_H + 1, 28, &tgt_brk);
    art_wrap(&item_cur, CELL_W, CELL_H + 1, 20, &item_brk);
    art_wrap(&cmd_cur, CMD_W, BTN_H + 1, 32, &cmd_brk);
    /* the blink frames, the same sizes (btcursor's own animation: the cells 2k/2k+1, each 4 ticks) */
    art_wrap(&rail_pair_src, TECH_W, CELL_H + 1, 20, &rail_pair);
    art_wrap(&tgt_pair, TGT_W + 1, TGT_H + 1, 28, &tgt_brk_pair);
    art_wrap(&item_pair, CELL_W, CELL_H + 1, 20, &item_brk_pair);
    art_wrap(&cmd_pair, CMD_W, BTN_H + 1, 32, &cmd_brk_pair);
    art_ready = 1;
    rt_log("battle UI art: box %dx%d cmd %dx%d rail %dx%d item %dx%d tgt %dx%d arrow %dx%d",
           box_art[0].w, box_art[0].h, cmd_cur.w, cmd_cur.h, rail_cur.w, rail_cur.h, item_cur.w, item_cur.h,
           tgt_cur.w, tgt_cur.h, arrow_down.w, arrow_down.h);
    rt_log("battle UI art: portraits %dpx icons run %d b %d hp %d mp %d; synth rail %dx%d tgt %dx%d cmd %dx%d",
           chr[0].w, run_ic.w, b_ic.w, hp_ic.w, mp_ic.w, rail.w, rail.h, tgt_brk.w, tgt_brk.h, cmd_brk.w, cmd_brk.h);
}

/* ---------------------------------------------------------------- text */

static GfxBlob big_blob, small_blob;
static GfxFont big_font, small_font;
static int font_ready, font_failed;

/* A .msg text file and the font its codes are glyphs of (game_list.c's pattern). */
typedef struct { GfxBlob blob; GfxFont font; const uint8_t *msg; uint32_t size; int slots, strings, ok; } Msg;
static Msg msg_item, msg_tech, msg_monster, msg_btl;
static int msg_ready, msg_failed;

static int open_msg(Msg *o, const char *font_path, const char *msg_path) {
    const GfxFile *ff = gfx_find(font_path), *mf = gfx_find(msg_path);
    if (!ff || !mf) return 0;
    o->blob = gfx_open(ff);
    const uint8_t *m = gfx_rom_bytes(mf); /* the served Steam text lives past the ROM's end */
    if (!m || !gfx_read_font(&o->blob, &o->font) || mf->size < 16 || memcmp(m, "\0\0\0\0TEXT", 8)) return 0;
    o->msg = m, o->size = mf->size, o->slots = m[8], o->strings = m[9] | m[10] << 8;
    return o->ok = o->slots && 16 + 4ull * (uint64_t)o->slots * (uint64_t)o->strings <= o->size;
}

static int msg_load(void) {
    const char *served = st_served(); /* the Steam language served: the msg files' bytes move when it changes */
    static char loaded_for[16];
    if (msg_ready && !strcmp(served, loaded_for)) return msg_ready > 0;
    SDL_strlcpy(loaded_for, served, sizeof loaded_for);
    msg_ready = 0;
    msg_failed = 1;
    if (!gfx_find("msg/big/msgcmn.fnt")) gfx_list_files();
    const GfxFile *bf = gfx_find("msg/big/msgcmn.fnt"), *sf = gfx_find("msg/small/msgcmn.fnt");
    if (!bf || !sf) return 0;
    big_blob = gfx_open(bf), small_blob = gfx_open(sf);
    if (!gfx_read_font(&big_blob, &big_font) || !gfx_read_font(&small_blob, &small_font)) return 0;
    font_ready = 1, msg_failed = 0;
    msg_ready = 1;
    msg_ready &= open_msg(&msg_item, "msg/big/msgcmn.fnt", "msg/big/item.msg");
    msg_ready &= open_msg(&msg_tech, "msg/big/msgcmn.fnt", "msg/big/tech.msg");
    msg_ready &= open_msg(&msg_monster, "msg/big/msgcmn.fnt", "msg/big/monster.msg");
    msg_ready &= open_msg(&msg_btl, "msg/small/msgcmn.fnt", "msg/small/sfc_btl.msg");
    rt_log("battle UI text: font %dx%d glyphs %d; msg item %d tech %d monster %d btl %d strings (ok %d/%d/%d/%d)",
           big_font.cell_w, big_font.height, big_font.count, msg_item.strings, msg_tech.strings,
           msg_monster.strings, msg_btl.strings, msg_item.ok, msg_tech.ok, msg_monster.ok, msg_btl.ok);
    return 1;
}

/* The text file's slot for the language the game runs in (game_list.c): English 1, French 3. */
static int lang_slot(const Msg *o) { return o->slots < 4 ? 0 : rt_language() == LANGUAGE_ID_FRENCH ? 3 : 1; }

/* The glyph codes of string s, control codes left out; their count. */
static int msg_glyphs(const Msg *o, int s, int *g, int max) {
    if (!o->ok || s < 0 || s >= o->strings) return 0;
    uint32_t i = (uint32_t)(s * o->slots + lang_slot(o)), total = (uint32_t)(o->slots * o->strings);
    uint32_t a = gfx_le32(o->msg + 16 + 4 * i);
    uint32_t b = i + 1 < total ? gfx_le32(o->msg + 20 + 4 * i) : o->size;
    if (a > b || b > o->size) return 0;
    int n = 0;
    for (uint32_t p = a; p < b && n < max;) {
        uint32_t c = o->msg[p];
        if (c < 0x80 || c >= 0xF0) p++;
        else if (c < 0xE0 && p + 1 < b) c = (c & 0x1F) << 6 | (o->msg[p + 1] & 0x3F), p += 2;
        else if (p + 2 < b) c = (c & 0x0F) << 12 | (uint32_t)(o->msg[p + 1] & 0x3F) << 6 | (o->msg[p + 2] & 0x3F), p += 3;
        else p++;
        if (p >= b) break; /* the end code */
        if ((int)c < o->font.count || (int)c >= GFXFONT_EXTRA) g[n++] = (int)c; /* the extras: the Steam languages' letters */
    }
    return n;
}

/* The glyphs of an ASCII string in a font (its ASCII table); their count, 0 if it lacks one. */
static int ascii_glyphs(const GfxFont *f, const char *s, int *g, int max) {
    int n = 0;
    for (const char *p = s; *p && n < max; p++) {
        const uint8_t *t = f->data + 12 + 2 * (uint8_t)*p;
        int gl = t[0] | t[1] << 8;
        if (gl >= f->count) return 0;
        g[n++] = gl;
    }
    return n;
}

/* A small-font code as the big font's glyph (the two ASCII tables meet at the character); -1: none. */
static int small_to_big(int code) {
    if (code >= small_font.count) return -1;
    for (int c = 0; c < 128; c++) {
        const uint8_t *t = small_font.data + 12 + 2 * c;
        if ((t[0] | t[1] << 8) == code) {
            const uint8_t *b = big_font.data + 12 + 2 * c;
            int gl = b[0] | b[1] << 8;
            return gl < big_font.count ? gl : -1;
        }
    }
    return -1;
}

static int glyphs_width(const int *g, int n) {
    int w = 0;
    for (int k = 0; k < n; k++) {
        const uint8_t *r = gfx_font_glyph(&big_font, g[k]);
        if (r) w += r[0];
    }
    return w ? w - 1 : 0;
}

/* ---------------------------------------------------------------- drawing */

static void fill(uint32_t *px, int w, int h, int x, int y, int fw, int fh, uint32_t c) {
    for (int yy = y < 0 ? 0 : y; yy < y + fh && yy < h; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + fw && xx < w; xx++)
            if (xx >= 0 && yy >= 0) px[yy * w + xx] = c;
}

static void blit(uint32_t *px, int w, int h, const Art *a, int x, int y) {
    if (!a->px) return;
    for (int yy = 0; yy < a->h; yy++)
        for (int xx = 0; xx < a->w; xx++) {
            uint32_t p = a->px[yy * a->w + xx];
            int X = x + xx, Y = y + yy;
            if ((p & 0xFF000000u) && X >= 0 && X < w && Y >= 0 && Y < h) px[Y * w + X] = p;
        }
}

/* The window frame 9-sliced from the 32x23 cell to any size, plus the game's own black row under it. */
static void fr(uint32_t *px, int w, int h, int x, int y, int fw, int fh, int prow) {
    const Art *src = &box_art[prow & 1];
    if (!src->px) { /* no art: a plain dark box so the UI still reads */
        fill(px, w, h, x, y, fw, fh, 0xFF202328u);
        fill(px, w, h, x, y + fh, fw, 1, 0xFF000000u);
        return;
    }
    enum { SL = 5, ST = 4, SR = 5, SB = 3 };
    int sw = src->w, sh = src->h, iw = sw - SL - SR, ih = sh - ST - SB;
    if (fw < SL + SR) fw = SL + SR;
    if (fh < ST + SB) fh = ST + SB;
    for (int yy = 0; yy < fh; yy++) {
        int sy;
        if (yy < ST) sy = yy;
        else if (yy >= fh - SB) sy = sh - SB + (yy - (fh - SB));
        else sy = ST + (yy - ST) * ih / (fh - ST - SB);
        for (int xx = 0; xx < fw; xx++) {
            int sx;
            if (xx < SL) sx = xx;
            else if (xx >= fw - SR) sx = sw - SR + (xx - (fw - SR));
            else sx = SL + (xx - SL) % iw;
            uint32_t c = src->px[sy * sw + sx];
            int X = x + xx, Y = y + yy;
            if ((c & 0xFF000000u) && X >= 0 && X < w && Y >= 0 && Y < h) px[Y * w + X] = c;
        }
    }
    fill(px, w, h, x, y + fh, fw, 1, prow ? 0xFF0D0D0Du : 0xFF000000u); /* the game's shadow line */
}

static void draw_glyphs(uint32_t *px, int w, int h, const int *g, int n, int x, int y) {
    for (int k = 0; k < n; k++) {
        const uint8_t *r = gfx_font_glyph(&big_font, g[k]);
        if (!r) continue;
        int adv = r[0], bpr = r[1];
        for (int ry = 0; ry < big_font.height; ry++)
            for (int rx = 0; rx < bpr * 4; rx++) {
                int v = gfx_font_px(&big_font, r, rx, ry);
                if (!v) continue;
                uint32_t c = v == 3 ? 0xFF0C0A08u : 0xFFFFFFFFu; /* the shadow, then the letter */
                int X = x + rx, Y = y + ry;
                if (X >= 0 && X < w && Y >= 0 && Y < h) px[Y * w + X] = c;
            }
        x += adv;
    }
}

/* A number right-aligned: the ones digit at slots[-1], the others spaced with the font's natural advances
 * (a '1' is narrower, so the digits move when the value has one - as the game's do). */
static void num_slots(uint32_t *px, int w, int h, int v, const int *slots, int ns, int y) {
    char s[12];
    int len = SDL_snprintf(s, sizeof s, "%d", v);
    int ox = slots[ns - 1];
    for (int k = 0; k < len && k < ns; k++) {
        const uint8_t *t = big_font.data + 12 + 2 * (uint8_t)s[len - 1 - k];
        int gl = t[0] | t[1] << 8;
        if (gl >= big_font.count) return;
        const uint8_t *r = gfx_font_glyph(&big_font, gl);
        if (k) ox -= r ? r[0] : 6;
        draw_glyphs(px, w, h, &gl, 1, ox, y);
    }
}

/* The ATB gauge at panel-relative (6, 23), 66 wide: black track, white line, blue fill, rounded caps. */
static void atb_gauge(uint32_t *px, int w, int h, int x, int y, float frac) {
    int gx = x + 6, gy = y + 23;
    fill(px, w, h, gx + 1, gy + 1, 66, 4, 0xFF101010u);
    fill(px, w, h, gx + 1, gy, 66, 1, 0xFF101010u);
    fill(px, w, h, gx + 1, gy + 5, 66, 1, 0xFF101010u);
    fill(px, w, h, gx, gy + 1, 1, 4, 0xFF101010u);
    fill(px, w, h, gx + 67, gy + 1, 1, 4, 0xFF101010u);
    fill(px, w, h, gx + 1, gy + 1, 66, 1, 0xFFFFFFFFu);
    int fw = (int)(64 * frac);
    if (fw < 1) fw = 1;
    fill(px, w, h, gx + 2, gy + 2, fw, 1, 0xFFF7A500u); /* the fill, little-endian BGR: blue 0,165,247 */
    fill(px, w, h, gx + 2, gy + 3, fw, 1, 0xFFCE5A00u); /* dark blue 0,90,206 */
    fill(px, w, h, gx + 1, gy + 4, 66, 1, 0xFF8C8C8Cu);
    fill(px, w, h, gx + 1, gy + 2, 1, 1, 0xFFFFFFFFu);
    fill(px, w, h, gx + 1, gy + 3, 1, 1, 0xFF8C8C8Cu);
    fill(px, w, h, gx + 66, gy + 2, 1, 1, 0xFFFFFFFFu);
    fill(px, w, h, gx + 66, gy + 3, 1, 1, 0xFF8C8C8Cu);
}

/* An enemy's HP gauge at cell-relative (30, 21), 50 wide: gold fill between white caps. */
static void hp_gauge(uint32_t *px, int w, int h, int x, int y, float frac) {
    int gx = x + 30, gy = y + 21;
    fill(px, w, h, gx + 1, gy + 1, 50, 4, 0xFF101010u);
    fill(px, w, h, gx + 1, gy, 50, 1, 0xFF101010u);
    fill(px, w, h, gx + 1, gy + 5, 50, 1, 0xFF101010u);
    fill(px, w, h, gx, gy + 1, 1, 4, 0xFF101010u);
    fill(px, w, h, gx + 51, gy + 1, 1, 4, 0xFF101010u);
    fill(px, w, h, gx + 1, gy + 1, 50, 1, 0xFFFFFFFFu);
    int fw = (int)(48 * frac);
    if (fw < 1) fw = 1;
    fill(px, w, h, gx + 2, gy + 2, fw, 1, 0xFF31BDFFu); /* gold 255,189,49 */
    fill(px, w, h, gx + 2, gy + 3, fw, 1, 0xFF00639Cu); /* dark gold 156,99,0 */
    fill(px, w, h, gx + 1, gy + 4, 50, 1, 0xFF8C8C8Cu);
    fill(px, w, h, gx + 1, gy + 2, 1, 1, 0xFFFFFFFFu);
    fill(px, w, h, gx + 50, gy + 2, 1, 1, 0xFFFFFFFFu);
    fill(px, w, h, gx + 1, gy + 3, 1, 1, 0xFF8C8C8Cu);
    fill(px, w, h, gx + 50, gy + 3, 1, 1, 0xFF8C8C8Cu);
}

/* A character box: the DS panel's composition, 1:1 (the harness's verified geometry). */
static void panel(uint32_t *px, int w, int h, int x, int y, int id, int hp, int max_hp, int mp, int max_mp, float atb) {
    fr(px, w, h, x, y, CARD_W, CARD_H, 0);
    blit(px, w, h, &chr[id % 7], x + 4, y + 4);
    blit(px, w, h, &hp_ic, x + 17, y + 4);
    num_slots(px, w, h, hp, (const int[]){x + 37, x + 42, x + 47}, 3, y + 3);
    {
        const uint8_t *t = big_font.data + 12 + 2 * (uint8_t)'/';
        int gl = t[0] | t[1] << 8;
        draw_glyphs(px, w, h, &gl, 1, x + 52, y + 3);
        draw_glyphs(px, w, h, &gl, 1, x + 52, y + 12);
    }
    num_slots(px, w, h, max_hp, (const int[]){x + 61, x + 66, x + 71}, 3, y + 3);
    blit(px, w, h, &mp_ic, x + 17, y + 13);
    num_slots(px, w, h, mp, (const int[]){x + 37, x + 42, x + 47}, 3, y + 12);
    num_slots(px, w, h, max_mp, (const int[]){x + 61, x + 66, x + 71}, 3, y + 12);
    atb_gauge(px, w, h, x, y, atb);
}

/* The acting member's white outline (the harness's OUTL): the right edge on the box's last column. */
static void outline(uint32_t *px, int w, int h, int x, int y, int ow, int oh, int gap) {
    uint32_t c = 0xFFFFFFFFu;
    fill(px, w, h, x - 1 - gap, y - 1 - gap, ow + 1 + 2 * gap, 1, c);
    fill(px, w, h, x - 1 - gap, y + oh + gap, ow + 1 + 2 * gap, 1, c);
    fill(px, w, h, x - 1 - gap, y - gap, 1, oh + 2 * gap, c);
    fill(px, w, h, x + ow - 1 + gap, y - gap, 1, oh + 2 * gap, c);
}

/* ---------------------------------------------------------------- state */

/* Facts only the game thread may ask for (rt_overlay_resident walks the recompiled overlays; the IO read goes
 * through the emulated bus), sampled once a frame there and read everywhere else through the atomics. */
static SDL_AtomicInt ov3_cache, keys_cache;

static BuiState state_now(void) {
    if (!SDL_GetAtomicInt(&ov3_cache) || !bw_ok() || rt_r8(BU_WON)) return BUI_NONE;
    int slot = (int)rt_r8(bw + 0x236bu); /* the member being commanded; 0xFF: no menu (the waiting screen) */
    if (slot >= 3) return BUI_IDLE;
    if (rt_r8(bw + 0x2389u)) return BUI_TARGETS;
    int list = (int)rt_r8(bw + 0x2371u);
    if (list == 1) return BUI_TECHS;
    if (list == 2) return BUI_ITEMS;
    return BUI_COMMANDS;
}

static int acting(void) {
    if (!bw_ok()) return -1; /* the party-slot byte decides; overlay 0's residency is the game thread's fact */
    int slot = (int)rt_r8(bw + 0x236bu);
    return slot <= 2 ? slot : -1;
}

/* A species the msg file does not name (the real name is monster.msg's string at the species' index,
 * drawn directly; this only keeps unknown ones diagnosable). */
static int foe_fallback(int id, char *out, int n) { return SDL_snprintf(out, (size_t)n, "Enemy %02X", id); }

/* ---------------------------------------------------------------- compose */

static void add_hit(BuiHit *hits, int max_hits, int *n, int x0, int y0, int x1, int y1, int action, int bx, int by, int lit) {
    if (*n >= max_hits) return;
    hits[*n] = (BuiHit){(short)x0, (short)y0, (short)x1, (short)y1, (short)action, (short)bx, (short)by,
                        (char)(lit ? 1 : 0), 0};
    (*n)++;
}

/* The bottom screen's touch point of each element (the game's own menus, from the verified trace table). */
enum {
    DS_CMD_X = 10, DS_CMD_Y = 36, DS_CMD_W = 76, DS_CMD_H = 35, DS_CMD_PITCH = 40,
    DS_TECH_X = 8, DS_TECH_Y = 68, DS_TECH_W = 240, DS_TECH_H = 23, DS_TECH_PITCH = 28,
    DS_ITEM_X = 8, DS_ITEM_Y = 46, DS_ITEM_W = 116, DS_ITEM_H = 23, DS_ITEM_PX = 124, DS_ITEM_PY = 28,
    DS_TGT_Y = 60, DS_TGT_H = 31, DS_TGT_PITCH = 36,
    DS_PANEL_X = 8, DS_PANEL_PITCH = 80,
};

static int dump_n, dump_cap = 90;

/* The composed layer as a BMP (EGG_UI_SHOTS=<dir>): what the UI itself drew, decoupled from the game picture. */
static void layer_dump(const uint32_t *px, int w, int h) {
    const char *dir = getenv("EGG_UI_SHOTS");
    if (!dir || dump_n >= dump_cap) return;
    static Uint64 next;
    Uint64 every = getenv("EGG_UI_SHOT_MS") ? (Uint64)atoi(getenv("EGG_UI_SHOT_MS")) : 4000, now = SDL_GetTicks();
    if (now < next) return;
    next = now + every;
    SDL_Surface *s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888);
    if (!s) return;
    memcpy(s->pixels, px, (size_t)w * h * 4);
    char path[1024];
    snprintf(path, sizeof path, "%s/ui_%04d.bmp", dir, ++dump_n);
    if (SDL_SaveBMP(s, path)) rt_log("battle UI layer: %s", path);
    SDL_DestroySurface(s);
}

/* The base UI's own buffer, at the picture's size (the working 1:1 rendering), doubled onto the layer. */
static uint32_t base_px[512 * 256];
/* The last composed layer: held over the game's brief transitions and overlay bank-switches (the state's gate
 * reads 0xFF / not-resident for frames at a time mid-battle) - the UI must not blink out. */
static uint32_t hold_px[1024 * 512];
static BuiHit hold_hits[32];
static int hold_n, hold_on;
static Uint64 hold_at;

int bui2_compose(uint32_t *layer, int w, int h, BuiHit *hits, int max_hits, BuiState *state) {
    /* gfx_rom is one thread at a time, and the game thread is its user (game_list.c); the loading happens in
     * bui2_vblank, on that thread. Until it is done the layer stays clear (a frame or two). */
    if (!art_ready && !art_failed) return 0;
    for (int i = 0; i < w * h; i++) layer[i] = 0;
    BuiState st = state_now();
    if (state) *state = st;
    int slot = acting();
    static int last_st = -1, last_slot = -1;
    static Uint64 last_log;
    if ((st != last_st || slot != last_slot) && SDL_GetTicks() >= last_log + 1000) { /* a flicker must not flood */
        rt_log("battle UI state: %d slot %d (ov3 %d won %02x bw %08x active %d list %d tgt %d cmd %d row %d top %d cnt %d icur %d itop %d tcur %d)",
               (int)st, slot, SDL_GetAtomicInt(&ov3_cache), rt_r8(BU_WON), bw, rt_r8(bw + 0x23b8u), rt_r8(bw + 0x2371u),
               rt_r8(bw + 0x2389u),
               slot >= 0 ? (int)rt_r8(bw + 0x2372u + (uint32_t)slot) : -1,
               slot >= 0 ? (int)rt_r8(bw + 0x2375u + (uint32_t)slot) : -1,
               slot >= 0 ? (int)rt_r8(bw + 0x237eu + (uint32_t)slot) : -1,
               slot >= 0 ? (int)rt_r8(bw + 0x24a2u + (uint32_t)slot) : -1,
               (int)rt_r8(bw + 0x237bu), (int)rt_r8(bw + 0x237cu), (int)rt_r8(bw + 0x2393u));
        last_st = st, last_slot = slot, last_log = SDL_GetTicks();
    }
    static int seen[3]; /* the slots ever seen holding a member: their live blocks flicker while the game
                         * rewrites them, and a card that popped in should not pop back out mid-battle */
    static int foe_max[8], foe_max_id[8]; /* the enemies' latched maximums (the gauge's denominator) */
    if (st == BUI_NONE) { /* no menu: the game's transitions and bank-switches - the last frame holds */
        seen[0] = seen[1] = seen[2] = 0;
        for (int i = 0; i < 8; i++) foe_max[i] = 0, foe_max_id[i] = 0;
        if (!hold_on || rt_r8(BU_WON) || SDL_GetTicks() - hold_at > 4000) { hold_on = 0; return 0; }
        memcpy(layer, hold_px, (size_t)w * h * 4);
        for (int i = 0; i < hold_n && i < max_hits; i++) hits[i] = hold_hits[i];
        return hold_n;
    }
    int n = 0;
    int w1 = w / 2, h1 = h / 2; /* the picture's size: the base UI's space, and the taps' */
    if (w1 > 512 || h1 > 256) return 0;
    for (int i = 0; i < w1 * h1; i++) base_px[i] = 0;

    /* ---- the base UI: the working rendering, 1:1 (the cards, the Run box, the root menu) ---- */

    /* Top left: the Run box; beside it, centred, the battle message box (shown while a window is open). */
    fr(base_px, w1, h1, M, M, BOX_W, BOX_H, 0);
    blit(base_px, w1, h1, &run_ic, M + 1, M);
    add_hit(hits, max_hits, &n, M, M, M + BOX_W, M + BOX_H, BUI_HIT_RUN, 0, 0, 0);
    /* TODO(calibrate): the message box. Its visibility byte reads 6/10 constantly (never the documented
     * no-window 0x40), so the box stays hidden rather than always-on. The real signal and the text come from
     * the font hook (rt_font_draw_glyph sees every glyph the game draws, destination and place included). */

    /* Bottom left: the character boxes, stacked upward, the first member on top. */
    int members[3], count = 0;
    struct { int id, hp, max_hp, mp, max_mp; float atb; } p[3];
    /* The character ids' home: a u16 per party slot in the battle-state block (the game's own battle init
     * reads exactly this, bit 7 of the low byte = the slot is empty, and indexes the stat rows with the rest). */
    uint32_t ids = rt_r32(bw + 0x10u);
    int have_ids = ids >= 0x02000000u && ids < 0x02400000u && !(ids & 1u);
    for (int m = 0; m < 3; m++) {
        if (have_ids && (int)rt_r16(ids + 0x176u + 2u * (uint32_t)m) & 0x80) { seen[m] = 0; continue; }
        uint32_t s = bw + 0x2500u + 0x100u * (uint32_t)m; /* the member's live battle block */
        int hp = (int)rt_r16(s + 0xC6u), max_hp = (int)rt_r16(s + 0xC8u);
        int mp = (int)rt_r16(s + 0xCAu), max_mp = (int)rt_r16(s + 0xCEu);
        if (!hp && !max_hp && !mp && !max_mp && !seen[m]) continue; /* an empty slot */
        seen[m] = 1;
        /* The character id: the game's own u16, held only when it indexes a static per-character row whose
         * maximums agree with the member's live ones (Crono 989/95, Marle 934/99, Lucca 945/99, Robo 999/89,
         * Frog 999/93, Ayla 999/93, Magus 999/99). Otherwise the rows' greedy-unique match. */
        int id = -1;
        if (have_ids) {
            int raw = (int)rt_r16(ids + 0x176u + 2u * (uint32_t)m);
            if (!(raw & 0x80) && raw < 7) {
                uint32_t s2 = STATS + 0x60u * (uint32_t)raw;
                if ((int)rt_r16(s2) == max_hp && (int)rt_r16(s2 + 4u) == max_mp) id = raw;
            }
        }
        if (id < 0) {
            for (int i = 0; i < 7; i++) {
                int used = 0;
                for (int j = 0; j < count; j++) if (p[j].id == i) { used = 1; break; }
                if (used) continue;
                uint32_t s2 = STATS + 0x60u * (uint32_t)i;
                if ((int)rt_r16(s2) == max_hp && (int)rt_r16(s2 + 4u) == max_mp) { id = i; break; }
            }
        }
        members[count] = m;
        p[count].id = id >= 0 ? id : m;
        p[count].max_hp = max_hp, p[count].hp = hp;
        p[count].max_mp = max_mp, p[count].mp = mp;
        uint32_t copies = rt_r32(bw + 0xCu);
        if (copies < 0x02000000u || copies >= 0x02400000u) copies = 0x02119a80u; /* its traced value */
        int atb = (int)rt_r16(copies + 0x1000u + 0x5d2u + 0xDu * (uint32_t)m);
        p[count].atb = (float)atb / 3347.0f > 1.0f ? 1.0f : (float)atb / 3347.0f;
        count++;
    }
    for (int k = 0; k < count; k++) {
        int x = M, y = h1 - 1 - M - CARD_H - (count - 1 - k) * CARD_PITCH;
        panel(base_px, w1, h1, x, y, p[k].id, p[k].hp, p[k].max_hp, p[k].mp, p[k].max_mp, p[k].atb);
        add_hit(hits, max_hits, &n, x, y, x + CARD_W, y + CARD_H, BUI_HIT_SWITCH,
                DS_PANEL_X + DS_PANEL_PITCH / 2 + k * DS_PANEL_PITCH, 16, slot == members[k]);
    }

    if (st == BUI_COMMANDS) {
        static const char *const LABEL_KEY[3] = {"Attack", "Tech", "Item"};
        int cur = slot >= 0 ? (int)rt_r8(bw + 0x2372u + (uint32_t)slot) : -1; /* the cursor, verified */
        for (int r = 0; r < CMD_COUNT; r++) {
            int x = w1 - M - CMD_W, y = h1 - 1 - M - BTN_H - (2 - r) * BTN_PITCH;
            fr(base_px, w1, h1, x, y, CMD_W, BTN_H, 0);
            int g[24], gn = 0;
            if (msg_btl.ok) { /* sfc_btl: 0 Attack, 3 Combo (the tech menu's button), 2 Item - the game's own
                               * stack's labels, in its order */
                static const int LABEL_ENTRY[3] = {0, 3, 2};
                int sg[12], sn = msg_glyphs(&msg_btl, LABEL_ENTRY[r], sg, 12);
                for (int i = 0; i < sn; i++) {
                    int bg = small_to_big(sg[i]);
                    if (bg >= 0) g[gn++] = bg;
                }
            }
            if (!gn) gn = ascii_glyphs(&big_font, LABEL_KEY[r], g, 24);
            if (gn) draw_glyphs(base_px, w1, h1, g, gn, x + (CMD_W - glyphs_width(g, gn)) / 2,
                                y + (BTN_H - big_font.height) / 2);
            if (r == cur) blit(base_px, w1, h1, (SDL_GetTicks() / 67) & 1 ? &cmd_brk_pair : &cmd_brk, x, y);
            add_hit(hits, max_hits, &n, x, y, x + CMD_W, y + BTN_H, BUI_HIT_COMMAND, r, 0, r == cur);
        }
    }

    /* The acting member's white outline, on top of the base, pulsing inward. */
    if (slot >= 0) {
        int k = -1;
        for (int i = 0; i < count; i++)
            if (members[i] == slot) k = i;
        if (k >= 0) {
            static int frame;
            static const int PULSE[4] = {1, 0, -1, 0};
            int gap = PULSE[(frame++ / 20) % 4]; /* a third of a second per step, not a strobe */
            int x = M, y = h1 - 1 - M - CARD_H - (count - 1 - k) * CARD_PITCH;
            outline(base_px, w1, h1, x, y, CARD_W, CARD_H, gap);
        }
    }

    /* The doubling: every base pixel becomes a 2x2 block on the layer (the base UI's rendering, bit-exact). */
    for (int y = 0; y < h1; y++) {
        const uint32_t *src = &base_px[y * w1];
        uint32_t *d0 = &layer[2 * y * w], *d1 = d0 + w;
        for (int x = 0; x < w1; x++) {
            uint32_t p = src[x];
            d0[2 * x] = d0[2 * x + 1] = d1[2 * x] = d1[2 * x + 1] = p;
        }
    }

    /* ---- the submenus, the Back box and the info bar: 1:1 on the 2x layer, their pixels half the base
     * UI's size on screen (the same art, upscaled less). Their touch rects halve back into the taps' space. */

    int rx = w - 2 * M, bby = h - 2 * M - BOX_H; /* the Back box's top-right corner, at the picture's margin */
    if (st == BUI_TECHS || st == BUI_ITEMS || st == BUI_TARGETS) {
        int bx = rx - BOX_W, by = bby;
        fr(layer, w, h, bx, by, BOX_W, BOX_H, 0);
        blit(layer, w, h, &b_ic, bx + 3, by + 3);
        add_hit(hits, max_hits, &n, bx / 2, by / 2, (bx + BOX_W) / 2, (by + BOX_H) / 2, BUI_HIT_BACK, 0, 0, 0);
        int chosen = -1, have = 0;
        if (st == BUI_TARGETS && slot >= 0) {
            int cur = (int)rt_r8(bw + 0x2393u);
            for (int i = 0, k = 0; i < 8 && k < TGT_COUNT; i++) { /* the alive foes, as the list draws them */
                int id = (int)rt_r8(bw + 0x1000u + 0x80u * (uint32_t)i); /* the species: monster.msg's string */
                if (!rt_r16(bw + 0x1000u + 0x80u * (uint32_t)i + 3u)) continue;
                if (k == cur) chosen = id, have = 1;
                k++;
            }
        }
        if (have) {
            int g[48], gn = msg_glyphs(&msg_monster, chosen, g, 48);
            if (!gn) {
                char fb[16];
                foe_fallback(chosen, fb, sizeof fb);
                gn = ascii_glyphs(&big_font, fb, g, 48);
            }
            if (gn > 0) {
                int iw = glyphs_width(g, gn) + 12;
                int ix = bx - 4 - iw;
                fr(layer, w, h, ix, by, iw, BOX_H, 0);
                draw_glyphs(layer, w, h, g, gn, ix + 6, by + 7);
            }
        }
    }

    if (st == BUI_TECHS) {
        int top = slot >= 0 ? (int)rt_r8(bw + 0x237eu + (uint32_t)slot) : 0;
        int row = slot >= 0 ? (int)rt_r8(bw + 0x2375u + (uint32_t)slot) : -1;
        int id = 0; /* the acting member's matched character id (the same one the card shows) */
        for (int i = 0; i < count; i++) /* the cards' count: the tech list's count below shadows it */
            if (members[i] == slot) id = p[i].id;
        int count = slot >= 0 ? (int)rt_r8(bw + 0x24a2u + (uint32_t)slot) : 0;
        for (int r = 0; r < TECH_SHOWN; r++) {
            int x = rx - TECH_W, y = bby - 12 - CELL_H - (2 - r) * TECH_PITCH;
            int ordinal = top + r, live = ordinal < count;
            fr(layer, w, h, x, y, TECH_W, CELL_H, live ? 0 : 1);
            if (live) {
                int g[48], gn = 0;
                /* The singles: tech.msg entry = char_id*8 + ordinal + 1 (verified against the captures:
                 * Robo's 25/26/27 = Rocket Punch, Cure Beam, Laser Spin). The duals/triples:
                 * TODO(calibrate) - the per-member list's tail maps through the game's tech table; the flat
                 * guess until then. */
                int entry = id % 7 * 8 + ordinal + 1;
                if (ordinal >= 8) entry = 56 + (ordinal - 8);
                gn = msg_glyphs(&msg_tech, entry, g, 48);
                if (gn) draw_glyphs(layer, w, h, g, gn, x + 8, y + 7);
                blit(layer, w, h, &chr[id % 7], x + TECH_W - 40, y + 4);
            }
            if (r == row) blit(layer, w, h, (SDL_GetTicks() / 67) & 1 ? &rail_pair : &rail, x, y);
            add_hit(hits, max_hits, &n, x / 2, y / 2, (x + TECH_W) / 2, (y + CELL_H) / 2, BUI_HIT_TOUCH,
                    DS_TECH_X + DS_TECH_W / 2, DS_TECH_Y + DS_TECH_H / 2 + r * DS_TECH_PITCH, r == row);
        }
    } else if (st == BUI_ITEMS) {
        int top = (int)rt_r8(bw + 0x237cu), cur = (int)rt_r8(bw + 0x237bu);
        /* The game's list: the held consumables (0x40xx) of the sorted-by-kind inventory, in the array's order.
         * The kinds before them occupy its start, so the game's page index goes through this scan, not the raw
         * slots. */
        int held[64][2], held_n = 0;
        for (int i = 0; i < 144 && held_n < 64; i++) {
            int iid = (int)rt_r16(INVENTORY + 4u * (uint32_t)i);
            int iq = (int)rt_r16(INVENTORY + 4u * (uint32_t)i + 2u);
            if ((iid >> 8) == 0x40 && iq) {
                held[held_n][0] = iid, held[held_n][1] = iq;
                held_n++;
            }
        }
        for (int k = 0; k < ITEM_COUNT; k++) {
            int r = k / 2, c = k % 2;
            int x = rx - CELL_W - (1 - c) * ITEM_PX, y = bby - 12 - CELL_H - (3 - r) * ITEM_PY;
            int slot = top + k, live = slot < held_n;
            int id = live ? held[slot][0] : 0, qty = live ? held[slot][1] : 0;
            fr(layer, w, h, x, y, CELL_W, CELL_H, live ? 0 : 1);
            if (live) {
                int g[48], gn = 0;
                int entry = (int)rt_r16(ITEM_BASE + 2u * (uint32_t)(id >> 12)) + (id & 0xFFF);
                gn = msg_glyphs(&msg_item, entry, g, 48);
                if (gn) draw_glyphs(layer, w, h, g, gn, x + 8, y + 7);
                num_slots(layer, w, h, qty, (const int[]){x + 98, x + 103}, 2, y + 7);
            }
            if (k == cur) blit(layer, w, h, (SDL_GetTicks() / 67) & 1 ? &item_brk_pair : &item_brk, x, y);
            add_hit(hits, max_hits, &n, x / 2, y / 2, (x + CELL_W) / 2, (y + CELL_H) / 2, BUI_HIT_TOUCH,
                    DS_ITEM_X + DS_ITEM_W / 2 + c * DS_ITEM_PX, DS_ITEM_Y + DS_ITEM_H / 2 + r * DS_ITEM_PY, k == cur);
        }
    } else if (st == BUI_TARGETS) {
        int cur = (int)rt_r8(bw + 0x2393u);
        int k = 0;
        for (int i = 0; i < 8 && k < TGT_COUNT; i++) {
            int id = (int)rt_r8(bw + 0x1000u + 0x80u * (uint32_t)i);
            int hp = (int)rt_r16(bw + 0x1000u + 0x80u * (uint32_t)i + 3u);
            if (!hp) continue;
            /* the gauge's maximum: the enemies arrive at full HP, so the first sighting of a species latches it
             * (a respawn - a different species there, or a higher reading - resets it); the actor's +5 is not it */
            if (id != foe_max_id[i] || hp > foe_max[i]) foe_max[i] = hp, foe_max_id[i] = id;
            int max = foe_max[i];
            int r = k / 2, c = k % 2;
            int x = rx - TGT_W - (1 - c) * TGT_PX, y = bby - 12 - TGT_H - (2 - r) * TGT_PITCH;
            fr(layer, w, h, x, y, TGT_W, TGT_H, 0);
            int g[24], gn = msg_glyphs(&msg_monster, id, g, 24); /* the species' name, the game's own text */
            if (!gn) {
                char fb[16];
                foe_fallback(id, fb, sizeof fb);
                gn = ascii_glyphs(&big_font, fb, g, 24);
            }
            if (gn) draw_glyphs(layer, w, h, g, gn, x + (TGT_W - 2) / 2 - glyphs_width(g, gn) / 2, y + 6);
            blit(layer, w, h, &hp_ic, x + 10, y + 20);
            hp_gauge(layer, w, h, x, y, (float)hp / (max ? max : hp));
            if (k == cur) blit(layer, w, h, (SDL_GetTicks() / 67) & 1 ? &tgt_brk_pair : &tgt_brk, x - 1, y);
            add_hit(hits, max_hits, &n, x / 2, y / 2, (x + TGT_W) / 2, (y + TGT_H) / 2, BUI_HIT_TOUCH,
                    DS_ITEM_X + DS_ITEM_W / 2 + c * DS_ITEM_PX, DS_TGT_Y + DS_TGT_H / 2 + r * DS_TGT_PITCH, k == cur);
            k++;
        }
    }

    layer_dump(layer, w, h);

    /* the hold: this frame kept over the game's brief transitions and bank-switches */
    if (w * h <= (int)(sizeof hold_px / sizeof hold_px[0])) {
        memcpy(hold_px, layer, (size_t)w * h * 4);
        hold_n = n < 32 ? n : 32;
        for (int i = 0; i < hold_n; i++) hold_hits[i] = hits[i];
        hold_on = 1, hold_at = SDL_GetTicks();
    }
    return n;
}

/* ---------------------------------------------------------------- upkeep (game thread) */

/* Where the battle's messages are shown on the top screen: 0 at its bottom, 1 at its top. While the UI is on
 * they are held at the top (battle_list.c's mechanism, kept); once it is off, they go back where they were. */
static void place_messages(void) {
    static int before = -1;
    int on = ss_battle_ui_wanted() && rt_overlay_resident(3);
    if (on) {
        if (before < 0) before = (int)rt_r8(MESSAGE_PLACE);
        rt_w8(MESSAGE_PLACE, 1);
    } else if (!on && before >= 0) rt_w8(MESSAGE_PLACE, (uint32_t)before), before = -1;
}

/* A tapped command: the game's cursor onto it (COMMAND_CUR + slot); main.c answers with A. */
static SDL_AtomicInt command_write, command_written;

void bui2_command(int row) { SDL_SetAtomicInt(&command_written, 0), SDL_SetAtomicInt(&command_write, 1 + row); }
int bui2_command_written(void) { return SDL_CompareAndSwapAtomicInt(&command_written, 1, 0); }

/* EGG_DIAG: while a battle is running (any layout), every half second the state hunt logs, through the log and
 * the screenshot paths only (no custom file writes: those are what crashed):
 *   - the whole state region 0x0211AF00..0x0211B500 as hex (the bytes the old implementation used, and the
 *     per-member blocks past them), with the frame, the keys and the bases
 *   - once per battle: each of the scene's 41 widget records (the game's own UI model) at scene+0xaf64
 *   - every other dump: the bottom screen's pixels as a BMP (what the game's menu shows at that moment)
 * Diffed offline against the states played, the real hooks fall out; none of them is guessed. */
static int diag_n;

void bui2_diag(const uint32_t *bottom) {
    /* Diff-gated: a dump logs only the rows that moved since the last one, and the pictures only go to SD when
     * the state moved - idle waiting costs nothing, interaction leaves the trail. */
    const char *dir = getenv("EGG_DIAG");
    if (!dir || diag_n >= 900 || !SDL_GetAtomicInt(&ov3_cache) || rt_r8(BU_WON)) return;
    static Uint64 next;
    Uint64 now = SDL_GetTicks();
    if (now < next) return;
    next = now + 500;
    static Uint64 frames;
    frames++;
    static uint8_t prev_state[0x1C00], prev_static[0xA00];
    static int have_prev;
    const uint8_t *ram = &rt_main_ram[0x02119A00u & (RT_MAIN_RAM_SIZE - 1)];
    const uint8_t *stt = &rt_main_ram[0x02072800u & (RT_MAIN_RAM_SIZE - 1)];
    int state_moved = 0;
    if (!have_prev) { /* the baseline: everything once */
        for (uint32_t row = 0; row < 0x1C00; row += 256) {
            char line[1100];
            int at = snprintf(line, sizeof line, "cal f%llu k=%04x a%08x:", (unsigned long long)rt_frame_count,
                              (unsigned)SDL_GetAtomicInt(&keys_cache), 0x02119A00u + row);
            for (uint32_t i = 0; i < 256 && at < (int)sizeof line - 3; i++)
                at += snprintf(line + at, sizeof line - at, "%02x", ram[row + i]);
            rt_log("%s", line);
        }
        for (uint32_t row = 0; row < 0xA00; row += 256) {
            char line[1100];
            int at = snprintf(line, sizeof line, "stat a%08x:", 0x02072800u + row);
            for (uint32_t i = 0; i < 256 && at < (int)sizeof line - 3; i++)
                at += snprintf(line + at, sizeof line - at, "%02x", stt[row + i]);
            rt_log("%s", line);
        }
        /* once per battle: the members' structs through the pointer array - the character ids live in them */
        for (int slot = 0; slot < 4; slot++) {
            uint32_t mp_ = rt_r32(GAME_ADDR(0x020728fcu, 0x0207291cu) + 4u * (uint32_t)slot);
            if (mp_ < 0x02000000u || mp_ >= 0x02400000u) { rt_log("member struct %d: none (%08x)", slot, mp_); continue; }
            const uint8_t *ms = &rt_main_ram[mp_ & (RT_MAIN_RAM_SIZE - 1)];
            for (uint32_t row = 0; row < 0x100; row += 128) {
                char line[1100];
                int at = snprintf(line, sizeof line, "mstruct %d +%03x:", slot, row);
                for (uint32_t i = 0; i < 128 && at < (int)sizeof line - 3; i++)
                    at += snprintf(line + at, sizeof line - at, "%02x", ms[row + i]);
                rt_log("%s", line);
            }
        }
        /* once per battle: the scene's widget records (the game's own UI model) */
        uint32_t scene = rt_r32(GAME_ADDR(0x02041bd0u, 0x02041bf0u));
        if (scene >= 0x02000000u && scene < 0x02400000u) {
            const uint8_t *recs = &rt_main_ram[(scene + 0xaf64u) & (RT_MAIN_RAM_SIZE - 1)];
            if (((scene + 0xaf64u) & (RT_MAIN_RAM_SIZE - 1)) + 41 * 0x9c <= RT_MAIN_RAM_SIZE)
                for (int i = 0; i < 41; i++) {
                    const uint8_t *r = recs + i * 0x9c;
                    char line[1100];
                    int at = snprintf(line, sizeof line, "rec %02d:", i);
                    for (int b = 0; b < 0x30 && at < (int)sizeof line - 3; b++)
                        at += snprintf(line + at, sizeof line - at, "%02x", r[b]);
                    rt_log("%s", line);
                }
        }
        have_prev = 1;
        state_moved = 1;
    } else {
        for (uint32_t row = 0; row < 0x1C00; row += 256)
            if (memcmp(ram + row, prev_state + row, 256)) {
                state_moved = 1;
                char line[1100];
                int at = snprintf(line, sizeof line, "cal f%llu k=%04x a%08x:", (unsigned long long)rt_frame_count,
                                  (unsigned)SDL_GetAtomicInt(&keys_cache), 0x02119A00u + row);
                for (uint32_t i = 0; i < 256 && at < (int)sizeof line - 3; i++)
                    at += snprintf(line + at, sizeof line - at, "%02x", ram[row + i]);
                rt_log("%s", line);
            }
        for (uint32_t row = 0; row < 0xA00; row += 256)
            if (memcmp(stt + row, prev_static + row, 256)) {
                char line[1100];
                int at = snprintf(line, sizeof line, "stat a%08x:", 0x02072800u + row);
                for (uint32_t i = 0; i < 256 && at < (int)sizeof line - 3; i++)
                    at += snprintf(line + at, sizeof line - at, "%02x", stt[row + i]);
                rt_log("%s", line);
            }
    }
    if (state_moved && bottom && (frames & 1)) { /* the game's bottom screen, when the state moved */
        SDL_Surface *s = SDL_CreateSurface(256, 192, SDL_PIXELFORMAT_ABGR8888);
        if (s) {
            memcpy(s->pixels, bottom, 256 * 192 * 4);
            char path[1100];
            snprintf(path, sizeof path, "%s/ds_%04d.bmp", dir, diag_n);
            SDL_SaveBMP(s, path);
            SDL_DestroySurface(s);
        }
    }
    memcpy(prev_state, ram, 0x1C00);
    memcpy(prev_static, stt, 0xA00);
    diag_n++;
}

void bui2_vblank(void) {
    SDL_SetAtomicInt(&ov3_cache, rt_overlay_resident(3) ? 1 : 0);
    SDL_SetAtomicInt(&keys_cache, (int)rt_r16(0x04000130u)); /* KEYINPUT: the game thread reads the bus */
    if (!art_ready && !art_failed) load_art();
    if (!font_ready && !font_failed) msg_load();
    place_messages();
    int c = SDL_GetAtomicInt(&command_write);
    if (c && SDL_CompareAndSwapAtomicInt(&command_write, c, 0)) {
        if (bw_ok()) {
            int slot = acting();
            if (slot >= 0) rt_w8(bw + 0x2372u + (uint32_t)slot, (uint32_t)(c - 1));
            SDL_SetAtomicInt(&command_written, 1);
        }
    }
}

int bui2_lit_at(int bx, int by) {
    BuiState st = state_now();
    int slot = acting();
    if (!bw_ok()) return 0;
    switch (st) {
    case BUI_COMMANDS: {
        int cur = slot >= 0 ? (int)rt_r8(bw + 0x2372u + (uint32_t)slot) : -1;
        for (int r = 0; r < CMD_COUNT; r++)
            if (bx >= DS_CMD_X && bx < DS_CMD_X + DS_CMD_W && by >= DS_CMD_Y + r * DS_CMD_PITCH &&
                by < DS_CMD_Y + r * DS_CMD_PITCH + DS_CMD_H)
                return r == cur;
        return 0;
    }
    case BUI_TECHS: {
        if (slot < 0) return 0;
        int row = (int)rt_r8(bw + 0x2375u + (uint32_t)slot);
        for (int r = 0; r < TECH_SHOWN; r++)
            if (bx >= DS_TECH_X && bx < DS_TECH_X + DS_TECH_W && by >= DS_TECH_Y + r * DS_TECH_PITCH &&
                by < DS_TECH_Y + r * DS_TECH_PITCH + DS_TECH_H)
                return r == row;
        return 0;
    }
    case BUI_ITEMS: {
        int cur = (int)rt_r8(bw + 0x237bu);
        for (int k = 0; k < ITEM_COUNT; k++) {
            int r = k / 2, c = k % 2;
            if (bx >= DS_ITEM_X + c * DS_ITEM_PX && bx < DS_ITEM_X + c * DS_ITEM_PX + DS_ITEM_W &&
                by >= DS_ITEM_Y + r * DS_ITEM_PY && by < DS_ITEM_Y + r * DS_ITEM_PY + DS_ITEM_H)
                return k == cur;
        }
        return 0;
    }
    case BUI_TARGETS: {
        int cur = (int)rt_r8(bw + 0x2393u);
        for (int k = 0; k < TGT_COUNT; k++) {
            int r = k / 2, c = k % 2;
            if (bx >= DS_ITEM_X + c * DS_ITEM_PX && bx < DS_ITEM_X + c * DS_ITEM_PX + DS_ITEM_W &&
                by >= DS_TGT_Y + r * DS_TGT_PITCH && by < DS_TGT_Y + r * DS_TGT_PITCH + DS_TGT_H)
                return k == cur;
        }
        return 0;
    }
    case BUI_IDLE:
        for (int k = 0; k < 3; k++)
            if (bx >= DS_PANEL_X + k * DS_PANEL_PITCH && bx < DS_PANEL_X + k * DS_PANEL_PITCH + CARD_W &&
                by >= 0 && by < CARD_H)
                return 1;
        return 0;
    default: return 0;
    }
}

/* The layer's size over a picture showing cw x ch pixels (battle_ui.c's, kept: Original size is the picture's
 * own; Zoomed out text at Original size, 192 rows at the picture's ratio). */
void bui2_size(int cw, int ch, int zoom_ui, int *w, int *h) {
    *w = zoom_ui ? (cw * 192 + ch / 2) / ch : cw;
    *h = zoom_ui ? 192 : ch;
    if (*w < 256) *w = 256;
    if (*h < 192) *h = 192;
}
