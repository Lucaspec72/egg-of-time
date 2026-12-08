import os, struct, sys
from PIL import Image, ImageDraw
sys.stdout.reconfigure(encoding="utf-8")

ROOT = r"C:\Users\Lucas\AppData\Local\Temp\opencode\nds-extract\files"
OUT = r"D:\Switch 2 Modding\NS2 Porting\Chrono Trigger EoT NX2\egg-of-time\tools\battle_ui_preview\ds"
os.makedirs(OUT, exist_ok=True)

def u16(b, o): return b[o] | b[o+1] << 8
def u32(b, o): return u16(b, o) | u16(b, o+2) << 16

def lz10(b):
    if b[:1] != b'\x10': return b
    n = u16(b, 1) | b[3] << 16
    out = bytearray(); i = 4
    while len(out) < n:
        f = b[i]; i += 1
        for _ in range(8):
            if len(out) >= n: break
            if f & 0x80:
                p = b[i:i+2]; i += 2
                d = ((p[0] & 15) << 8 | p[1]) + 1
                l = (p[0] >> 4) + 3
                for _ in range(l):
                    out.append(out[-d])
                    if len(out) >= n: break
            else:
                out.append(b[i]); i += 1
            f <<= 1
    return bytes(out)

def load(rel):
    return lz10(open(os.path.join(ROOT, rel), 'rb').read())

def colors(b, count, base=0):
    return [((c & 31) << 3 | (c & 31) >> 2,
             ((c >> 5) & 31) << 3 | ((c >> 5) & 31) >> 2,
             ((c >> 10) & 31) << 3 | ((c >> 10) & 31) >> 2)
            for c in (u16(b, base + 2*i) for i in range(count))]

def palette(rel):
    b = load(rel)
    if b[:4] == b'RLCN':
        size = u32(b, 0x20); off = 0x18 + u32(b, 0x24)
        return colors(b, size // 2, off)
    return colors(b, min(u32(b, 4), (len(b) - 8) // 2), 8)

def tiles(rel):
    b = load(rel)
    if b[:4] == b'NCG\x00':
        count = u16(b, 4)
        bpp8 = bool(b[6] & 1) and count*64 <= len(b)-8
        tb = 64 if bpp8 else 32
        return b[8:8 + count*tb], bpp8
    if b[:4] == b'RGCN':
        size = u32(b, 0x28); off = 0x18 + u32(b, 0x2c)
        bpp8 = u32(b, 0x1c) == 4
        return b[off:off+size], bpp8
    raise ValueError('unknown tile format '+rel)

def screen_map(rel):
    b = load(rel)
    w, h = b[8], b[9]
    return w, h, [u16(b, 12 + i*2) for i in range(w*h)]

def compose_bg(nbg, ncl, nsc):
    td, bpp8 = tiles(nbg)
    pal = palette(ncl)
    w, h, entries = screen_map(nsc)
    im = Image.new('RGBA', (w*8, h*8), (0, 0, 0, 0))
    px = im.load()
    tb = 64 if bpp8 else 32
    for ty in range(h):
        for tx in range(w):
            e = entries[ty*w + tx]
            t = e & 0x3ff
            row = (e >> 12) & 15
            hf, vf = bool(e & 0x400), bool(e & 0x800)
            o = t*tb
            if o + tb > len(td): continue
            for y in range(8):
                for x in range(8):
                    if bpp8: v = td[o + y*8 + x]
                    else:
                        q = td[o + y*4 + x//2]
                        v = q >> 4 if x & 1 else q & 15
                    if not v: continue
                    c = pal[min(row*16 + v, len(pal)-1)]
                    xx = tx*8 + (7-x if hf else x)
                    yy = ty*8 + (7-y if vf else y)
                    px[xx, yy] = (*c, 255)
    return im

OBJ_W = [[8,16,32,64], [16,32,32,64], [8,8,16,32]]
OBJ_H = [[8,16,32,64], [8,8,16,32], [16,32,32,64]]

def ncer_header(rel):
    b = load(rel)
    cells = u16(b, 0x18)
    entry = 16 if u16(b, 0x1a) == 1 else 8
    table = 0x18 + u32(b, 0x1c)
    mapping = u32(b, 0x20)
    return b, cells, entry, table, mapping

def cell_objs(b, cells, entry, table, index):
    e = b[table + index*entry:]
    n = u16(e, 0)
    at = table + cells*entry + u32(e, 4)
    objs = []
    for k in range(n):
        o = b[at+k*6:at+k*6+6]
        a0, a1, a2 = u16(o, 0), u16(o, 2), u16(o, 4)
        shape, size = a0 >> 14, a1 >> 14
        if shape == 3: continue
        x = (a1 & 0x1ff) - (512 if a1 & 0x100 else 0)
        y = a0 & 0xff
        if y >= 128: y -= 256
        w, h = OBJ_W[shape][size], OBJ_H[shape][size]
        affine = bool(a0 & 0x100); dbl = affine and bool(a0 & 0x200)
        objs.append(dict(x=x, y=y, w=w, h=h, bw=w << dbl, bh=h << dbl,
                         bpp8=bool(a0 & 0x2000), hf=bool(a1 & 0x1000),
                         vf=bool(a1 & 0x2000), tile=a2 & 0x3ff, row=a2 >> 12))
    return objs

def render_cell(ncer, ncgr, nclr, index, force_row=None):
    b, cells, entry, table, mapping = ncer_header(ncer)
    objs = cell_objs(b, cells, entry, table, index)
    objs = sorted(objs, key=lambda o: (o['y'], o['x']))   # the game's draw order: sides first, bands last
    if not objs: return Image.new('RGBA', (1, 1), (0, 0, 0, 0))
    td, bpp8f = tiles(ncgr)
    pal = palette(nclr)
    x0 = min(o['x'] for o in objs); y0 = min(o['y'] for o in objs)
    x1 = max(o['x']+o['bw'] for o in objs); y1 = max(o['y']+o['bh'] for o in objs)
    im = Image.new('RGBA', (x1-x0, y1-y0), (0, 0, 0, 0))
    px = im.load()
    for o in objs:
        tb = 64 if o['bpp8'] else 32
        cols = o['w'] // 8
        row = o['row'] if force_row is None else force_row
        for ty in range(o['h'] // 8):
            for tx in range(cols):
                off = ((o['tile'] << mapping) * 32 + (ty*cols + tx)*tb) if mapping < 4 else (o['tile'] + ty*32 + tx*(tb//32))*32
                if off + tb > len(td): continue
                for y in range(8):
                    for x in range(8):
                        sx_src = 7 - x if o['hf'] else x
                        sy_src = 7 - y if o['vf'] else y
                        if o['bpp8']: v = td[off + sy_src*8 + sx_src]
                        else:
                            q = td[off + sy_src*4 + sx_src//2]
                            v = q >> 4 if sx_src & 1 else q & 15
                        if not v: continue
                        c = pal[min(row*16 + v, len(pal)-1)]
                        sx = o['w'] - 8 - tx*8 if o['hf'] else tx*8
                        sy = o['h'] - 8 - ty*8 if o['vf'] else ty*8
                        dx = o['x'] - x0 + (o['bw'] - o['w'])//2 + sx + x
                        dy = o['y'] - y0 + (o['bh'] - o['h'])//2 + sy + y
                        if 0 <= dx < im.width and 0 <= dy < im.height: px[dx, dy] = (*c, 255)
    return im

class Font:
    def __init__(self, rel):
        self.b = load(rel)
        self.count = u16(self.b, 0x0a)
        self.height = self.b[8]
    def glyph(self, ch):
        i = ord(ch)
        if i >= 128: return None
        g = u16(self.b, 0x0c + i*2)
        if g >= self.count: return None
        off = u32(self.b, 0x10c + g*4)
        if not off: return None
        rec = self.b[off:]
        adv, bpr = rec[0], rec[1]
        rows = []
        for y in range(self.height):
            row = []
            for x in range(bpr*4):
                q = rec[2 + y*bpr + x//4] if 2 + y*bpr + x//4 < len(rec) else 0
                row.append((q >> ((x % 4)*2)) & 3)
            rows.append(row)
        return dict(adv=adv, bpr=bpr, rows=rows)
    def width(self, s):
        w = 0
        for ch in s:
            g = self.glyph(ch)
            if g: w += g['adv']
            else: w += 6
        return max(w - 1, 0)
    def draw(self, im, s, x, y, ink=(255,255,255), shadow=(8,10,12)):
        px = im.load()
        cx = x
        for ch in s:
            g = self.glyph(ch)
            if not g: cx += 6; continue
            for ry, row in enumerate(g['rows']):
                for rx, v in enumerate(row):
                    if not v: continue
                    c = shadow if v == 3 else ink
                    X, Y = cx + rx, y + ry
                    if 0 <= X < im.width and 0 <= Y < im.height: px[X, Y] = (*c, 255)
            cx += g['adv']

small = Font('msg/small/msgcmn.fnt')
big = Font('msg/big/msgcmn.fnt')

# --- RAM-driven state model -------------------------------------------------
RAM = bytearray(0x400000)

def w8(a, v): RAM[a & 0x3fffff] = v & 0xff
def w16(a, v):
    w8(a, v & 0xff); w8(a+1, (v >> 8) & 0xff)
def w32(a, v):
    w16(a, v & 0xffff); w16(a+2, (v >> 16) & 0xffff)
def r8(a): return RAM[a & 0x3fffff]
def r16(a): return r8(a) | r8(a+1) << 8
def r32(a): return r16(a) | r16(a+2) << 16

A_WON, A_ACTIVE, A_SLOT = 0x02119520, 0x0211afb8, 0x0211af6b
A_TARGET, A_LIST, A_CMD = 0x0211af89, 0x0211af71, 0x0211af72
A_TROW, A_TTOP, A_TCNT = 0x0211af75, 0x0211af7e, 0x0211b0a2
A_ICUR, A_ITOP, A_TCUR2 = 0x0211af7b, 0x0211af7c, 0x0211af93
A_INV, A_STATS, A_PARTY = 0x02072fc0, 0x0207291c, 0x0207291c-0x20
A_ENEMIES = 0x02119c00

def setup_ram(member=0, cmd_cur=0, list_open=0, target_open=0, target_cur=0,
              tech=(0, 1, 5), item_top=0, item_cur=0,
              items=((0x4001, 3), (0x4002, 3), (0x4004, 3), (0x4006, 3), (0x4008, 3)),
              enemies=((1, 30), (2, 40), (3, 50)), won=0,
              stats=((96, 43, 12, 8), (75, 57, 14, 14), (0x80, 0, 0, 0)),
              atb=(1.0, 1.0, 1.0)):
    for i in range(len(RAM)): RAM[i] = 0
    w8(A_WON, won); w8(A_ACTIVE, 3); w8(A_SLOT, member)
    w8(A_TARGET, target_open); w8(A_LIST, list_open)
    w8(A_CMD + member, cmd_cur)
    w8(A_TROW + member, tech[1]); w8(A_TTOP + member, tech[0]); w8(A_TCNT + member, tech[2])
    w8(A_ICUR, item_cur); w8(A_ITOP, item_top); w8(A_TCUR2, target_cur)
    for i, (id, qty) in enumerate(items):
        w16(A_INV + i*4, id); w16(A_INV + i*4 + 2, qty)
    w32(0x02118c0c, 0x02119a80)   # the battle copies base (the ATB lives past +0x1000)
    for i in range(3):
        mhp, hp, mmp, mp = stats[i]
        w8(A_PARTY + i, 0x80 if mhp == 0x80 else (0, 2, 1)[i])
        w8(0x02119a80 + 0x1000 + 0x5d2 + i, int(255 * atb[i]))   # ATB current
        w8(0x02119a80 + 0x1000 + 0x5e0 + i, 255)                 # ATB max
        w16(A_STATS + 0x60*i, mhp)
        w16(A_STATS + 0x60*i + 2, hp)
        w16(A_STATS + 0x60*i + 4, mmp)
        w16(A_STATS + 0x60*i + 6, mp)
    for i, (id, hp) in enumerate(enemies):
        w8(A_ENEMIES + i*0x80, id)
        w16(A_ENEMIES + i*0x80 + 3, hp)
        w16(A_ENEMIES + i*0x80 + 5, hp)

def read_state():
    won = r8(A_WON); active = r8(A_ACTIVE); acting = r8(A_SLOT)
    if won or active != 3 or acting == 0xFF:
        st = 'none' if won else 'idle'
    elif r8(A_TARGET):
        st = 'targets'
    else:
        lst = r8(A_LIST)
        st = 'techs' if lst == 1 else 'items' if lst == 2 else 'commands'
    s = dict(state=st, acting=-1 if acting == 0xFF else acting,
             cmd_cur=r8(A_CMD + max(acting, 0)), list_open=r8(A_LIST),
             tech_top=r8(A_TTOP + max(acting, 0)), tech_row=r8(A_TROW + max(acting, 0)),
             tech_count=r8(A_TCNT + max(acting, 0)),
             item_top=r8(A_ITOP), item_cur=r8(A_ICUR),
             target_open=r8(A_TARGET), target_cur=r8(A_TCUR2),
             items=[], enemies=[], members=[])
    for i in range(32):
        ident, qty = r16(A_INV + i*4), r16(A_INV + i*4 + 2)
        if (ident >> 8) == 0x40 and qty: s['items'].append((ident, qty))
    for i in range(8):
        hp = r16(A_ENEMIES + i*0x80 + 3)
        if hp:
            mx = r16(A_ENEMIES + i*0x80 + 5)
            s['enemies'].append(dict(hp=hp, max=mx or hp, id=r8(A_ENEMIES + i*0x80)))
    for i in range(3):
        if r8(A_PARTY + i) == 0x80: continue
        base = A_STATS + i*0x60
        m = r8(A_PARTY + i)
        cur = r8(0x02119a80 + 0x1000 + 0x5d2 + i); mx = r8(0x02119a80 + 0x1000 + 0x5e0 + i)
        s['members'].append(dict(id=m, hp=r16(base+2), max_hp=r16(base),
                                 mp=r16(base+6), max_mp=r16(base+4),
                                 atb=(cur / mx) if mx else 1.0))
    return s

def paste(base, art, x, y, dim=1.0):
    if art.width <= 1: return
    if dim != 1.0:
        a = art.copy(); p = a.load()
        for yy in range(a.height):
            for xx in range(a.width):
                r, g, b, al = p[xx, yy]
                if al: p[xx, yy] = (int(r*dim), int(g*dim), int(b*dim), al)
        art = a
    x0, y0 = max(x, 0), max(y, 0)
    x1, y1 = min(x + art.width, base.width), min(y + art.height, base.height)
    if x1 <= x0 or y1 <= y0: return
    base.alpha_composite(art.crop((x0 - x, y0 - y, x1 - x, y1 - y)), (x0, y0))

# --- measured values (2026-12-07, from exa/exb/exc captures) -----------------
# Frames: every box is the window-frame design (obj_win_btl[1]/[4] tile family,
# palette row 0; empty list cells use row 1).  Frame structure per the 32x23
# cell: top rows 0-3 = [mid 131, bright 209, dark 65, bright-inner 208],
# bottom rows 20-22 = [dark, inner 115, dark], left/right 5 cols
# [dark 66, semi 90-151, bright 132-168, dark 66, bright-inner], interior
# gradient ~134 -> 65 over 16 rows.

wall = compose_bg('menu/bg/bg_back_1_ncg.bin', 'menu/bg/bg_back_1_ncl.bin', 'menu/bg/bg_back_down_1_nsc.bin')
chrome = compose_bg('menu/bg/bg_win_btl_1_ncg.bin', 'menu/plt/win_1_ncl.bin', 'menu/bg/bg_win_btl_dwn_1_nsc.bin')

win_ncer = 'menu/obj/obj_win_btl.NCER'
win_ncgr = 'menu/obj/obj_win_btl.NCGR'
win_nclr = 'menu/plt/win_1_ncl.bin'
cur_ncer = 'menu/obj/btcursor.NCER'
cur_ncgr = 'menu/obj/btcursor.NCGR'
cur_nclr = 'menu/obj/cursor_1.NCLR'
chr_ncer = 'menu/obj/chricon.NCER'
chr_ncgr = 'menu/obj/chricon.NCGR'
chr_nclr = 'menu/obj/chara_00.NCLR'
bti_ncer = 'menu/obj/bticon.NCER'
bti_ncgr = 'menu/obj/bticon.NCGR'
bti_nclr = 'menu/obj/bticon.NCLR'

cell_win = [render_cell(win_ncer, win_ncgr, win_nclr, i) for i in range(5)]
cell_cur = [render_cell(cur_ncer, cur_ncgr, cur_nclr, i) for i in range(15)]
cell_chr = [render_cell(chr_ncer, chr_ncgr, chr_nclr, i, force_row=i) for i in range(7)]  # each portrait: its own palette row
cell_bti = [render_cell(bti_ncer, bti_ncgr, bti_nclr, i) for i in range(39)]

# palette-row variants of the two frame cells (row 1 = "empty/disabled" style)
frame_box = [render_cell(win_ncer, win_ncgr, win_nclr, 1, r).crop((0, 0, 32, 23)) for r in (0, 1)]  # art bbox: 32x23
frame_cell = [render_cell(win_ncer, win_ncgr, win_nclr, 4, r).crop((0, 0, 116, 23)) for r in (0, 1)]  # art bbox: 116x23 (row 23 is the shadow, drawn separately)

run_icon = cell_bti[35]
b_icon = cell_bti[29]
hp_icon = cell_bti[37]
mp_icon = cell_bti[38]
atb_icon = cell_bti[0]
arrow_down = cell_cur[9]

YELLOW = (252, 244, 100)

def draw_frame(im, x, y, w, h, prow=0):
    """9-slice the 32x23 window frame cell to any size."""
    src = frame_box[prow] if prow is not None and not isinstance(prow, tuple) else frame_box[0]
    sp = src.load()
    SW, SH = src.width, src.height   # both sources are cropped to their art bbox (32x23 / 116x23)
    L, T, R, B = 5, 4, 5, 3   # bottom = [dark][inner][dark]; the game draws its own 1px BLACK row under every box (see below)
    w = max(w, L + R); h = max(h, T + B)
    inter_h = SH - T - B             # 16 gradient rows
    inter_w = SW - L - R             # 21 interior cols
    for yy in range(h):
        if yy < T: sy = yy
        elif yy >= h - B: sy = SH - B + (yy - (h - B))
        else:
            span = h - T - B
            sy = T + min((yy - T) * inter_h // max(span, 1), inter_h - 1)
        for xx in range(w):
            if xx < L: sx = xx
            elif xx >= w - R: sx = SW - R + (xx - (w - R))
            else:
                span = w - L - R
                sx = L + (xx - L) % inter_w
            c = sp[sx, sy]
            if c[3]:
                X, Y = x + xx, y + yy
                if 0 <= X < im.width and 0 <= Y < im.height:
                    im.alpha_composite(Image.new('RGBA', (1, 1), c), (X, Y))
    fill(im, x, y + h, w, 1, (13, 13, 13) if prow else (0, 0, 0))   # the game's shadow line

def num_slots(im, value, slots, y, ink=(255,255,255)):
    """Draw a number right-aligned; the ones digit at slots[-1], the others
    spaced with the font's NATURAL advances (a '1' is narrower, so the game's
    digits move when the value contains one - verified)."""
    s = str(value)
    ox = slots[-1]
    for k, ch in enumerate(reversed(s)):
        if k >= len(slots): break
        g = big.glyph(ch)
        if k: ox -= (g['adv'] if g else 6)   # the glyph placed subtracts its own advance
        big.draw(im, ch, ox, y, ink=ink)

CUR_SLOTS = [37, 42, 47]     # current value: hundreds/tens/ones (panel-relative, verified)
MAX_SLOTS = [61, 66, 71]     # max value (panel-relative, verified)
SLASH_X = 52                 # the "/" origin: its ink lands at panel+54..56 (verified)

def draw_panels(im, members):
    """One panel per party member (verified: a 2-member party draws 2 panels)."""
    for i, m in enumerate(members[:3]):
        x = PANEL_X[i]
        paste(im, cell_chr[m['id'] % 7], x+4, 4)
        paste(im, hp_icon, x+17, 4)
        num_slots(im, m['hp'], [x+s for s in CUR_SLOTS], 3)
        big.draw(im, '/', x+SLASH_X, 3)
        num_slots(im, m['max_hp'], [x+s for s in MAX_SLOTS], 3)
        paste(im, mp_icon, x+17, 13)
        num_slots(im, m['mp'], [x+s for s in CUR_SLOTS], 12)
        big.draw(im, '/', x+SLASH_X, 12)
        num_slots(im, m['max_mp'], [x+s for s in MAX_SLOTS], 12)
        # ATB gauge (panel+6, 23, 68x6): black border box, white line (66, always
        # full width, ending 1px past the fill), blue fill (65 max), dark blue, grey
        gx, gy = x+6, 23
        fill(im, gx+1, gy+1, 66, 4, (16, 16, 16))   # the inner track: black when unfilled
        fill(im, gx+1, gy, 66, 1, (16, 16, 16))     # the black border: no corner pixels
        fill(im, gx+1, gy+5, 66, 1, (16, 16, 16))
        fill(im, gx, gy+1, 1, 4, (16, 16, 16))
        fill(im, gx+67, gy+1, 1, 4, (16, 16, 16))
        fill(im, gx+1, gy+1, 66, 1, (255, 255, 255))
        fw = max(1, int(64 * m.get('atb', 1.0)))   # the panel gauge is the ATB, not HP
        fill(im, gx+2, gy+2, fw, 1, (0, 165, 247))
        fill(im, gx+2, gy+3, fw, 1, (0, 90, 206))
        fill(im, gx+1, gy+4, 66, 1, (140, 140, 140))
        fill(im, gx+1, gy+2, 1, 1, (255, 255, 255))   # rounded left cap: white/grey corner
        fill(im, gx+1, gy+3, 1, 1, (140, 140, 140))
        fill(im, gx+66, gy+2, 1, 1, (255, 255, 255))  # rounded right cap
        fill(im, gx+66, gy+3, 1, 1, (140, 140, 140))

def fill(im, x, y, w, h, color):
    px = im.load()
    for yy in range(max(y,0), min(y+h, im.height)):
        for xx in range(max(x,0), min(x+w, im.width)):
            px[xx, yy] = (*color, 255)

PANEL_X = [8, 88, 168]
CMD_X, CMD_Y, CMD_W, CMD_H = 10, [36, 76, 116], 76, 35
GRID_X = [8, 132]            # item / target grid columns (120-wide cells, pitch 124)
ITEM_Y = [46, 74, 102, 130]  # item rows, pitch 28
TECH_Y = [68, 96, 124]       # full-width tech rows, pitch 28
TARGET_Y = [60, 96, 132]     # target rows, pitch 36
ATTACK_WIDE = (8, 32, 240, 23)   # obj_win_btl[3] art in targets
GOLD, DARKGOLD = (255, 189, 49), (156, 99, 0)
ENEMY_NAMES = {0x10: "Roundillo", 0x0d: "Green Imp"}  # species ids seen in the diag capture

def draw_bottom_bar(im, bar_text=None):
    # Run/Back boxes are the 32x23 frame cell; the centre bar is the same
    # window frame drawn over the static BG2 bar (verified y=169..190).
    paste(im, frame_box[0], 0, 168)
    paste(im, run_icon, 1, 168)
    paste(im, frame_box[0], 224, 168)
    paste(im, b_icon, 227, 171)
    paste(im, wall.crop((32, 167, 224, 192)), 32, 167)
    draw_frame(im, 32, 168, 192, 23)
    if bar_text:
        big.draw(im, bar_text, 38, 175)

def draw_commands(im, acting=0, cmd_cur=0, members=None):
    draw_panels(im, members or [])
    labels = ["Attack", "Tech", "Item"]
    for r, y in enumerate(CMD_Y):
        draw_frame(im, CMD_X, y, CMD_W, CMD_H)
        label = labels[r]
        tw = big.width(label)
        big.draw(im, label, CMD_X + (CMD_W - tw)//2, y + 13)
    paste(im, cell_cur[0], CMD_X, CMD_Y[cmd_cur])
    draw_bottom_bar(im)

def draw_wide_button(im, label):
    """The full-width 240x22 button (targets): obj_win_btl[3] art at (8,32)."""
    draw_frame(im, *ATTACK_WIDE)
    big.draw(im, label, ATTACK_WIDE[0] + 8, ATTACK_WIDE[1] + 7)

def draw_techs(im, top=0, row=0, count=1, member=0, names=None, costs=None, members=None):
    """Techs: category tab + three full-width rows (name left, portrait icon and
    MP cost right); the selection is the 240x24 teal rail on the row."""
    draw_panels(im, members or [])
    names = names or ["Cyclone", "Slash", "Aura", "Water", "Fire", "Lightning", "Heal", "Ice"]
    draw_frame(im, 8, 32, 80, 14)   # the category tab (obj_win_btl[2]-sized)
    label = "Single Tech"
    big.draw(im, label, 8 + (80 - big.width(label))//2, 35)
    sel = min(max(row, 0), 2)
    for r in range(3):
        y = TECH_Y[r]
        ordinal = top + r
        if ordinal < count:
            draw_frame(im, 8, y, 240, 23)
            big.draw(im, names[ordinal % len(names)], 16, y + 7)
            paste(im, cell_chr[member % 7], 208, y + 4)
            cost = costs[ordinal % len(costs)] if costs else 2
            num_slots(im, cost, [221, 226, 231], y + 7)
            if r == sel:
                paste(im, cell_cur[3], 8, y)
        else:
            draw_frame(im, 8, y, 240, 23, prow=1)
    draw_bottom_bar(im, names[(top + sel) % len(names)] + " description")

def draw_items(im, top=0, cur=0, count=3, member=0, names=None, qtys=None, members=None):
    """Items: 2x4 grid, name left, quantity right-aligned; empty cells dim."""
    draw_panels(im, members or [])
    names = names or ["Potion", "Mid-Potion", "Ether", "Hi-Ether", "Tonic", "Revive", "Tent", "Shelter"]
    cursor_pos = None
    for k in range(8):
        r, c = k // 2, k % 2
        x, y = GRID_X[c], ITEM_Y[r]
        ordinal = top + k
        if ordinal < count:
            draw_frame(im, x, y, 116, 23)
            ink = YELLOW if ordinal == cur else (255, 255, 255)
            big.draw(im, names[ordinal % len(names)], x + 8, y + 7)
            q = qtys[ordinal % len(qtys)] if qtys else 1
            num_slots(im, q, [x + 98, x + 103], y + 7)
            if ordinal == cur: cursor_pos = (x, y)
        else:
            draw_frame(im, x, y, 116, 23, prow=1)
    if cursor_pos is None and count:
        cursor_pos = (GRID_X[0], ITEM_Y[0])
    if cursor_pos:
        paste(im, cell_cur[4], cursor_pos[0], cursor_pos[1])
    if count > 8:
        paste(im, arrow_down, 113, 146)
    draw_bottom_bar(im)

def draw_targets(im, cur=0, enemies=None, cmd_label="Attack", members=None):
    """Targets: the Attack button + a 2x3 grid; each live cell holds the enemy
    name (centred, yellow when chosen) over its HP bar; empty cells dim."""
    draw_panels(im, members or [])
    enemies = enemies or [dict(name="Roundillo", hp=24, max=24)] * 2 + [dict(name="Green Imp", hp=32, max=32)]
    draw_wide_button(im, cmd_label)
    sel_pos = None
    for k in range(6):
        r, c = k // 2, k % 2
        x, y = GRID_X[c], TARGET_Y[r]
        if k < len(enemies):
            e = enemies[k]
            draw_frame(im, x, y, 116, 31)
            ink = YELLOW if k == cur else (255, 255, 255)
            name = e.get('name') or ENEMY_NAMES.get(e.get('id', 0), "Enemy %02x" % e.get('id', 0))
            tw = big.width(name)
            big.draw(im, name, x + 57 - tw//2, y + 6, ink=ink)
            paste(im, hp_icon, x + 20, y + 20)
            gx, gy = x + 40, y + 21
            fill(im, gx+1, gy+1, 50, 4, (16, 16, 16))      # the inner track: black when unfilled
            fill(im, gx+1, gy, 50, 1, (16, 16, 16))        # black border, no corner pixels
            fill(im, gx+1, gy+5, 50, 1, (16, 16, 16))
            fill(im, gx, gy+1, 1, 4, (16, 16, 16))
            fill(im, gx+51, gy+1, 1, 4, (16, 16, 16))
            fill(im, gx+1, gy+1, 50, 1, (255, 255, 255))   # white line, full width
            fw = max(1, int(48 * e['hp'] / max(e['max'], 1)))
            fill(im, gx+2, gy+2, fw, 1, GOLD)              # gold fill between the caps
            fill(im, gx+2, gy+3, fw, 1, DARKGOLD)
            fill(im, gx+1, gy+4, 50, 1, (140, 140, 140))
            fill(im, gx+1, gy+2, 1, 1, (255, 255, 255))    # end caps: white over the fill row,
            fill(im, gx+50, gy+2, 1, 1, (255, 255, 255))   # grey on the dark-gold row
            fill(im, gx+1, gy+3, 1, 1, (140, 140, 140))
            fill(im, gx+50, gy+3, 1, 1, (140, 140, 140))
            if k == cur: sel_pos = (x, y)
        else:
            draw_frame(im, x, y, 116, 31, prow=1)
    if sel_pos:
        paste(im, cell_cur[5], sel_pos[0], sel_pos[1])
    sel_e = enemies[cur % len(enemies)]
    sel_name = sel_e.get('name') or ENEMY_NAMES.get(sel_e.get('id', 0), "Enemy")
    draw_bottom_bar(im, sel_name)

def make(name, fn):
    im = Image.new('RGBA', (256, 192), (0, 0, 0, 0))
    im.alpha_composite(wall)
    im.alpha_composite(chrome)
    fn(im)
    im.convert('RGB').save(os.path.join(OUT, name + '.png'))
    return im

frames = []
def _mk(name, fn):
    frames.append((name, make(name, fn)))
MEMBERS = [dict(id=0, hp=43, max_hp=96, mp=8, max_mp=12, atb=1.0),
           dict(id=2, hp=57, max_hp=75, mp=14, max_mp=14, atb=0.12)]  # atb: the panel gauge fraction
ITEMS3 = [("Potion", 3), ("Ether", 2), ("Panacea", 1)]
ENEMIES3 = [dict(name="Roundillo", hp=24, max=24), dict(name="Roundillo", hp=24, max=24),
            dict(name="Green Imp", hp=32, max=32)]
_mk('ds_idle', lambda im: draw_panels(im, MEMBERS) or draw_bottom_bar(im))
_mk('ds_commands_m0_attack', lambda im: draw_commands(im, 0, 0, MEMBERS))
_mk('ds_commands_m0_tech', lambda im: draw_commands(im, 0, 1, MEMBERS))
_mk('ds_commands_m0_item', lambda im: draw_commands(im, 0, 2, MEMBERS))
_mk('ds_commands_m1_tech', lambda im: draw_commands(im, 1, 1, MEMBERS))
_mk('ds_techs', lambda im: draw_techs(im, 0, 0, 1, 0, members=MEMBERS))
_mk('ds_items', lambda im: draw_items(im, 0, 0, 3, 0, qtys=[q for _, q in ITEMS3], members=MEMBERS))
_mk('ds_targets', lambda im: draw_targets(im, 0, ENEMIES3, members=MEMBERS))

cols = 4
rows = (len(frames) + cols - 1) // cols
W, H = 256, 192
sheet = Image.new('RGB', (cols*(W+8), rows*(H+18)), (18, 20, 24))
d = ImageDraw.Draw(sheet)
for i, (name, im) in enumerate(frames):
    x = (i % cols)*(W+8)+4
    y = (i // cols)*(H+18)+16
    sheet.paste(im.convert('RGB'), (x, y))
    d.text((x+2, y-14), name, fill=(235,235,235))
sheet.save(os.path.join(OUT, 'contact_sheet.png'))
print('previews:', len(frames), '->', OUT)

# --- RAM-driven previews + state report -------------------------------------
# The state cases mirror the diagnostic captures (same battle: 2 members,
# 3 enemies, 3 items) so they can be diffed against the .bmp files.
STATE_CASES = [
    dict(name='state_idle', member=0xFF),
    dict(name='state_commands_attack', member=0, cmd_cur=0,
         stats=((96, 59, 12, 8), (75, 62, 14, 14), (0x80, 0, 0, 0)), atb=(1.0, 0.12, 1.0)),
    dict(name='state_commands_tech', member=0, cmd_cur=1,
         stats=((96, 59, 12, 8), (75, 62, 14, 14), (0x80, 0, 0, 0)), atb=(1.0, 0.12, 1.0)),
    dict(name='state_commands_item', member=0, cmd_cur=2,
         stats=((96, 59, 12, 8), (75, 62, 14, 14), (0x80, 0, 0, 0)), atb=(1.0, 0.12, 1.0)),
    dict(name='state_commands_m1', member=1, cmd_cur=1,
         stats=((96, 59, 12, 8), (75, 62, 14, 14), (0x80, 0, 0, 0)), atb=(1.0, 0.12, 1.0)),
    dict(name='state_techs', member=0, list_open=1, tech=(0, 0, 1), atb=(1.0, 0.12, 1.0)),
    dict(name='state_items', member=0, list_open=2, item_top=0, item_cur=0, atb=(1.0, 0.12, 1.0),
         items=((0x4001, 3), (0x4004, 2), (0x400a, 1))),
    dict(name='state_targets', member=1, target_open=1, target_cur=0,
         enemies=((0x10, 24), (0x10, 24), (0x0d, 32))),
]
report = []
for case in STATE_CASES:
    name = case.pop('name')
    setup_ram(**case)
    s = read_state()
    im = Image.new('RGBA', (256, 192), (0, 0, 0, 0))
    im.alpha_composite(wall); im.alpha_composite(chrome)
    st = s['state']
    if st == 'commands': draw_commands(im, s['acting'], s['cmd_cur'], s['members'])
    elif st == 'techs': draw_techs(im, s['tech_top'], s['tech_row'], s['tech_count'], s['acting'], members=s['members'])
    elif st == 'items': draw_items(im, s['item_top'], s['item_cur'], len(s['items']), s['acting'],
                                  qtys=[q for _, q in s['items']], members=s['members'])
    elif st == 'targets': draw_targets(im, s['target_cur'], s['enemies'], members=s['members'])
    else: draw_panels(im, s['members']); draw_bottom_bar(im)
    im.convert('RGB').save(os.path.join(OUT, name + '.png'))
    report.append(f'{name}: {s}')
open(os.path.join(OUT, 'state_report.txt'), 'w', encoding='utf-8').write('\n'.join(report) + '\n')
print('state previews:', len(STATE_CASES))
