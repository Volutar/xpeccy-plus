# The Hexagons backdrop of the bezels: a seamless tile of beveled hex cells - raised walls with
# steep chamfers, recessed wells of random depth with perforated floors, a dark red channel
# along the walls - and the channel's light alone, for the running light. Generated: ours.
# usage: python tools/make_hex_tile.py res/bezels/hexagons.jpg res/bezels/hexagons-glow.png
# needs numpy, scipy, Pillow. Drawn for a 2160-pixel window (the app scales it to the window):
# 4 cells across, 2 double rows down; the lattice fits the tile exactly (x stretched by under
# 0.1 %), every random thing repeats with it. The room's light (brighter top left) is the
# shader's: a tile must repeat.
import sys
import numpy as np
from PIL import Image
from scipy import ndimage

out, glow_out = sys.argv[1], sys.argv[2]
VH = 2160
N, M = 4, 2
RED = 0.5                   # the channel's light at rest

S = VH / 2160.0
R = VH / 21.0               # a cell's outer radius (pointy top), to the wall's middle
W = int(round(N * np.sqrt(3) * R))
H = int(round(M * 3 * R))
R = H / (3.0 * M)           # the radius the rows fit
KX = (N * np.sqrt(3) * R) / W
WT = R * 0.085              # half the wall's top
BW = R * 0.075              # its chamfer down into the well
CH = R * 0.026              # half the channel
PITCH = R * 0.125           # the holes' pitch
HOLE = PITCH * 0.28         # ...and radius
rng = np.random.default_rng(5)
f32 = np.float32

def blur(a, s):
    return ndimage.gaussian_filter(a, s, mode='wrap')

# a pixel's middle; the cell it is in (cube rounding) and the point about the cell's middle
ys, xs = np.mgrid[0:H, 0:W].astype(f32)
xs = (xs + 0.5) * KX
ys = ys + 0.5
x3 = (np.sqrt(3) / 3 * xs - ys / 3) / R
z3 = (2 / 3 * ys) / R
y3 = -x3 - z3
rx, ry, rz = np.round(x3), np.round(y3), np.round(z3)
dx, dy, dz = np.abs(rx - x3), np.abs(ry - y3), np.abs(rz - z3)
m1 = (dx > dy) & (dx > dz)
m2 = ~m1 & (dy > dz)
rx = np.where(m1, -ry - rz, rx)
rz = np.where(~m1 & ~m2, -rx - ry, rz)
cq, cr = rx.astype(np.int64), rz.astype(np.int64)
px = xs - R * np.sqrt(3) * (cq + cr / 2)
py = ys - R * 1.5 * cr
del x3, y3, z3, rx, ry, rz, dx, dy, dz, m1, m2
# the distance to the cell's edge: the wall's middle line
inr = R * np.sqrt(3) / 2
d = np.min(np.stack([inr - (px * np.cos(a) + py * np.sin(a)) for a in np.deg2rad(np.arange(0, 360, 60))]), axis=0)

# a cell by its place in the tile: (q, r), (q + N, r) and (q - M, r + 2M) are one
rr = np.mod(cr, 2 * M)
ids = np.mod(cq + ((cr - rr) // (2 * M)) * M, N) + N * rr
tab = rng.random((N * 2 * M, 4)).astype(f32)
depth = 0.75 + 0.35 * tab[ids, 0]

# the height: the wall's top 1, the chamfer straight down, the well's floor at -depth;
# the channel a narrow round groove; the holes in rows half a pitch apart, clear of the chamfer
t = np.clip((d - WT) / BW, 0, 1)
hgt = 1.0 - (1.0 + depth) * t
groove = np.sqrt(np.clip(1 - (d / CH) ** 2, 0, 1))
hgt -= 0.30 * groove
rowh = PITCH * np.sqrt(3) / 2
row = np.round(py / rowh)
off = np.where(row % 2 == 0, 0.0, 0.5)
col_ = np.round(px / PITCH - off) + off
hd = np.hypot(px - col_ * PITCH, py - row * rowh)
floor = d > WT + BW + PITCH * 0.45
hole = np.clip((HOLE - hd) / (0.7 * S) + 0.5, 0, 1) * floor
hgt -= 0.9 * hole

# the light from the top left: normals, Lambert and a metal's sheen, occlusion, soft shadows
hb = blur(hgt * (R * 0.22), 0.45 * S)
gx = (np.roll(hb, -1, 1) - np.roll(hb, 1, 1)) * 0.5
gy = (np.roll(hb, -1, 0) - np.roll(hb, 1, 0)) * 0.5
nz = 1.0 / np.sqrt(gx * gx + gy * gy + 1)
nx, ny = -gx * nz, -gy * nz
L = np.array([-0.55, -0.62, 0.56], f32)
L /= np.linalg.norm(L)
lam = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, 1)
Hv = L + np.array([0, 0, 1], f32)
Hv /= np.linalg.norm(Hv)
spec = np.clip(nx * Hv[0] + ny * Hv[1] + nz * Hv[2], 0, 1) ** 30
occ = np.clip(1 - 0.9 * np.maximum(blur(hgt, R * 0.12) - hgt, 0), 0.2, 1)
occ_fine = np.clip(1 - 1.2 * np.maximum(blur(hgt, 2.0 * S) - hgt, 0), 0.3, 1)
sh = np.zeros_like(hgt)
for k in range(1, 15):
    o = k * R * 0.022
    moved = ndimage.shift(hgt, (o * 0.75, o * 0.65), order=1, mode='grid-wrap')
    sh = np.maximum(sh, (moved - hgt) - 0.11 * k)
shadow = np.clip(1 - 0.9 * blur(np.maximum(sh, 0), R * 0.05), 0.12, 1)

# the metal: walls a satin gunmetal with a grain drawn along, the floor darker
grain = rng.standard_normal((H, W)).astype(f32)
along = 1 + 0.9 * blur(grain, (0.5 * S, 6 * S))
sand = 1 + 0.12 * blur(grain, 0.8 * S)
mottle = 1 + 0.25 * blur(rng.standard_normal((H, W)).astype(f32), R * 0.4) * (R * 0.4 / 3)
alb = np.where(d < WT + BW, 0.070 * along, 0.060 * sand) * mottle
light = (0.05 + 1.2 * lam ** 1.4) * occ * occ_fine * shadow
col = np.stack([alb, alb * 1.03, alb * 1.09], -1) * light[..., None]
col += (0.14 * spec * occ * shadow)[..., None] * np.array([0.9, 0.95, 1.0], f32)
edge = np.exp(-((d - WT) / (0.8 * S)) ** 2) * np.clip(-(px * L[0] + py * L[1]) / R, 0, 1)
col += (0.05 * edge * shadow)[..., None]
col *= (1 - 0.9 * hole)[..., None]
# the channel's light: brighter at its bottom, a little spilling onto the wall
glowv = (groove ** 2) * (0.85 + 0.3 * tab[ids, 1])
spill = blur(glowv, 2.5 * S)
col += (RED * (0.085 * glowv + 0.03 * spill))[..., None] * np.array([1.0, 0.025, 0.015], f32)

img = (np.clip(col, 0, 1) ** (1 / 2.2) * 255).round().astype(np.uint8)
Image.fromarray(img).save(out, quality=92, subsampling=0)
glow = (np.clip(glowv + 0.5 * spill, 0, 1) * 255).round().astype(np.uint8)
Image.fromarray(glow).save(glow_out, optimize=True)
print(out, W, H)
