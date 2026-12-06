Enhanced battle UI - deterministic preview
==========================================

index.html is a viewer for the example frames rendered by tools/battle_ui_mem_test.c.
Open it in a browser and use Left/Right to cycle the states. It shows ONLY the current
corner-only frames; the old grid-layout frames and the stale *_art renders were deleted.
The viewer appends a version query to each PNG so a cached old frame cannot appear.

Layout (341x192 layer; the middle is deliberately empty black for the battle action):

  TOP-LEFT      26x26 square run/help icon, then a 210x24 help bar, e.g.
                "Myanne PV 57/96" (name and HP come from game RAM).
  BOTTOM-LEFT   up to three 110x30 party cards, no enclosing group. Each has a
                16x16 portrait, "PW 57/ 96" and "PM 8/ 12" value lines, and a
                blue HP gauge along the bottom. The acting member gets a 2px
                teal frame (ABGR 0xFFADC618).
  BOTTOM-RIGHT  three 84x18 command buttons (Attack / Tech / Item), text centered,
                no icons and no enclosing group. The chosen one has the same
                teal frame. Techs, items and targets use the same compact
                three-row stack in this corner, plus a small Back button, so no
                list ever fills the right side or becomes a tall column of
                big buttons.

Every decision still comes from game RAM: state, acting member, COMMAND_CUR,
TECH_TOP/ROW, ITEM_TOP/CUR, TARGET_CUR, counts, HP/MP and the inventory. No pixel
of the bottom screen is scanned or detected. bui_mem_set_art() remains an OPTIONAL
art source: when supplied, only the 16x16 portraits and the run glyph are copied
from fixed DS source rectangles; the geometry, labels and gauges are drawn by us
and look the same without it. These preview frames use our own drawing only.

Regenerate the frames:

  clang -std=c11 -I tools/shim -I runtime tools/battle_ui_mem_test.c \
        runtime/battle_ui_mem.c runtime/ui_panel.c runtime/ui_font.c \
        -o battle_ui_mem_test.exe
  battle_ui_mem_test.exe <output dir>

It prints one hit rectangle list per state and writes one BMP per state
(idle, commands_a, commands_t, commands_i, commands_p2, techs, items, targets,
results). Convert the BMPs to PNG with PIL before opening index.html.

The harness is not in the Switch build yet. It exists to settle the layout and
state mapping locally before any console iteration.
