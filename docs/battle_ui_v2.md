# The Enhanced Battle UI (v2) — status and how to work on it

**Status: disabled and hidden.** The build compiles without it (`EGG_BATTLE_UI=OFF`, the
default), the game runs its own battle menu, and the Battle UI option stays out of System
Settings. Everything here is kept so the next iteration starts from knowledge, not from
scratch.

## What it was

A replacement for the game's bottom-screen battle menu, drawn by the port itself from the
game's RAM state and ROM art — the bottom screen is never read. One screen shows the
battle picture; over it:

- **Party cards** (bottom-left, stacked upward, the first member on top): the portrait,
  live HP/MP, the ATB gauge, and a white pulse outline on the acting member.
- **The root menu** (bottom-right): the game's own steel buttons (Attack / Tech / Item)
  with its bracket cursor.
- **Submenus** (techs / items / targets) at half the base UI's pixel size: the layer is
  2× the picture's pixels, the base UI composes 1:1 and doubles onto it, the submenus draw
  1:1 there — the same art, half the size on screen.
- **Enemy panel**: the species' real name (`monster.msg[species]`), a HP damage bar.
- The Run box, the Back box, the info bar, and the last-frame hold (the UI does not blink
  out while the game transitions or bank-switches overlays).

`docs/battle_ui_v2_design.md` holds the original design; `docs/battle_hooks.md` is the RAM
map (state machine, party ids, enemies, messages) — the deeper the dive, the more is
verified there.

## How to enable it

```
cmake -DEGG_BATTLE_UI=ON ...
```
(or `-DEGG_BATTLE_UI=OFF` to build without it entirely). When on, System Settings shows
the **Battle UI** option again (Enhanced / Classic); the ini's `battleui=` key still
stores it. When off, the option is hidden and the value forced to Classic — the v2 code
is not even in the build.

The Switch build now carries the **on-device game-library builder** (independent of the
flag above): the pipeline's C copies and TinyCC in process, no child tools. The shipped
`game/eggoftime_game.so` + `game/build.id` keep the first start from building; a different
ROM, a translation patch, a new NRO or a damaged library on the SD rebuild it (a few
minutes, once). The kit's data files (kit/config, kit/recomp, kit/include, kit/tcc) ship
in the Switch release zip next to the NRO.

The harness (no console needed) renders the layouts against real assets:
`tools/battle_ui_preview/v2/v2_preview.py`.

## What works

- **State machine** (`bw+0x236B` open/closed, `+0x2371` list, `+0x2389` targets, the
  cursors, the tech top/count) — verified on console; see battle_hooks.md.
- **Party roster from frame one**: the character id per slot is a u16 at
  `*(bw+0x10) + 0x176 + slot*2` (0x80 = empty), read by the game's own battle init
  (`ov000 0x02111BB8`), cross-checked against the static stat rows.
- **Enemy names**: an enemy actor's byte +0 is the species id, and `monster.msg[species]`
  is the name, directly (verified: [13] = "Green Imp", [16] = "Roundillo").
- **Enemy HP** at actor +3; the maximum latched from the first sighting (they arrive at
  full HP — a damage bar).
- **Steam translations**: the served files (any `steamlang`) reach the port's own text
  readers (`gfx_rom_bytes`), and the msg loaders re-read when the served language changes.
- **Cursor blink**: decoded from `menu/obj/btcursor.NANR` — the game's cursor animates by
  swapping two adjacent cells (2k / 2k+1) every 4 ticks; the port replays that pair.

## What broke the last iteration (the reason it is parked)

- **The item menu's mapping**: the game's item page indexes a runtime list that is *not*
  a plain scan of the inventory array at `0x02072FC0` (the scan produced the wrong items).
  The game's own list location is still unknown — find it in ov003 (the item-menu code
  reads it through the game context) and the items work.
- The top-screen **message bar** is not drawn yet: the game's message area is decoded
  (`*(0x0207B518) + 0xA000`: the id byte +0xAA16, the advance flag +0xAA17, the text
  buffer +0xAD00, the typewriter counter B518+0x801F) and `rt_font_draw_glyph` captures
  every glyph into a ring (font, buffer, x, y, colour, glyph, ticks) — with
  `EGG_MSGCAP=1` in `egg_env.txt` it also logs one battle's glyphs. The capture
  identifies the message window's buffer; the bar (with the typewriter reproduced from
  the game's own timing) is the next build after that.

## Where the code is

- `runtime/battle_ui_v2.c` — the whole UI (state, art, compose, the game-thread vblank,
  the glyph capture's read side).
- `runtime/battle_ui.h` — the contract header (BuiState/BuiHit, the bui2_* API).
- `runtime/display.c` — `battle_ui_frame`, `draw_battle_ui`, the tap entry points; all
  guarded by `#if EGG_BATTLE_UI`.
- `runtime/sched.c` — `bui2_vblank()` on the game thread (the art/msg loading point).
- `tools/recomp/overrides.txt` — `rt_font_draw_glyph` wraps main `0203d518`.
- The diag tools: `EGG_MSGCAP` (the glyph capture log), `EGG_UI_SHOTS` (the composed
  layer as BMPs), `EGG_TOUCH_POS` (the tap-mapping probes).
