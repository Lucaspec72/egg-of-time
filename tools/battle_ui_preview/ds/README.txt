DS-faithful battle UI previews
==============================

Generated outside the game, from the actual ROM art and a RAM-like state
model. No runtime code is enabled; nothing is wired into the port.

The reference library is the DIAGNOSTIC CAPTURE set:
`..\..\..\..\DIAG_CAPTURE\captures\` — btl_NNNNNN.bmp/.txt pairs written by the
one-time diag build (bottom screen + full RAM state every second of real
battles). CAPTURE_INDEX.txt lists them with their decoded state. The old
exa/exb/exc screenshots were moved to DIAG_CAPTURE\old_examples (different
build, unknown states — superseded).

Renderer model (final, verified against the diag captures)
-----------------------------------------------------------
Every box is the window-frame design (obj_win_btl[1]/[4] tiles, win_{theme}
palette): 5-col edges [dark][semi][bright][dark][bright-inner], 4-row top,
3-row bottom, gradient interior. Palette row 0 normal; ROW 1 = empty slots.
The captures are dimmed ~0.75-1.0x by the in-game brightness setting, so
compare structure, not absolute colour.

Verified geometry (bottom screen 256x192):
- Panels: ONE PER PARTY MEMBER at x=8/88/168 (a 2-member party draws 2).
  portrait chricon[m] at panel+(4,3); HP/MP labels bticon[37]/[38] at
  panel+19, y=4/13; digits big font in 5px slots: current 45/50/55,
  "/" fixed at 60, max 69/74/79 (panel-relative); ATB gauge 66px at
  panel+7, y=24..29: black / white line (always full width) / blue fill
  (proportional) / dark blue / grey / black.
- Commands: three 76x36 buttons at x=10, y=36/76/116; labels big font
  centred, origin y+13; selection btcursor[0] on the button rect.
- Techs: category tab (80x14 frame) at (8,32), text "Single Tech" at (17,35);
  THREE full-width rows 240x24 at (8, 68/97/126), name left at row+8,
  origin y+7; caster portrait chricon[m] at row+200, y+4; MP cost right-
  aligned into slots row+221/226/231; selection = btcursor[3] (240x24 teal
  rail) on the row; empty rows palette row 1.
- Items: 2x4 grid of 120x26 cells at x=8/132, y=46/74/102/130; name LEFT at
  cell+8, origin y+7; quantity right-aligned into slots cell+98/103; empty
  cells palette row 1; selection btcursor[4] (116x24) exactly on the cell;
  scroll arrow btcursor[9] at (113,146) when more than 8 entries.
- Targets: the full-width Attack button (240x22 frame at (8,32), label left
  at cell+8, origin y+7 — it names the command being aimed); 2x3 grid of
  120x30 cells at x=8/132, y=60/96/132; enemy name CENTRED (ink centre
  cell+57), origin y+6, yellow when chosen; HP label bticon[37] at cell+22,
  y+20; HP gauge 50px at cell+40, y+21..26: black / white line / gold fill
  (255,189,49) proportional / dark gold (156,99,0) / grey / black; empty
  cells palette row 1; selection btcursor[5] (117x32) exactly on the cell.
- Bottom bar: frame cell at (0,169)/(224,169); centre bar frame
  (32,169,192,22); icons bticon[35] at (1,169), bticon[29] at (227,172);
  bar text big font at (36,177). Techs/items show the entry's DESCRIPTION
  (from msg/big .msg data; typed in with an animation — the preview fakes
  it); targets show the chosen enemy's name.

RAM facts established by the diag build
----------------------------------------
- Panel HP comes from the battle copies at *(0x02118c0c) (== 0x02119a80 here),
  HP +3, maxHP +5, MP +7/+9; 0x0207291c (STATS) holds the out-of-battle
  values (its +2 HP was 59 while the panel showed 43). The earlier research
  mixed up 0x02118c04 (value 1 here) and 0x02118c0c.
- Enemy slots (0x02119c00, stride 0x80): +0 species id (0x10 Roundillo,
  0x0d Green Imp), +3 HP u16, +5 maxHP u16. Live slots need not be
  contiguous (this battle used e0/e4/e6); targets list live slots in order.
- OAM is empty at the VBlank hook (the game fills it later in the frame).
- The selection frame pulses, so its colour varies between captures.
- The window-id pointer *(0x02118c0c)+0xb0 read 0x0006 during targets.

Files
-----
- contact_sheet.png, compare_diag.png (captures vs ours, side by side)
- ds_*.png: fixed-state renders
- state_*.png / state_report.txt: renders driven by the RAM-like state model
- generator/ds_preview.py: the generator (this copy is the kept one)

Still open: entry descriptions and names from the game's .msg files (IDs are
in RAM), target-name per-enemy x-bias (+-6px), scroll-rail art placement,
results screen, the frame pulse phase.
