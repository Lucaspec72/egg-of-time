# Enhanced Battle UI v2 — design (harness phase)

Status: **design + test renders only**. Nothing is wired into the port. The renderer
lives at `egg-of-time\tools\battle_ui_preview\v2\v2_preview.py` and writes 1920×1080
frames + a per-frame hit-rect list (the input contract) to
`tools\battle_ui_preview\v2\out\`.

## What we kept from the port developer's unused implementation

The disabled `battle_ui_mem.c` already had the right shape, and everything it got
wrong is now fixed by the DS-parity work:

| Old (`battle_ui_mem.c`) | v2 |
|---|---|
| The layer is a wide landscape picture, the middle left black, only the 4 corners occupied | Kept, but the corners are **edge-anchored** and the middle is the battle action |
| The state machine from ov000 BSS (`BU_ACTIVE/BU_SLOT/BU_LIST/BU_TARGET`, cursors, counts) | Kept verbatim - every byte re-verified against the diag captures (see `BATTLE_UI_KNOWLEDGE_BASE.md` §4) |
| Labels from `bui_name(kind, index)` (ROM text in the port, sample names in the PC harness) | Kept - the harness stub returns the decoded `sfc_btl.msg` strings; the ROM `.msg` lookup is the port-side implementation |
| Portraits + run glyph copied from the DS bottom screen as a read-only atlas (`art_cell`) | **Dropped** - v2 draws them from the ROM `chricon`/`bticon` cells directly (no bottom-screen dependency at all); each portrait uses its own palette row |
| Party panel pitch `8 + 84*m` | Fixed: 80 (verified; 84 was the old wrong measurement) |
| Boxes drawn with `ui_panel_in` (generic steel) | Replaced with the game's own window-frame 9-slice (`obj_win_btl[1]/[4]` art, palette rows 0/1, the shadow row, rounded gauge caps) - byte-verified against the diag captures |
| A fixed 341x192 harness layer | Any w×h; elements are edge-anchored and scale with an integer art factor |
| The top-screen battle textbox unhandled (it could draw under the UI) | Handled: see "The battle message box" |

## The layout (edge-anchored, 1920×1080 reference)

Everything is placed by `(anchor, margin_x, margin_y, size)`; nothing is centred on
absolute coordinates. `S` is the integer art scale (`S = H / 216`, so 5 at 1080p:
one DS pixel = 5 screen pixels). `M = 6*S` is the screen margin. The middle of the
screen stays free: the battle action lives there.

```
+------------------------------------------------------------------+
| [Run][message/help bar................]          [battle msg box] |
|                                                                  |
|                         BATTLE ACTION                            |
|                                                                  |
| [party][party][party]            [list rows / target grid] [Back]|
|                        [commands: Attack/Tech/Item]       [Back] |
+------------------------------------------------------------------+
```

- **Top-left**: the Run/L+R corner box (the DS 32×23 corner cell at 5x = 160×115)
  with the help/message bar beside it (the same 23-row frame, 9-sliced to fill the
  remaining width up to the message box).
- **Top-right**: the reproduced battle message box (the game's top-screen info
  textbox), 9-sliced, 4 text rows tall, width ~55% of the screen. Appears/hidden
  from RAM (below).
- **Bottom-left**: the party cards, one per party member, 80×32 art at 5x = 400×160,
  in a row: portrait (chricon, per-cell palette row), HP/MP digits (natural
  advance), the ATB gauge (black track, white line, rounded caps, blue fill).
- **Bottom-right**: per state:
  - commands: three 76×35 buttons stacked (Attack/Tech/Item), the teal bracket on
    the cursor one, Back below the stack;
  - techs: three full-width 240×23 rows (name left, caster portrait + MP cost
    right), the teal rail on the cursor row, Back below;
  - items: the 2×4 grid of 116×23 cells (name left, white quantity right), the teal
    bracket on the cursor cell, the scroll arrow, Back below;
  - targets: the Attack bar (240×23, naming the aimed command) above a 2×3 grid of
    116×31 cells (the enemy name centred, its HP gauge with the gold fill and
    rounded caps), the teal bracket on the cursor cell, Back below.
- **Back** is always the bottom-right corner element (48×14 art at 5x).

The stack grows upward from the bottom-right: `stack_bottom = H - M - Back_h`, the
rows above it. Because every element is anchored, a different resolution only
changes `S` and the free middle; the corners never move.

## The data contract (RAM -> UI)

All verified against the diag captures (`DIAG_CAPTURE\captures`, `CAPTURE_INDEX.txt`;
details in `BATTLE_UI_KNOWLEDGE_BASE.md` §4). USA addresses, JP = +0x20 unless noted.

| UI data | Source | Notes |
|---|---|---|
| Battle running | overlay 3 resident && `!0x02119520` | the UI renders nothing outside a battle |
| Menu open | `0x0211afb8 == 3` (2 = no menu) | idle = the panels + bar only |
| State | `0x0211af89` (targets) -> `0x0211af71` (1 techs / 2 items) -> commands | |
| Acting member | `0x0211af6b` (0xFF none) | whose panel is "ready" / whose commands |
| Command cursor | `0x0211af72 + m` | 0 Attack, 1 Tech, 2 Item |
| Tech page | `0x0211af7e + m` top, `0x0211af75 + m` row, `0x0211b0a2 + m` count | |
| Item page | `0x0211af7c` top, `0x0211af7b` cur | |
| Target cursor | `0x0211af93` | index over the live enemy slots |
| Party member i | id `0x0207291c-0x20+i` (0x80 empty); maxHP/HP/maxMP/MP at `0x0207291c+i*0x60` (+0/+2/+4/+6); **live** HP/MP at `(*0x02118c0c)+i*0x80+3/+7`, down at +0x1d bit7 | the panels show the live battle values |
| ATB gauge | `(*0x02118c0c)+0x1000+0x5d2+i` cur, `+0x5e0+i` max | black track, white line, rounded caps |
| Inventory | `0x02072fc0 + 4*n` (u16 id, u16 qty), `0x40xx` = consumable | the item grid's contents |
| Learned techs | `0x02073127` (31 bytes) | with `0x0211b0a2+m` for the count |
| Enemies | `0x02119c00 + 0x80*slot`: +0 species id, +3 HP u16, +5 maxHP u16 | live slots in order = the target cells |
| Window design | `CONFIG(0x020708d0)->byte1 & 7` | swaps the frame palette/tilesets only |
| Names / descriptions | `bui_name(kind, ordinal)`; port = the `.msg` lookup (`msg/big/sfc_item.msg`, `tech.msg`, `monster.msg`, `msg/small/sfc_btl.msg`), harness = the decoded sample strings | the one genuinely open item |

## The battle message box (the top-screen info textbox)

In DS mode the battle's info text (the action messages) is a text window that the
game places on **either screen** - that is the inconsistency: `0x02075e30`
(MESSAGE_PLACE, JP +0x20) reads 0 = bottom, 1 = top, and the game flips it
(context: the old port already forces it to 1 while its one-screen UI is open and
restores it on close, so the mechanism is proven).

v2 plan:
1. **Force it to the top** while the Enhanced UI is open (write 1 to
   MESSAGE_PLACE at VBlank, restore on close) - the bottom screen is ours, the
   message must never render there.
2. **Suppress the top-screen rendering of that window** so it can never sit under
   or clash with anything: prefer the game's own blanking mechanism
   (`ov000 0x0210da58` rewrites the per-scanline window tables - the same tables
   `widescreen.c` already snapshots/restores); renderer-side row masking in
   `video.c`'s top-screen compose is the fallback if the tables cannot be
   redirected. Either way the suppress region is derived from the same bytes that
   place the window, never from pixels.
3. **Reproduce it in the harness UI** as the top-right anchored box: the same
   frame 9-slice, the message text inside (4 rows), shown while the game has a
   message queued (`0x0211afb8`/the window id at `(*0x02118c0c)+0xb0` and the
   message-step state), hidden otherwise. The exact "message queued" byte needs
   one calibration pass; the harness stub shows it for the frames where the
   captures show the box.

## The input contract (sketched, unchanged from the old design)

Every drawn element that answers input registers a hit rect
`(x0, y0, x1, y1, action, bx, by, lit)`:
- `BUI_HIT_RUN` (the run box: held L+R), `BUI_HIT_BACK` (a tap = B),
- `BUI_HIT_COMMAND` (a tap writes `0x0211af72+m` and injects A),
- `BUI_HIT_ENTRY` (a tap writes TOP/CUR and injects a touch at the game's own
  rect for that entry),
- `BUI_HIT_SWITCH` (a party card: makes that member the acting one).
The renderer writes the per-frame hit list next to the frame
(`out/hits_<frame>.json`) so the harness phase can validate them before anything
is wired into the port.

## The test renders

`v2_preview.py` renders, at 1920×1080: `v2_idle`, `v2_commands`,
`v2_commands_msg` (the message box visible), `v2_techs`, `v2_items`,
`v2_targets`, plus `v2_sheet.png` (a downscaled contact sheet) and the hit JSON
files. All art is the real ROM cells at the integer scale; no bottom-screen
pixels are read anywhere.
