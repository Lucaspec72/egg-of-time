/* PC-only harness for the deterministic Enhanced battle UI (runtime/battle_ui_mem.c).
 *
 * It feeds synthetic game RAM through the real rt_r8/rt_r16 accessors, renders one BMP per
 * menu state and prints the hit rectangles. No ROM, no emulator, no bottom screen.
 *
 *   clang -std=c11 -I tools/shim -I runtime tools/battle_ui_mem_test.c \
 *         runtime/battle_ui_mem.c runtime/ui_panel.c runtime/ui_font.c -o battle_ui_mem_test.exe
 *   battle_ui_mem_test.exe <output dir>
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "dispatch.h"
#include "battle_ui_mem.h"
#include "ui_font.h"
#include "ui_panel.h"
#include "ui_text.h"

/* ---- the few globals the runtime's inline memory readers need ---- */
uint8_t rt_main_ram[RT_MAIN_RAM_SIZE];
uint32_t rt_dtcm_base = 0x027ff000u;
RtRom rt_rom = {0};
int rt_overlay_resident(int id) { (void)id; return 1; }
uint32_t rt_r8_slow(uint32_t a) { (void)a; return 0; }
uint32_t rt_r16_slow(uint32_t a) { (void)a; return 0; }
uint32_t rt_r32_slow(uint32_t a) { (void)a; return 0; }
void rt_w8_slow(uint32_t a, uint32_t v) { (void)a; (void)v; }
void rt_w16_slow(uint32_t a, uint32_t v) { (void)a; (void)v; }
void rt_w32_slow(uint32_t a, uint32_t v) { (void)a; (void)v; }

/* ---- stand-ins for the game's text (the real runtime font is compiled in) ---- */
const char *ui_text(const char *s) { return s; }
int display_ui_language(void) { return 0; }

void bui_name(int kind, int index, char *buf, size_t n) {
    static const char *const members[] = {"Myanne", "Marle", "Lucca", " Frog ", "Robo"};
    static const char *const techs[] = {"Cyclone", "Slash", "Aura", "Water", "Fire", "Lightning"};
    static const char *const monsters[] = {"Imp", "Rat", "Zombie", "Skeleton", "Octopus", "Bat"};
    static const char *const items[] = {"Potion", "Mid-Potion", "Ether", "Hi-Ether", "Tonic", "Revive"};
    const char *s = "?";
    switch (kind) {
    case BUI_NAME_MEMBER: s = members[index % 5]; break;
    case BUI_NAME_TECH: s = techs[index % 6]; break;
    case BUI_NAME_TARGET: s = monsters[index % 6]; break;
    case BUI_NAME_ITEM: {
        static const int ids[] = {0x4001, 0x4002, 0x4004, 0x4006, 0x4008, 0x4010};
        int k = 0;
        for (unsigned i = 0; i < 6; i++) if (ids[i] == index) k = (int)i;
        s = items[k];
        break;
    }
    }
    snprintf(buf, n, "%s", s);
}

/* ---- BMP output (24-bit, bottom-up) ---- */
static void dump(const char *dir, const char *name, uint32_t *px, int w, int h) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.bmp", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); return; }
    unsigned row = (unsigned)(w * 3), pad = (4 - row % 4) % 4;
    unsigned size = 54 + (row + pad) * (unsigned)h;
    unsigned char hdr[54] = {0};
    hdr[0] = 'B', hdr[1] = 'M';
    hdr[2] = (unsigned char)size, hdr[3] = (unsigned char)(size >> 8);
    hdr[4] = (unsigned char)(size >> 16), hdr[5] = (unsigned char)(size >> 24);
    hdr[10] = 54, hdr[14] = 40;
    hdr[18] = (unsigned char)w, hdr[19] = (unsigned char)(w >> 8);
    hdr[22] = (unsigned char)h, hdr[23] = (unsigned char)(h >> 8);
    hdr[26] = 1, hdr[28] = 24;
    fwrite(hdr, 1, sizeof hdr, f);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t c = px[y * w + x];
            unsigned char bgr[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
            fwrite(bgr, 1, 3, f);
        }
        for (unsigned p = 0; p < pad; p++) fputc(0, f);
    }
    fclose(f);
}

/* ---- synthetic game RAM ---- */
#define WON 0x02119520u
#define ACTIVE 0x0211afb8u
#define SLOT 0x0211af6bu
#define TARGET 0x0211af89u
#define LIST 0x0211af71u
#define CMD 0x0211af72u
#define TROW 0x0211af75u
#define TTOP 0x0211af7eu
#define TCNT 0x0211b0a2u
#define ICUR 0x0211af7bu
#define ITOP 0x0211af7cu
#define TCUR 0x0211af93u
#define INV 0x02072fc0u
#define STATS 0x0207291cu
#define PARTY (STATS - 0x20u)
#define ENEMIES 0x02119c00u

static void w8(uint32_t a, int v) { rt_main_ram[a & (RT_MAIN_RAM_SIZE - 1)] = (uint8_t)v; }
static void w16(uint32_t a, int v) {
    w8(a, v & 0xFF);
    w8(a + 1, (v >> 8) & 0xFF);
}

static void setup(int member, int cmd_cur, int list, int target, int target_cur) {
    memset(rt_main_ram, 0, sizeof rt_main_ram);
    strcpy(rt_rom.code, "YQUE");
    w8(WON, 0), w8(ACTIVE, 3), w8(SLOT, member);
    w8(TARGET, target), w8(LIST, list), w8(CMD + member, cmd_cur);
    w8(TROW + member, 1), w8(TTOP + member, 0), w8(TCNT + member, 5);
    w8(ICUR, 2), w8(ITOP, 0), w8(TCUR, target_cur);
    static const int ids[] = {0x4001, 0x4002, 0x4004, 0x4006, 0x4008};
    for (int i = 0; i < 5; i++) { w16(INV + 4 * i, ids[i]); w16(INV + 4 * i + 2, 3); }
    for (int i = 0; i < 3; i++) {
        w8(PARTY + i, i);
        w16(STATS + 0x60 * i, 96), w16(STATS + 0x60 * i + 2, 57);
        w16(STATS + 0x60 * i + 4, 12), w16(STATS + 0x60 * i + 6, 8);
    }
    for (int i = 0; i < 3; i++) w16(ENEMIES + 0x80 * i + 3, 30 + i * 10);
}

int main(int argc, char **argv) {
    if (argc != 2) { printf("usage: battle_ui_mem_test <output dir>\n"); return 2; }
    const char *dir = argv[1];
    enum { W = 341, H = 192 };
    static uint32_t layer[W * H];
    static BuiHit hits[64];
    struct Case { const char *name; int member, cmd, list, target, tcur, want; } cases[] = {
        {"idle",        0, 0, 0, 0, 0, BUI_IDLE},
        {"commands_a",  0, 0, 0, 0, 0, BUI_COMMANDS},
        {"commands_t",  0, 1, 0, 0, 0, BUI_COMMANDS},
        {"commands_i",  0, 2, 0, 0, 0, BUI_COMMANDS},
        {"commands_p2", 1, 1, 0, 0, 0, BUI_COMMANDS},
        {"techs",       0, 0, 1, 0, 0, BUI_TECHS},
        {"items",       0, 0, 2, 0, 0, BUI_ITEMS},
        {"targets",     0, 0, 0, 1, 1, BUI_TARGETS},
        {"results",     0, 0, 0, 0, 0, BUI_NONE},
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct Case c = cases[i];
        setup(c.member, c.cmd, c.list, c.target, c.tcur);
        if (c.want == BUI_NONE) w8(WON, 1);
        if (c.want == BUI_IDLE) w8(SLOT, 0xFF);
        BuiState got = BUI_NONE;
        int n = bui_mem_compose(layer, W, H, hits, 64, &got);
        printf("%-12s state=%d hits=%d", c.name, (int)got, n);
        if (got != c.want) printf("  WANT %d", c.want), failed = 1;
        for (int k = 0; k < n; k++)
            printf("  [%d:%d,%d,%d,%d->%d]", hits[k].action, hits[k].x0, hits[k].y0, hits[k].x1,
                   hits[k].y1, hits[k].bx);
        printf("\n");
        dump(dir, c.name, layer, W, H);
    }
    printf(failed ? "battle_ui_mem: FAILED\n" : "battle_ui_mem: all passed\n");
    return failed;
}
