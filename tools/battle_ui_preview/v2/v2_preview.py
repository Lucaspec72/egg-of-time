"""Enhanced Battle UI v2 - harness test renders (1920x1080).

Everything is drawn in DS pixel space (384x216 at S=5) using the verified
geometry from the ds_preview parity generator, then nearest-neighbour upscaled -
spacing and alignment stay exact by construction.  The bottom screen is never
read; portraits/icons come from the ROM cells.

Layout directives (2026-12-07):
 - character boxes = the DS bottom-screen panels recreated 1:1, bottom-left
   corner, stacked upward, first member top -> last bottom; the acting member
   gets a 1px white outline
 - bottom-right = compact single-line buttons from the game assets; items keep
   the DS 2-column grid (two items per line, same input mapping)
 - boxes compacted as much as the art allows
"""
import os, sys, json
from PIL import Image, ImageDraw
sys.stdout.reconfigure(encoding="utf-8")

ROOT = r"C:\Users\Lucas\AppData\Local\Temp\opencode\nds-extract\files"
OUT = r"D:\Switch 2 Modding\NS2 Porting\Chrono Trigger EoT NX2\egg-of-time\tools\battle_ui_preview\v2\out"
os.makedirs(OUT, exist_ok=True)

W, H = 1920, 1080
S = 5                                    # art scale: H // 216
DW, DH = 384, 216                        # the DS-pixel canvas (16:9)
M = 4                                    # the screen margin, DS pixels

# ---------------------------------------------------------------- decode core
# (verbatim from the verified generator: tools/battle_ui_preview/generator/ds_preview.py)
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

def load(rel): return lz10(open(os.path.join(ROOT, rel), 'rb').read())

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
    objs = sorted(objs, key=lambda o: (o['y'], o['x']))   # the game's draw order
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
            w += g['adv'] if g else 6
        return max(w - 1, 0)

big = Font('msg/big/msgcmn.fnt')

# ---------------------------------------------------------------- art atlas
win_ncer, win_ncgr, win_nclr = 'menu/obj/obj_win_btl.NCER', 'menu/obj/obj_win_btl.NCGR', 'menu/plt/win_1_ncl.bin'
cur_ncer, cur_ncgr, cur_nclr = 'menu/obj/btcursor.NCER', 'menu/obj/btcursor.NCGR', 'menu/obj/cursor_1.NCLR'

frame_box = [render_cell(win_ncer, win_ncgr, win_nclr, 1, r).crop((0, 0, 32, 23)) for r in (0, 1)]
cell_cur = [render_cell(cur_ncer, cur_ncgr, cur_nclr, i) for i in range(15)]
cell_chr = [render_cell('menu/obj/chricon.NCER', 'menu/obj/chricon.NCGR', 'menu/obj/chara_00.NCLR', i, force_row=i) for i in range(7)]
cell_bti = [render_cell('menu/obj/bticon.NCER', 'menu/obj/bticon.NCGR', 'menu/obj/bticon.NCLR', i) for i in range(39)]

run_icon, b_icon = cell_bti[35], cell_bti[29]
hp_icon, mp_icon = cell_bti[37], cell_bti[38]
arrow_down = cell_cur[9]
GOLD, DARKGOLD = (255, 189, 49), (156, 99, 0)

# The root-menu buttons: uniform, single-line, the longest label across the
# ROM's languages is "Attaquer" (36px, sfc_btl.msg lang 3) + 12px padding.
CMD_W, BTN_H, BTN_PITCH = 56, 19, 24
GRID_PX, GRID_PY = 124, 28  # the DS item-grid pitch (2 items per line)
# The tech rows: the name starts at +8; the longest tech name across the ROM's
# languages is 79px ("Triple coup de pied", tech.msg lang 3), then an 8px gap,
# then the 40px portrait/cost block anchored to the row's right edge.
TECH_W = 8 + 79 + 8 + 40
TGT_W, TGT_PX = 92, 100   # the target cells: 92 wide, 8px between columns
REST_GAP = 1               # the character outline's rest margin; the pulse goes inward

# ---------------------------------------------------------------- state model
RAM = bytearray(0x400000)
def w8(a, v): RAM[a & 0x3fffff] = v & 0xff
def w16(a, v): w8(a, v & 0xff); w8(a+1, (v >> 8) & 0xff)
def w32(a, v): w16(a, v & 0xffff); w16(a+2, (v >> 16) & 0xffff)
def r8(a): return RAM[a & 0x3fffff]
def r16(a): return r8(a) | r8(a+1) << 8

A_ACTIVE, A_SLOT, A_LIST = 0x0211afb8, 0x0211af6b, 0x0211af71
A_CMD, A_TROW, A_TTOP, A_TCNT = 0x0211af72, 0x0211af75, 0x0211af7e, 0x0211b0a2
A_ICUR, A_ITOP, A_TCUR, A_TOPEN = 0x0211af7b, 0x0211af7c, 0x0211af93, 0x0211af89
A_MSGPLACE = 0x02075e30
A_STATS, A_PARTY, A_INV, A_TECHS = 0x0207291c, 0x0207291c-0x20, 0x02072fc0, 0x02073127
A_ENEMIES = 0x02119c00

NAMES = dict(items=["Potion", "Ether", "Panacea"],
             techs=["Cyclone", "Slash", "Aura", "Water"],
             enemies={0x10: "Roundillo", 0x0d: "Green Imp"})
ENEMY_ORDER = [0x10, 0x10, 0x0d]

def setup(state='commands', member=0, cmd=0, tech=(0, 0, 1), item=(0, 0), tcur=0,
          msg=False, msg_text="Roundillo", desc=""):
    RAM[:] = bytes(len(RAM))   # instant clear
    w32(0x02118c0c, 0x02119a80)
    w8(A_ACTIVE, 3); w8(A_SLOT, member); w8(A_MSGPLACE, 1)  # forced to the top screen
    w8(A_LIST, {'commands': 0, 'techs': 1, 'items': 2, 'targets': 0, 'idle': 0}[state])
    w8(A_TOPEN, 1 if state == 'targets' else 0)
    w8(A_CMD + member, cmd)
    w8(A_TTOP + member, tech[0]); w8(A_TROW + member, tech[1]); w8(A_TCNT + member, tech[2])
    w8(A_ITOP, item[0]); w8(A_ICUR, item[1]); w8(A_TCUR, tcur)
    for i, qty in enumerate((3, 2, 1)):
        w16(A_INV + i*4, 0x4001 + i*3); w16(A_INV + i*4 + 2, qty)
    for i in range(3): w8(A_TECHS + i, 0x80)
    for i, sid in enumerate(ENEMY_ORDER):
        w8(A_ENEMIES + i*0x80, sid)
        w16(A_ENEMIES + i*0x80 + 3, 24 if sid == 0x10 else 32)
        w16(A_ENEMIES + i*0x80 + 5, 24 if sid == 0x10 else 32)
    w8(A_PARTY, 0); w8(A_PARTY + 1, 2); w8(A_PARTY + 2, 0x80)   # Crono + Lucca, slot 2 empty
    for i, (mhp, hp, mmp, mp, atb) in enumerate(((96, 59, 12, 8, 1.0), (75, 62, 14, 14, 0.12))):
        w16(A_STATS + 0x60*i, mhp); w16(A_STATS + 0x60*i + 2, hp)
        w16(A_STATS + 0x60*i + 4, mmp); w16(A_STATS + 0x60*i + 6, mp)
        w8(0x02119a80 + 0x1000 + 0x5d2 + i, int(255 * atb)); w8(0x02119a80 + 0x1000 + 0x5e0 + i, 255)
    w8(0x0211b100, 1 if msg else 0)   # the message-queued flag
    return dict(state=state, member=member, cmd=cmd, msg=msg, msg_text=msg_text, desc=desc)

def read_state():
    st = 'targets' if r8(A_TOPEN) else {1: 'techs', 2: 'items'}.get(r8(A_LIST), 'commands')
    members = []
    for i in range(3):
        if r8(A_PARTY + i) == 0x80: continue
        base = A_STATS + 0x60*i
        cur = r8(0x02119a80 + 0x1000 + 0x5d2 + i); mx = r8(0x02119a80 + 0x1000 + 0x5e0 + i)
        members.append(dict(id=r8(A_PARTY + i), hp=r16(base+2), max_hp=r16(base),
                            mp=r16(base+6), max_mp=r16(base+4), atb=cur/max(mx, 1)))
    items = [(r16(A_INV + i*4), r16(A_INV + i*4 + 2)) for i in range(32)
             if (r16(A_INV + i*4) >> 8) == 0x40 and r16(A_INV + i*4 + 2)]
    enemies = [dict(id=r8(A_ENEMIES + i*0x80), hp=r16(A_ENEMIES + i*0x80 + 3),
                    max=r16(A_ENEMIES + i*0x80 + 5)) for i in range(8) if r16(A_ENEMIES + i*0x80 + 3)]
    return dict(state=st, member=r8(A_SLOT) if r8(A_SLOT) != 0xFF else -1,
                cmd=r8(A_CMD + max(r8(A_SLOT), 0)), members=members, items=items, enemies=enemies,
                tech_top=r8(A_TTOP), tech_row=r8(A_TROW), item_cur=r8(A_ICUR),
                tcur=r8(A_TCUR), msg=bool(r8(0x0211b100)), msg_place=r8(A_MSGPLACE))

# ------------------------------------------------- verified drawing primitives
# Every primitive adds ORG, so the verified compositions run unchanged anywhere.
ORG = [0, 0]

def P(im, art, x, y, dim=1.0):
    if art.width <= 1: return
    if dim != 1.0:
        a = art.copy(); p = a.load()
        for yy in range(a.height):
            for xx in range(a.width):
                r, g, b, al = p[xx, yy]
                if al: p[xx, yy] = (int(r*dim), int(g*dim), int(b*dim), al)
        art = a
    x += ORG[0]; y += ORG[1]
    x0, y0 = max(x, 0), max(y, 0)
    x1, y1 = min(x + art.width, im.width), min(y + art.height, im.height)
    if x1 <= x0 or y1 <= y0: return
    im.alpha_composite(art.crop((x0 - x, y0 - y, x1 - x, y1 - y)), (x0, y0))

def F(im, x, y, w, h, color):
    px = im.load()
    x += ORG[0]; y += ORG[1]
    for yy in range(max(y, 0), min(y+h, im.height)):
        for xx in range(max(x, 0), min(x+w, im.width)):
            px[xx, yy] = (*color, 255)

def FR(im, x, y, w, h, prow=0):
    """The verified 9-slice of the 32x23 window frame cell (gradient interior)."""
    src = frame_box[prow if prow in (0, 1) else 0]
    sp = src.load()
    SW, SH = src.width, src.height
    L, T, R, B = 5, 4, 5, 3
    w = max(w, L + R); h = max(h, T + B)
    inter_h = SH - T - B
    inter_w = SW - L - R
    ox, oy = ORG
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
                X, Y = ox + x + xx, oy + y + yy
                if 0 <= X < im.width and 0 <= Y < im.height:
                    im.alpha_composite(Image.new('RGBA', (1, 1), c), (X, Y))
    F(im, x, y + h, w, 1, (13, 13, 13) if prow else (0, 0, 0))   # the game's shadow line

def T(im, s, x, y, ink=(255, 255, 255)):
    px = im.load()
    x += ORG[0]; y += ORG[1]
    cx = x
    for ch in s:
        g = big.glyph(ch)
        if not g: cx += 6; continue
        for ry, row in enumerate(g['rows']):
            for rx, v in enumerate(row):
                if not v: continue
                c = (8, 10, 12) if v == 3 else ink
                X, Y = cx + rx, y + ry
                if 0 <= X < im.width and 0 <= Y < im.height: px[X, Y] = (*c, 255)
        cx += g['adv']

def NS(im, value, slots, y, ink=(255, 255, 255)):
    """Right-aligned number with natural advances (verified)."""
    s = str(value)
    ox = slots[-1] + ORG[0]
    y += ORG[1]
    px = im.load()
    for k, ch in enumerate(reversed(s)):
        if k >= len(slots): break
        g = big.glyph(ch)
        if k: ox -= (g['adv'] if g else 6)
        cx = ox
        for ry, row in enumerate(g['rows']):
            for rx, v in enumerate(row):
                if not v: continue
                c = (8, 10, 12) if v == 3 else ink
                X, Y = cx + rx, y + ry
                if 0 <= X < im.width and 0 <= Y < im.height: px[X, Y] = (*c, 255)
        cx += g['adv']

def OUTL(im, x, y, w, h, color=(255, 255, 255), gap=0):
    """A 1px outline around the box (the acting-member mark).  The right edge
    sits on the art's last column; gap grows the outline outward (the pulse)."""
    F(im, x - 1 - gap, y - 1 - gap, w + 1 + 2 * gap, 1, color)
    F(im, x - 1 - gap, y + h + gap, w + 1 + 2 * gap, 1, color)
    F(im, x - 1 - gap, y - gap, 1, h + 2 * gap, color)
    F(im, x + w - 1 + gap, y - gap, 1, h + 2 * gap, color)

# ------------------------------------------------- verified compositions
CUR_SLOTS = [37, 42, 47]     # current value digits (panel-relative, verified)
MAX_SLOTS = [61, 66, 71]     # max value digits (verified)
SLASH_X = 52                 # the "/" origin (verified)

def atb_gauge(im, frac):
    """The panel ATB gauge at panel-relative (6,23), 66 wide (verified pixels)."""
    gx, gy = 6, 23
    F(im, gx+1, gy+1, 66, 4, (16, 16, 16))
    F(im, gx+1, gy, 66, 1, (16, 16, 16))
    F(im, gx+1, gy+5, 66, 1, (16, 16, 16))
    F(im, gx, gy+1, 1, 4, (16, 16, 16))
    F(im, gx+67, gy+1, 1, 4, (16, 16, 16))
    F(im, gx+1, gy+1, 66, 1, (255, 255, 255))
    fw = max(1, int(64 * frac))
    F(im, gx+2, gy+2, fw, 1, (0, 165, 247))
    F(im, gx+2, gy+3, fw, 1, (0, 90, 206))
    F(im, gx+1, gy+4, 66, 1, (140, 140, 140))
    F(im, gx+1, gy+2, 1, 1, (255, 255, 255))
    F(im, gx+1, gy+3, 1, 1, (140, 140, 140))
    F(im, gx+66, gy+2, 1, 1, (255, 255, 255))
    F(im, gx+66, gy+3, 1, 1, (140, 140, 140))

def panel(im, m):
    """One 80x32 character box: the DS panel content, 1:1 (verified)."""
    FR(im, 0, 0, 80, 32)
    P(im, cell_chr[m['id'] % 7], 4, 4)
    P(im, hp_icon, 17, 4)
    NS(im, m['hp'], CUR_SLOTS, 3)
    T(im, '/', SLASH_X, 3)
    NS(im, m['max_hp'], MAX_SLOTS, 3)
    P(im, mp_icon, 17, 13)
    NS(im, m['mp'], CUR_SLOTS, 12)
    T(im, '/', SLASH_X, 12)
    NS(im, m['max_mp'], MAX_SLOTS, 12)
    atb_gauge(im, m.get('atb', 1.0))

def run_box(im):
    FR(im, 0, 0, 32, 23)
    P(im, run_icon, 1, 0)

def b_box(im):
    FR(im, 0, 0, 32, 23)
    P(im, b_icon, 3, 3)

def bar(im, text, w=168):
    FR(im, 0, 0, w, 23)
    T(im, text, 6, 7)

def cmd_button(im, label, w):
    FR(im, 0, 0, w, BTN_H)
    tw = big.width(label)
    T(im, label, (w - tw) // 2, (BTN_H - big.height) // 2)

def wide_button(im, label):
    FR(im, 0, 0, 240, 23)
    T(im, label, 8, 7)

_RAILS = {}
def rail_art(w):
    """The DS row rail (btcursor cell 3) rebuilt at any width: its bands are
    uniform horizontally, so the ends keep the art and the middle samples it."""
    if w in _RAILS: return _RAILS[w]
    src = cell_cur[3]; sp = src.load()
    out = Image.new('RGBA', (w, 24), (0, 0, 0, 0)); op = out.load()
    for y in range(24):
        for x in range(w):
            if 4 <= y < 20 and 4 <= x < w - 4: continue   # the open interior
            sx = x if x < 100 else (x - w + 240 if x >= w - 100 else 120)
            op[x, y] = sp[sx, y]
    _RAILS[w] = out
    return out

_BRACKETS = {}
def cmd_bracket(w, h):
    """The game's command-button bracket (btcursor cell 0, 76x36 around a
    76x35 button) rebuilt at any size: its bands are uniform horizontally, so
    the caps keep the art and the middle samples it."""
    key = (w, h)
    if key in _BRACKETS: return _BRACKETS[key]
    src = cell_cur[0]; sp = src.load()
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0)); op = out.load()
    for y in range(h):
        if y < 4: sy = y
        elif y >= h - 4: sy = 32 + (y - (h - 4))
        else: sy = 4 + (y - 4) % 28
        for x in range(w):
            if 4 <= y < h - 4 and 4 <= x < w - 4: continue   # the open interior
            sx = x if x < 8 else (x - w + 76 if x >= w - 8 else 38)
            op[x, y] = sp[sx, sy]
    _BRACKETS[key] = out
    return out

_TBRK = {}
def target_bracket(w):
    """The game's target bracket (btcursor cell 5, 117x32 for a 116x31 cell)
    rebuilt at any width; w is the cell's width + 1."""
    if w in _TBRK: return _TBRK[w]
    src = cell_cur[5]; sp = src.load()
    out = Image.new('RGBA', (w, 32), (0, 0, 0, 0)); op = out.load()
    for y in range(32):
        for x in range(w):
            if 4 <= y < 28 and 4 <= x < w - 4: continue   # the open interior
            sx = x if x < 8 else (x - w + 117 if x >= w - 8 else 60)
            op[x, y] = sp[sx, y]
    _TBRK[w] = out
    return out

def tech_row(im, name, cost, member, w=TECH_W):
    FR(im, 0, 0, w, 23)
    T(im, name, 8, 7)
    P(im, cell_chr[member % 7], w - 40, 4)
    NS(im, cost, [w - 27, w - 22, w - 17], 7)

def target_cell(im, name, hp, mx):
    FR(im, 0, 0, 116, 31)
    tw = big.width(name)
    T(im, name, 49 - tw // 2, 6)
    P(im, hp_icon, 12, 20)
    gx, gy = 32, 21
    F(im, gx+1, gy+1, 50, 4, (16, 16, 16))
    F(im, gx+1, gy, 50, 1, (16, 16, 16))
    F(im, gx+1, gy+5, 50, 1, (16, 16, 16))
    F(im, gx, gy+1, 1, 4, (16, 16, 16))
    F(im, gx+51, gy+1, 1, 4, (16, 16, 16))
    F(im, gx+1, gy+1, 50, 1, (255, 255, 255))
    fw = max(1, int(48 * hp / max(mx, 1)))
    F(im, gx+2, gy+2, fw, 1, GOLD)
    F(im, gx+2, gy+3, fw, 1, DARKGOLD)
    F(im, gx+1, gy+4, 50, 1, (140, 140, 140))
    F(im, gx+1, gy+2, 1, 1, (255, 255, 255))
    F(im, gx+50, gy+2, 1, 1, (255, 255, 255))
    F(im, gx+1, gy+3, 1, 1, (140, 140, 140))
    F(im, gx+50, gy+3, 1, 1, (140, 140, 140))

def outline_screen(im, x, y, w, h, gap):
    """The character outline in screen space, drawn 2x supersampled and
    downscaled, so fractional gaps render as smooth sub-pixel motion."""
    R = lambda v: int(round(v * S * 2))
    ss = Image.new('RGBA', (W * 2, H * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(ss)
    T = S * 2                                    # 1 DS px thick, at 2x
    x0, y0 = R(x - 1 - gap), R(y - 1 - gap)
    x1, y1 = R(x + w - 1 + gap) + T, R(y + h + gap) + T
    d.rectangle([x0, y0, x1 - 1, y0 + T - 1], fill=(255, 255, 255, 255))          # top
    d.rectangle([x0, y1 - T, x1 - 1, y1 - 1], fill=(255, 255, 255, 255))          # bottom
    d.rectangle([x0, y0 + T, x0 + T - 1, y1 - T - 1], fill=(255, 255, 255, 255))  # left
    d.rectangle([x1 - T, y0 + T, x1 - 1, y1 - T - 1], fill=(255, 255, 255, 255))  # right
    im.alpha_composite(ss.resize((W, H), Image.LANCZOS))

# ---------------------------------------------------------------- hit rects
hits = []
def hit(x, y, w, h, action, bx=0, by=0):
    hits.append(dict(x0=x * S, y0=y * S, x1=(x + w) * S, y1=(y + h) * S,
                     action=action, bx=bx, by=by))

# ---------------------------------------------------------------- screen compose

def compose(st, s, gap=REST_GAP):
    global ORG
    im = Image.new('RGBA', (DW, DH), (0, 0, 0, 0))
    members, enemies, items = s['members'], s['enemies'], s['items']

    # --- top-left: the run box; beside it the battle message box at the
    # original's size: ~264x24 DS px, measured off a 1080p screenshot at the
    # port's exact x5 scale (1317x122 screen px) - same height as our other
    # boxes (23 art rows + the shadow), 33 tiles wide
    ORG = [M, M]
    run_box(im)
    hit(M, M, 32, 23, 'run')
    if st['msg']:
        mx = (DW - 264) // 2
        ORG = [mx, M]
        FR(im, 0, 0, 264, 23)
        T(im, st['msg_text'], 8, 7)
        hit(mx, M, 264, 24, 'message')

    # --- bottom-left: the character boxes, stacked upward, first member on top
    n = len(members)
    for k, m in enumerate(members[:3]):
        x, y = M, (DH - 1 - M - 32) - (n - 1 - k) * 35
        ORG = [x, y]
        panel(im, m)
        hit(x, y, 80, 32, 'switch', k)

    state = s['state']
    if state not in ('commands', 'idle'):
        # --- bottom-right corner: the Back box (the root menu has none)
        ORG = [DW - M - 32, DH - 1 - M - 23]
        b_box(im)
        hit(DW - M - 32, DH - 1 - M - 23, 32, 23, 'back')
        # --- the bottom-screen info bar: the entry's description (items/techs)
        # or the chosen enemy's name (targets), left of the Back box, aligned
        if state == 'targets' and s['enemies']:
            e = s['enemies'][min(s['tcur'], len(s['enemies']) - 1)]
            info = NAMES['enemies'].get(e['id'], "Enemy %02x" % e['id'])
        else:
            info = st['desc']
        if info:
            w = big.width(info) + 12
            ORG = [DW - M - 34 - w, DH - 1 - M - 23]
            bar(im, info, w)
            hit(DW - M - 34 - w, DH - 1 - M - 23, w, 23, 'info')
    if state == 'commands':
        for r, label in enumerate(("Attack", "Tech", "Item")):
            y = (DH - 1 - M - BTN_H) - (2 - r) * BTN_PITCH   # Attack top, Item at the bottom edge
            ORG = [DW - M - CMD_W, y]
            cmd_button(im, label, CMD_W)
            hit(DW - M - CMD_W, y, CMD_W, BTN_H, 'command', r)
            if r == s['cmd']:
                P(im, cmd_bracket(CMD_W, BTN_H + 1), 0, 0)    # the game's own bracket
    elif state == 'techs':
        top, row = s['tech_top'], s['tech_row']
        for r in range(3):
            y = (DH - 1 - M - 23) - 28 * (3 - r)
            ORG = [DW - M - TECH_W, y]
            ordinal = top + r
            tech_row(im, NAMES['techs'][ordinal % len(NAMES['techs'])], 2, s['member'])
            hit(DW - M - TECH_W, y, TECH_W, 23, 'entry', r)
            if r == row:
                P(im, rail_art(TECH_W), 0, 0)         # the rail, rebuilt at the row's width
    elif state == 'items':
        for k in range(8):                          # the full 2x4 grid, dim empties
            r, c = k // 2, k % 2
            x, y = DW - M - 116 - (1 - c) * GRID_PX, (DH - 1 - M - 23) - 28 * (4 - r)
            ORG = [x, y]
            dim = k >= len(items)
            name = NAMES['items'][k % len(NAMES['items'])]
            qty = items[k][1] if not dim else 0
            FR(im, 0, 0, 116, 23, prow=1 if dim else 0)
            if not dim:
                ink = (255, 255, 255)
                T(im, name, 8, 7, ink)
                NS(im, qty, [98, 103], 7)
            hit(x, y, 116, 23, 'entry', k)
            if k == s['item_cur']:
                P(im, cell_cur[4], 0, 0)              # the verified cell bracket (ORG-relative)
        if len(items) > 8:
            ORG = [0, 0]
            P(im, arrow_down, DW - M - 116 - 124 + 105, (DH - 1 - M - 23) - 28 - 10)
    elif state == 'targets':
        for k in range(6):
            r, c = k // 2, k % 2
            x, y = DW - M - TGT_W - (1 - c) * TGT_PX, (DH - 1 - M - 23) - 34 * (3 - r)
            ORG = [x, y]
            dim = k >= len(enemies)
            FR(im, 0, 0, TGT_W, 31, prow=1 if dim else 0)
            if not dim:
                e = enemies[k]
                name = NAMES['enemies'].get(e['id'], "Enemy %02x" % e['id'])
                tw = big.width(name)
                T(im, name, (TGT_W - 2) // 2 - tw // 2, 6)
                P(im, hp_icon, 10, 20)
                gx, gy = 30, 21
                F(im, gx+1, gy+1, 50, 4, (16, 16, 16))
                F(im, gx+1, gy, 50, 1, (16, 16, 16))
                F(im, gx+1, gy+5, 50, 1, (16, 16, 16))
                F(im, gx, gy+1, 1, 4, (16, 16, 16))
                F(im, gx+51, gy+1, 1, 4, (16, 16, 16))
                F(im, gx+1, gy+1, 50, 1, (255, 255, 255))
                fw = max(1, int(48 * e['hp'] / max(e['max'], 1)))
                F(im, gx+2, gy+2, fw, 1, GOLD)
                F(im, gx+2, gy+3, fw, 1, DARKGOLD)
                F(im, gx+1, gy+4, 50, 1, (140, 140, 140))
                F(im, gx+1, gy+2, 1, 1, (255, 255, 255))
                F(im, gx+50, gy+2, 1, 1, (255, 255, 255))
                F(im, gx+1, gy+3, 1, 1, (140, 140, 140))
                F(im, gx+50, gy+3, 1, 1, (140, 140, 140))
            hit(x, y, TGT_W, 31, 'entry', k)
            if k == s['tcur']:
                P(im, target_bracket(TGT_W + 1), -1, 0)   # the bracket ends on the cell's edge

    # --- the acting member's white outline: drawn in screen space, so its gap
    # can take fractions of a DS pixel and the pulse can breathe smoothly
    card = None
    if 0 <= s['member'] < len(members):
        k = s['member']
        card = (M, (DH - 1 - M - 32) - (n - 1 - k) * 35)

    # upscale: nearest neighbour keeps every DS pixel crisp
    up = im.resize((W, H), Image.NEAREST)
    bg = Image.new('RGBA', (W, H), (10, 11, 14, 255))
    d = ImageDraw.Draw(bg)
    d.rectangle((W // 3, H // 3, 2 * W // 3, 2 * H // 3), fill=(16, 18, 22, 255))
    d.text((W // 2 - 60, H // 2 - 10), "battle action", fill=(70, 76, 84))
    bg.alpha_composite(up)
    if card:
        outline_screen(bg, card[0], card[1], 80, 32, gap)
    return bg.convert('RGB')

def render(name, setup_kwargs):
    global hits
    hits = []
    print('rendering', name, '...', flush=True)
    st = setup(**setup_kwargs)
    s = read_state()
    st = {**st, **s}
    im = compose(st, s)
    im.save(os.path.join(OUT, name + '.png'))
    json.dump(hits, open(os.path.join(OUT, 'hits_%s.json' % name), 'w'), indent=1)

render('v2_idle', dict(state='idle'))
render('v2_commands', dict(state='commands', member=0, cmd=0))
render('v2_commands_msg', dict(state='commands', member=0, cmd=0, msg=True, msg_text="Roundillo PV 60/60"))
render('v2_techs', dict(state='techs', member=0, tech=(0, 0, 1), desc="Cyclone - Whirl about enemy str..."))
render('v2_items', dict(state='items', item=(0, 0), desc="Restores 50 HP."))
render('v2_targets', dict(state='targets', member=1, tcur=0))

# the outline pulse (the DS L-bits grow and shrink): the commands frame, gap 0-2
st = setup(state='commands', member=0, cmd=0)
s = read_state()
st = {**st, **s}
# the breathing cycle: hold expanded, ease down to the contracted key, hold,
# ease back - sine-eased so the movement ramps down on arrival
import math
def _breathe():
    out = []
    def ease(a, b, steps):
        for k in range(1, steps + 1):
            tt = k / steps
            out.append(a + (b - a) * 0.5 * (1 - math.cos(math.pi * tt)))
    out += [0.0] * 3      # hold, expanded
    ease(0, -1, 10)       # shrink onto the card, eased
    out += [-1.0] * 3     # hold, contracted
    ease(-1, 0, 10)       # expand again, eased
    return out
gif = [compose(st, s, gap=g) for g in _breathe()]
gif[0].save(os.path.join(OUT, 'v2_pulse.gif'), save_all=True,
            append_images=gif[1:], duration=100, loop=0)
print('pulse GIF written')

frames = [Image.open(os.path.join(OUT, n + '.png')) for n in
          ('v2_idle', 'v2_commands', 'v2_commands_msg', 'v2_techs', 'v2_items', 'v2_targets')]
cols = 2
tw, th = W // 2, H // 2
sheet = Image.new('RGB', (cols * (tw + 8), 3 * (th + 20)), (18, 20, 24))
dd = ImageDraw.Draw(sheet)
for i, (name, f) in enumerate(zip(('v2_idle', 'v2_commands', 'v2_commands_msg', 'v2_techs', 'v2_items', 'v2_targets'), frames)):
    x = (i % cols) * (tw + 8) + 4; y = (i // cols) * (th + 20) + 16
    sheet.paste(f.resize((tw, th)), (x, y))
    dd.text((x + 2, y - 13), name, fill=(235, 235, 235))
sheet.save(os.path.join(OUT, 'v2_sheet.png'))
print('done: 6 frames ->', OUT)
