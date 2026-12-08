# Battle hook library (research draft)

Goal: catalog everything the runtime can know about a Chrono Trigger DS battle
from emulated game memory, so the Enhanced battle UI can stop guessing state
from bottom-screen pixels. Research only — no gameplay code changed by this
document.

Conventions: addresses are USA (YQUE) unless noted. Overlay-0 BSS is
`0x02118c00–0x0211b460`; addresses there are only meaningful while overlay 0
is resident (`rt_overlay_resident(0)`). JP (YQUJ) offsets often differ.

## Highest-value: overlay-0 battle state bytes (documented upstream)

Source: `power-pudu/egg-of-time` `DESIGN.md`, derived from VBlank RAM dumps
alongside screenshots. Confidence: high unless stated.

| Address | Width | Meaning | Notes |
|---|---|---|---|
| `0x0211af6b` | byte | Member currently being commanded: 0–2, `0xFF` none | EoT already writes it for Auto Battle |
| `0x0211af71` | byte | List open: `1` = techs, `2` = items | **Primary state hook** |
| `0x0211af72 + member` | byte | Command under member's cursor: 0 Attack, 1 Combo, 2 Item | JP `0x0211af92` |
| `0x0211af75 + member` | byte | Tech list: chosen entry in the visible page | |
| `0x0211af7e` | byte | Tech list: first entry shown (scroll) | |
| `0x0211af7b` | byte | Item list: chosen entry in page | |
| `0x0211af7c` | byte | Item list: first entry shown | |
| `0x0211af89` | byte | Target-choice open (also Classic-mode item-list flag) | |
| `0x0211b0a2 + member` | byte | Per-member tech count | **Empty-tech hook** |
| `0x02119520` | byte | Battle-won / battle-scene flag | address is in ov000 BSS; verify |

No single documented "battle phase" byte exists beyond these flags. Combine
`0x0211af71` (list), `0x0211af89` (targets), command bytes and overlay 3
residency to derive the UI state.

## Already used by the port (to be catalogued in full by the code-inventory pass)

- `0x020708d0`: config pointer; Game Mode = byte 2 bit 7 (Classic), Battle Mode
  = byte 0 bit 6 (Wait), Movies = byte 2 bits 3–4. Validate `cfg >> 24 == 0x02`.
- `0x02075e30` (JP `0x02075e50`): battle message placement: 0 bottom, 1 top.
- `0x0207088c`: current scene's secondary base; battle UI/HUD data at `+0xd748`.
- `0x0207b518`: field room map; battles reuse `+0x1000`.
- `0x0207291c` etc.: party HP/MP/EXP/level, stride `0x60` (cheat-code derived).
- `0x02072fc0 + 4*slot`: item inventory slots (cheat-code derived).
- `0x02073127`: learned techs (cheat-code derived).
- `0x021de0ec`: ov003 battle-menu position flag (medium confidence; outside
  mapped ov003 span, verify).

## Rendering facts (for later content hooks)

- Battle runs inside the field scene; commands are screen-space sprites,
  gauges/damage/characters are world sprites.
- Scene draw: main `0x02041940`; renderer surface at `*(0x0207088c)+0xd748`.
- Battle HUD sprite list: main `0x02041a34`; panel rows: top <60, bottom ≥132.
- Damage numbers: main `0x0203ce98`, placement `0x0203cf4c`, ov003 `0x0214a2a2`.
- Battle effect window blanking: ov000 `0x0210da58`.
- DS bottom-screen layouts (composition-verified): party panels 80×32 at
  x=8/88/168, y=0 (pitch 80, art height 32); command buttons 76×36 at
  y=36/76/116, columns x=8/88/168; tech rows 240×24 from y=64, pitch 26;
  items 2 columns from y=44 (116×24 in 120×32 cells); target header y≈36 +
  2×3 grid; static help bar (32,168,192,24) with Run/Back as OBJ cells;
  teal frame base `(24,198,173)` but the pulse is multi-hue (btcursor.NANR).

## Open questions

- Does `0x0211af71` stay set during enemy actions and transitions? If yes,
  state gating becomes trivial; if not, need a fallback derived from overlay 3.
- Exact semantics of `0x0211af89` in target selection vs Classic item list.
- JP offsets for all fields except `0x0211af92` are unknown.
- Whether any address gives the "no help bar" condition that currently makes
  `state_of()` return `BUI_NONE`.

## Existing hooks already in the runtime (code inventory)

Canonical source is `egg-of-time/runtime/`; `GAME_ADDR(usa,jp)` picks JP by ROM
code, so USA entries generally cover Europe too. Confidence "verified" = used
in shipped code; "documented" = upstream design notes; "guessed" = explicitly
labelled as such upstream.

### Scene / battle detection
- `rt_dispatch.c:124-130` `rt_overlay_resident(id)` — code-signature check, not
  RAM. `id==3` = battle, `id==0` = field/battle data. Gate for all battle hooks.
- `single_screen.c:163` `CURRENT_SCENE = GAME_ADDR(0x0207088c,0x020708ac)` —
  running scene's secondary base. Vtables at `:165-210` classify the scene;
  `SCENE_FIELD` = `GAME_ADDR(0x02115558,0x02115578)` with overlay 0 resident
  (towns, maps and battles).
- Arena vtables (USA-only constants) at `single_screen.c:150-161`;
  Extras `ov009` vtables at `:216-228`.
- `BATTLE_WON 0x02119520` — 0 during battle, 1 from the last enemy's fall to
  the end; read at `single_screen.c:1981`. USA-only hardcoded, medium-high.
- `BATTLE_MENU_BOTTOM 0x021de0ec` — guessed ov003 flag (menu at bottom when
  byte == 1); `widescreen.c:1645`. Lowest confidence, USA-only.

### Save configuration / Game Mode
- `CONFIG = GAME_ADDR(0x020708d0,0x020708f0)` — pointer; Game Mode byte 2 bit 7
  (Classic), Battle Mode byte 0 bit 6 (Wait), Movies byte 2 bits 3-4.
  `hold_battle_mode()` (`single_screen.c:388-397`) writes it outside battle.
- `MOVE_CFG_ADDR` same pointer, byte 2 bits 5-6 = Movement (`ns2_analog.c`).

### Battle list bytes (all `rt_r8`/`rt_w8`, applied at VBlank)
From `battle_list.c:36-41,106-123`; JP pairs given:
- `LIST_SLOT 0x0211af6b / 0x0211af8b` — acting member (0-2).
- `TECH_ROW 0x0211af75 / 0x0211af95` + member — chosen row on page.
- `TECH_TOP 0x0211af7e / 0x0211af9e` + member — first tech shown.
- `TECH_COUNT 0x0211b0a2 / 0x0211b0c2` + member — tech count (**empty-tech hook**).
- `ITEM_CUR 0x0211af7b / 0x0211af9b` — chosen item on page.
- `ITEM_TOP 0x0211af7c / 0x0211af9c` — first item shown.
- `COMMAND_CUR 0x0211af72 / 0x0211af92` + member — chosen command
  (0 Attack, 1 Combo/Tech, 2 Item).
- `MESSAGE_PLACE 0x02075e30 / 0x02075e50` — 0 bottom, 1 top; forced to 1 while
  the one-screen UI is active, restored when it closes.

### Party / battle copies / rewards
- **CHARACTER IDS (verified 2026-12-06 from the battle init `ov000 0x02111BB8`):** the
  battle-state block `*(bw+0x10)` holds a **u16 per party slot at `+0x176 + slot*2`** —
  the character id (0 Crono .. 6 Magus), **bit 7 of the low byte (`0x80`) = the slot is
  empty**. The init validates the same way: it indexes the static stat rows with the id
  (`0x0202B1E4(ctx, id)` = `ctx + 0x88C + id*0x60`, i.e. `STATS + id*0x60`) and copies
  the row into the actor. `battle_ui_v2.c` reads this directly and cross-checks the
  row's (max HP, max MP) against the member's live values; a stat-row match is only the
  fallback.
- **THE ENEMY SPECIES: an enemy actor's byte +0 IS the species id** (the party's
  actor+0 holds a stat byte instead — the same field, different meaning per side).
  **The name is monster.msg's string at that index, directly** (verified from the
  ROM: `monster.msg[13]` = "Green Imp" = the captured species 0x0d; [16] = Roundillo;
  380 strings, 4 language slots, English = slot 1). The game's own DS target list shows
  these names. `battle_ui_v2.c` draws `msg_glyphs(&msg_monster, species, ...)` directly
  (`foe_fallback` only labels species the file lacks).
- **THE ACTOR STRUCTS** `*(bw+0xC) + slot*0x80` (the party = slots 0–2 at
  `0x02119A80`, the enemies = the following slots at `0x02119C00`, 0x80 each):
  `+3` HP (u16), `+5` max HP (u16), `+7` MP (u16), `+9` max MP (u16), `+0xB..0x12` =
  more stat bytes, `+0x1D` bit 7 = down (KO), `+0x1E/0x21/0x26` = other status bits.
- **ENEMY HP/MAX: actor `+3` = HP (u16), `+5` = max HP (u16)** — the same layout the
  party's init writes (the stat rows hold the current group at +8..+0xF: max HP, HP,
  max MP, MP — the actors copy from it). The targets' gauge reads exactly these.
- `STATS = GAME_ADDR(0x0207291c,0x0207293c)` - 7 × 0x60 members; +0 max HP,
  +2 HP, +4 max MP, +6 MP. ~~`PARTY = STATS - 0x20` (character ids, 0x80 empty)~~
  **WRONG: `0x020728FC` (= ctx+0x874) is an array of POINTERS to the field party
  Character structs (0x740 apart); its bytes are not ids.**
- **THE BATTLE-WORK BASE: `*(ctx + 0x532C)` where `ctx = *(0x02072088)` (JP `+0x20`),
  read by main `0x0202A480`.** The documented `*(0x02072888)` is a typo for this chain
  (it reads 0). `battle_ui_v2.c` follows the chain with the traced placement
  `0x02118C00` as the fallback.
- **THE BATTLE MESSAGE AREA** `*(0x0207B518) + 0xA000` (the message step
  `ov003 0x021741EC`): `+0xAA16` = the message id byte (one-shot, the game clears it as
  it takes it), `+0xAA17` = the advance/continue flag, `+0xAD00..0xAD20` = the message
  text buffer, `B518+0x801F` = a counter incremented every message-step call (the
  typewriter's clock), the u16 table `ov003 0x02192B50` indexed by the message id picks
  the text. `MESSAGE_PLACE 0x02075e30 / 0x02075e50` - 0 bottom, 1 top; forced to 1 while
  the one-screen UI is active, restored when it closes.
- **THE FONT HOOK (gfx_font.c `rt_font_draw_glyph`)**: every glyph the game draws is
  captured into a 96-entry ring (`MsgCap`: font, buffer, x, y, colour, glyph, ticks) -
  the message bar's text, its window (by the buffer address) and the typewriter timing
  all ride on it. `EGG_MSGCAP=1` also logs each one (`msgcap:` lines, 3000/session).
- `BATTLE_REWARDS = GAME_ADDR(0x02118c10,0x02118c30)`; EXP `+0x4ee`, TP
  `+0x548` (u16). Hooked at ov000 `0x021111f4` / JP `0x02111214`.

### Rendering / effect hooks (code addresses)
- `main 0x02041940` scene draw; renderer surface at
  `*(0x0207088c)+0xd748`.
- `BATTLE_HUD_LIST GAME_ADDR(0x02041a34,0x02041a64)` — battle HUD sprite list
  (gauges, HP/MP, menu hand); return address `0x02041a34` identifies its cells.
- `main 0x0203cf4c` / JP `0x0203cf7c` (`rt_ws_place_ui`) places damage numbers
  at actors; `UI_PLACED_AT_ACTOR 0x0214a2a6` (USA-only return-address marker).
- `UI_OBJECTS GAME_ADDR(0x02041bd0,0x02041c00)`.
- `ov000 0x0210da58 / JP 0x0210da78` (`rt_ws_window_blank`) — blanks the 44
  rows under the battle menu; must be preserved by any UI change.
- `G2D_VIEW GAME_ADDR(0x02058070,0x020580a0)` — surface/view rect; also how
  UI sprites are tagged (`rt_r32(surface+8) == FX(1024)`).

### Other state machines (useful patterns, not battle UI)
- Title: `TITLE_STATE +0x4a`, `TITLE_PHASE +0x38b6`; Game Settings:
  `SETTINGS_ROW +0x3f00`, row shown `+0x3f01`, column `+0x3f02`;
  field menu `MENU_PAGE +0x19c4`, options `+0xa/+0xc/+0xe` — all scene-relative.
- Front end: `ov007 0x02121704` scene result 0 save check / 1 logos / 2 intro /
  3 title; `nx2_front_end_active` marks the save-check window.

### Gaps
- **No game-memory byte for `BuiState` (commands/techs/items/targets/idle).**
  `battle_ui.c:134-155` infers it from button pixels; `0x0211af71` and
  `0x0211af89` from external research are the leading candidates to replace it.
- `BATTLE_WON`, `BATTLE_MENU_BOTTOM`, `UI_PLACED_AT_ACTOR`, several vtable and
  movie hook addresses are USA-only hardcoded; no JP variants exist in-tree.
- No verified "battle in progress" RAM byte beyond overlay residency.

## ROM / disassembly findings

- ROM `CT.nds` is USA `YQUE`; overlays are **LZ77-compressed** (flag bit 24).
  Raw FAT bytes cannot be disassembled. Decompress first.
- `dsd.exe rom extract --rom ... --output-path ...` produces a usable `extract/`
  tree (`arm9/`, `arm9_overlays/`, `header.yaml`, `config.yaml`). Output was
  put in `C:\Users\Lucas\AppData\Local\Temp\opencode\nds-extract`.
- Overlay bases: ov000 `0x020fd800`, code `0x1b400`; ov003 `0x021216e0`,
  code `0x72420`. The BSS block `0x02118c00–0x0211b460` holds the list/state
  bytes.
- Battle-state bytes are **not** referenced as 4-byte literals or relocs. They
  are reached through a computed base pointer, e.g. literals
  `0x02118c0c`/`0x02118c10` followed by `ldrb/strb` with register offsets.
  A scan of ov000/ov003 functions for immediate offsets matching the documented
  addresses (`0x236b`, `0x2371`, `0x2372`, `0x2375`, `0x237b`, `0x237c`,
  `0x237e`, `0x2389`, `0x24a2` relative to `0x02118c00`) found **none**, so
  static scanning cannot directly name the menu-state byte.
- State-machine-shaped candidates for follow-up: ov003 `func_02123bac`
  (large dispatcher, writes `[r1,#0x1b0]`, reads `[r2,#0x419/0x41a]`),
  ov003 `func_0212d210` (battle-end/rewards, calls ov000 `0x021111f4`).
  UI-drawing candidates loading the battle base: ov003 `0x0215cda8`,
  `0x0215dba8`, `0x0215ee7c`, `0x0215f158`, `0x02160168`, `0x02164728`,
  `0x02165064`.

## Runtime trace results (2026-12-06 11:41:49 build)

256 snapshots of `0x0211af60..afbf` + `0x0211b090..b09f` at VBlank, captured
while a single-enemy battle was played. Decoded byte positions (offset into the
trace, absolute address):

| Offset | Address | Meaning | Observed | Confidence |
|---|---|---|---|---|
| 11 | `0x0211af6b` | Acting member | 0, 1, `0xFF` (`0xFF` throughout no-menu frames) | high (documented) |
| 17 | `0x0211af71` | List open | 0 none, 1 techs, 2 items | **high (confirmed by trace)** |
| 18 | `0x0211af72` | Command cursor | 0 Attack, 1 Combo, 2 Item | high |
| 21 | `0x0211af75` | Tech row | varies with tech cursor | high |
| 27/28 | `0x0211af7b/c` | Item cur/top | vary with item cursor/scroll | high |
| 30 | `0x0211af7e` | Tech top | stayed 0 in this trace | medium |
| 41 | `0x0211af89` | Target choice | 1 during target selection, else 0 | high |
| **56** | **`0x0211afb8`** | **Command menu active** | **2 = no command menu, 3 = menu open**; LIST/TARGET/CMD all 0 when 2 | **medium-high, empirical** |

Derived authoritative state (no pixels):
`overlay3 resident && !BATTLE_WON` → battle; then `0x0211afb8==2` or
`0x0211af6b==0xFF` → no menu; else `0x0211af89==1` → targets;
`0x0211af71==1` → techs; `==2` → items; else commands.

Note: the trace window ended at `0x0211b09f`, so `TECH_COUNT` at
`0x0211b0a2` was not sampled — but it is documented upstream and can be read
directly for empty-tech detection. Inventory item IDs likely come from the
inventory arrays (`0x02072fc0 + 4*slot`, cheat-derived, medium confidence);
V1 may still copy the displayed label pixels while using RAM for indices.

## Remaining pixel-derived values (audit, 2026-12-06)

State decisions are now RAM-based (`battle_ui_state_from_game()` at
`battle_ui.c:36-44`; `state_of()` and `is_bar()` were removed). What still uses
pixels:
- **Button/entry geometry and touch coordinates** — `battle_ui_buttons()`
  (`:78-143`), `button()` hits (`:282-289`), `list()` grid (`:348-401`),
  `battle_list.c:378` touch coords, `display_battle_tap()`/`layer_point()`.
  Replacement: fixed layout tables from the captured DS layouts in this file
  plus RAM indices (`COMMAND_CUR`/`TECH_TOP+TECH_ROW`/`ITEM_TOP+ITEM_CUR`).
  Unknown: exact rects for every state/version, scroll-arrow visibility.
- **Tech category (Single/Dual/Triple)** — `portraits()` in `battle_list.c:189-205`.
  No hook; possible derivation from tech ID + learned-tech mask `0x02073127`.
  **Biggest genuine gap.**
- **Ready member / help-bar presence / rendered ink** — `battle_ui.c:522-523`,
  `:556`; `single_screen.c:1444-1445` (Arena). Candidate sources:
  `BATTLE_MEMBERS`, `BU_SLOT`, `STATS`; no verified byte for help text.
- **"Game accepted the touch"** — `display_battle_lit_at()` (`display.c:1973-1979`)
  and `main.c:800` use the teal frame. No RAM acknowledgement signal found.
- **Arena item cursor / choosing** — `single_screen.c:1437,1444`; no verified
  ov003 byte.
- Content copying (`copy_rect`, `capture`, `content_in/draw_content`, frozen
  buffer) is allowed for V1 but is also what produces stale/grafted graphics
  while the game has not drawn a new entry yet.

## Asset availability

The local ROM extraction at
`C:\Users\Lucas\AppData\Local\Temp\opencode\nds-extract\files\menu\bg\` contains
`bg_fld_win_1..8_ncg/.nsc/.ncl` — the eight DS window-design tilesets and
palettes. The runtime has `UiStyle` panel constants (`ui_panel.c:8-14`). So
custom boxes can be drawn from the game's own art instead of pixel grafts.
**Unknown:** the RAM address of the selected Window Design, needed to match the
player's in-game choice. Add to hook search.

## Render structures (disassembly-verified)

- `BATTLE_HUD_LIST 0x02041a34` and `FIELD_UI_LIST 0x02041800` are **return
  addresses in code**, not RAM lists. The real UI object list pointer is at
  `0x02070908` (literal in main `0x02041bd0`; BSS symbol `data_02070908`).
- Sprite cell record (main `0x02019fd4`): 8 bytes — `+0` u16 sprite count,
  `+4` u32 pointer to `count × 6-byte` `(attr0,attr1,attr2)` triples.
  Final OAM: `rt_oam[0..0x3ff]` = top, `rt_oam[0x400..0x7ff]` = bottom,
  128 × 8-byte entries; attr0 = Y/shape/mode, attr1 = X/affine/flip/size
  (plus runtime tag bits), attr2 = tile/priority/palette. Enumerating
  `rt_oam` gives exactly what is drawn, without pixels (**high confidence**).
- Battle scene draws 41 objects of `0x9c` bytes at
  `scene_secondary + 0xaf64 + i*0x9c` (i=0..0x28). `+0x0c/+0x10` pointers
  lead to the cell tables; mapping object→cell table needs a runtime trace
  (medium confidence).
- Scene renderer surface: `*(0x0207088c) + 0xd748`, first four u32s a
  fixed-point view rect; own view `(0,0,1024,192)` = screen space.
- BG maps are in `rt_vram`: `0x06000000 + bank*0x10000 + BGCNT_base*0x800
  + block*0x800 + row*64 + col*2` (`widescreen.c:190-193`, `video.c:1016`).
- **Names are not strings in RAM**: main `0x0203d800` decodes `.msg` glyph
  codes; `0x0203d518` draws glyphs into a caller-supplied tile buffer;
  `0x02040204` maps item id → `msg/big/sfc_item.msg`. So memory gives IDs,
  and our runtime font needs an ID→message lookup to render names.
- Menu build/draw candidates: ov003 `0x0215c8e0` dispatcher →
  `0x0215cda8`, `0x0215d638`, `0x0215d964`, `0x0215dba8`, `0x0215e488`,
  `0x0215e6fc`, `0x0215e9d0` (scene byte `+0xc6`); ov003 `0x02123bac`
  dispatcher. Exact per-function semantics still medium/low.
- `ov000 0x0210da58` (`jp 0x0210da78`) blanks the 44 rows under the battle
  menu via two alternating window tables at `scene+0x1000+0xc90` — verified.
- Ready-made drawing APIs: `ui_panel.h` (`UiStyle`, `UI_BAR`,
  `UI_BUTTON(_LIT)`, `ui_panel_in`, `ui_frame_in`), `ui_font.h`
  (`ui_draw_text_in`, `ui_text_width`), `ui_text.h` (`ui_text`), and the
  existing slot-6 layer in `display.c`.

## Menu contents (RAM structures)

- Inventory is 4-byte entries `(u16 id, u16 count)`. USA bases / JP = USA+0x20:
  weapons `0x02072bb4`, armor `0x02072d70`, helms `0x02072e38`, accessories
  `0x02072ed4`, **consumables/battle items `0x02072fc0` (JP `0x02072fe0`)**,
  key items `0x0207305c`. ID high byte is category (`0x40xx` = consumable).
  Only `0x40xx` appears in the DS battle Item menu.
- Displayed item ordinal = `ITEM_TOP + ITEM_CUR`, so the entry is at
  `0x02072fc0 + 4*ordinal` (JP `0x02072fe0`). The "ordinal == compacted
  consumable slot" assumption needs one calibration with the existing VBlank
  write trick.
- Techs: ordinal = `TECH_TOP[member] + TECH_ROW[member]`, count =
  `TECH_COUNT[member]`; learned-tech bits at `0x02073127` (JP `0x02073147`),
  31 bytes. **Bit order and Single/Dual/Triple category are not mapped** —
  the current `portraits()` pixel check is the biggest remaining gap.
- Party battle actors `0x02119a80` (JP `0x02119aa0`), enemies `0x02119c00`
  (JP `0x02119c20`), stride `0x80`; HP `+3` (unaligned u16), MP `+7/+9`.
- **No target-index byte found.** `0x0211af89` is only the open flag. Target
  ordinal is currently pixel-derived; next probe: widen the VBlank trace to
  `0x0211af00..0x0211b100` while moving the target cursor.
- Names are not RAM strings: `.msg` files decode to glyph codes at heap
  `0x0224e808` (JP candidate `0x0224e828`). `msg/big/monster.msg` has 380
  strings / 4 slots; exact enemy-ID→string index needs one calibration
  battle. Item names: `msg/big/item.msg`, `item_mes*.msg`; techs: `tech.msg`,
  `tec_mes.msg`.

## Calibration results (2026-12-06 12:23:36 build, 3-enemy battle)

- **Target cursor: `0x0211af93`** (USA; JP candidate `0x0211afb3`). Took
  values 0/1/2 as the cursor moved over three enemies while `0x0211af89`
  (target-open) was 1. This closes the target-index gap.
- `0x0211af81` also toggled 0/1 during target selection (probably an
  item-on-ally flag); lower confidence.
- Item cursor `0x0211af7b` varied 0–6 while scrolling a small inventory;
  `ITEM_TOP` stayed 0, as expected. Ordinal mapping looks sound.
- Tech list was never actually opened (`LIST` stayed 0), so tech category is
  still unresolved — need a battle where the Tech menu opens.
- Save-config block offset 22 took exactly two values, `0x2B` and `0x3B`,
  across the style changes — plausible Window Design field (one bit differs),
  but not confirmed until more styles are sampled.

## Fixed DS art rectangles (for art-only copying)

From the one-screen design spec/plan and the old detector (USA bottom screen, 256x192):

| Element | Source rect(s) | Key |
|---|---|---|
| Party panels | `(8,0,80,26)`, `(92,0,80,26)`, `(176,0,80,26)` | party slot |
| Party portraits | `(11,3,16,16)`, `(95,3,16,16)`, `(179,3,16,16)` | party slot |
| Command buttons | x `8/92/176`, y `36` Attack / `76` Tech / `116` Item, art 76x36 | `COMMAND_CUR[m]` |
| Run icon | `(0,166,32,26)` | held L+R |
| Help bar | `(32,166,192,26)` (text probe x 40-210, y 172-186) | text presence |
| Back icon | `(224,166,32,26)` | B |
| Tech tab | ≈`(8,36,240,16)` | category |
| Tech rows | `(8,64,240,24)`, pitch 26 | `TECH_TOP[m]+TECH_ROW[m]` |
| Item cells | 2x4 of 116x24, x `8/132`, y `44/70/96/122` | `ITEM_TOP+ITEM_CUR` |
| Target cells | 2x3, ~116x36, below a header ≈y36 | `TARGET_CUR` |
| Teal frame | `(24,198,173)`, ABGR `0xFFADC618` | lit |

Confidence: high for panels/commands/portraits, medium for list pitch and target grid.

**No captured 256x192 battle fixtures exist on disk** (they were scratch-only), so the old
detector's exact per-fixture output cannot be re-verified. The existing BMPs are synthetic
341x192 layer dumps, not bottom screens.

ROM art is available through `gfx_rom.c` (`gfx_find`, `gfx_read_tiles`, `gfx_cell_layout`,
`gfx_draw`, `gfx_palette_for`): `menu/obj/btcursor.NC*` has 76x36 command, 240x32 row,
117-120x32 item/target and 64x80 party-card cells; `icon.NC*` has 16x16 command icons;
`chricon`/`face` have 7 cells; `Chara_0000..0006` are the seven heroes (mapping by
character ID is medium confidence, not verified in-tree).

## Enhanced UI rewrite contract (next code step)

The right-hand command buttons currently come **entirely from bottom-screen
pixels**: `battle_ui_buttons()` finds them, `is_command()`/`white_count()` decide
which exist, `content()` copies their ink, and `b[i].lit` (a teal frame) decides
which is selected. Memory only supplies the coarse state. That is the source of
the resizing/grafting/disappearing graphics.

Rewrite rules, in order:
1. **Memory decides** state, acting member (`BU_SLOT`), command index
   (`COMMAND_CUR + slot`), tech item (`TECH_TOP+TECH_ROW`, `TECH_COUNT`), item
   (`ITEM_TOP+ITEM_CUR`, inventory `0x02072fc0+4*ordinal`) and target
   (`TARGET_OPEN`, cursor `0x0211af93`).
2. **Geometry is a constant table** per state (DS layouts captured above), never
   probed from pixels. Hit rectangles are built from that table + the RAM index.
3. **Art may be copied** from the game's bottom screen, but from a fixed source
   cell selected by the RAM ordinal — never by rim/shape/colour detection. Cache
   the last good ink per cell so a half-drawn frame cannot blank or resize a box.
4. The layer is never blanked by a compose miss: `display.c` holds the last good
   layer and hit rectangles for several frames; `BUI_NONE` emits nothing.
5. Remaining unverified inputs stay explicit: ready-member flag, tech category
   (Single/Dual/Triple), selected Window Design byte, touch acknowledgement.
   No pixel heuristic is to be reintroduced for these.

## State-machine pointer map (state-machine research, 2026-12-06)

Full report: `BATTLE_STATE_MACHINE_RESEARCH.md`. Key corrections/anchors:

- The menu bytes are reached through pointer globals plus a region-remapping
  accessor family in main, so they never appear as instruction immediates:
  - `0x0202A480(*(0x02072088), off)` returns `*(0x02072888) + off` — the **BW**
    battle-work base. In battle `*(0x02072888) == 0x02118C00` (ov000 BSS),
    which is why the traced bytes `0x0211AF6B..0x0211B0A2` sit at
    BW`+0x236B..0x24A2`.
  - `*(0x0207B518)` = battle frame block (per-actor `+0x1000`/`+0x7000`,
    ATB engine `+0xAC00`, script tables `+0x8000`/`+0x8800`, message area
    `+0xA000`).
  - `*(0x0207B520)` = battle director: phase byte `+0x7E`, ATB sub-state
    `+0xA92`, scene animation timers `+0xC6/+0xC8/+0xCA`, input state `+0xEE`.
  - `0x0207B43C` = dirty-bit accumulator for the watched-value accessors.
- Correction: `0x02118C0C`/`0x02118C10` are **pointer variables**, not arrays
  (ov014 `0x0219E194` does `*(0x02118C0C)+m*0x80+3` for HP).
- Lifecycle: `0x02159A5C` → `0x0215672C` pump → `0x0217B9C0` dispatch on
  `B520+0x7E` (0 turn-begin snapshot writes BW+0x2301..0x2367; 1/2
  `0x02175470`) → `0x021745DC` on `B520+0xA92` (ATB tick/sort/ready dispatch);
  message step `0x021741EC`; one-shot menu-init `0x02159B44` copies a 7×6
  table from `B518+0x7EEA` to BW+0x2370..76.
- The `0x0215C8E0` dispatch is **case 1 of a two-stage scripted animation
  interpreter** (`0x0215C784`): sets `B520+0xC6=10`, indexes the script at
  `B518+0x8000`, doubles `+0xC6` into `+0xC8/+0xCA`, and dispatches two case
  tables (`0x0215C8B8`, then `0x0215CA80`). The "sibling" functions
  (`0x0215B8F4/B9A8/BAA0/C70C`) are sprite-emit tails (`bl 0x02041BDC`) of the
  per-member HUD/ATB machines (HUD records at `0x020745DC`, stride 0x58).
- Menu-access classes: factory `0x02109D68`; objects at **scene+0x1008C**;
  DSBattleMenu 0x4D40 bytes (vptr `0x021154F0`, ctor `0x02198080`), Classic
  0x27C0 (`0x021154BC`/`0x0219A1D0`), DSField 0x3154
  (`0x02115524`/`0x0219823C`). **vtable slot +0x24 = menu-position getter**:
  DSBattle returns `*(obj+0x45B8)` (`0x0210C408`), Classic `*(obj+0x46C)`;
  slot +0x28 is a second getter. The window-blank `0x0210DA58` consumes it.
- Slide state: `scene+0x100AE` = signed offset −16..0 step 2;
  `scene+0x100B0` = 1 opening / 0 open / 2 closing / 3 closed.
- **Window Design is solved:** `CONFIG(0x020708D0)->byte1 & 7`
  (theme tables `0x0219C7DC/0x0219C7FA/0x0219C818` at `0x021988DC`).
- Input: keypad chain `*(0x02077180)` → sampler `0x02042BC0` →
  `*(0x020708D8)` (+0 pressed, +2 held, +4 repeat) → combiner `0x02042C8C`
  (CONFIG bytes 4–10 map buttons into the low byte of +6/+8/+10; menu-injected
  high bits survive) → battle sampler `0x021733F8` (repeat engine at
  `B518+0xAC97/99/9B`, gate = menu lock `B518+0xA000+0xD02` bit0 via
  `0x02176F3C`) → **`B520+0xEE`**. DS menus inject emulated keys by OR-ing
  0x40/0x80 (Up/Down) into +6 and 0x80 into +8 (`0x0210C568` proves the
  convention). **The whole battle menu can therefore be driven by pulsing u16
  key bits into `*(0x020708D8)+8` (+6 for held)** — no touch plumbing needed.

Status: state chain, render structures, content addresses and the pointer map
are catalogued. Remaining unknowns are semantic/calibration: the BW+0x2370
pointer-vs-cursor overlap, the acting-member writer, exact touch rects,
`obj+0x45B8` semantics, the `0x021DE0EC` address, per-case animation-handler
semantics, tech bit order/category, item ordinal ↔ inventory slot, enemy
string index, touch acknowledgement and JP variants. These need console
calibration traces, not new pixel heuristics.
