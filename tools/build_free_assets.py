#!/usr/bin/env python3
"""Build a CavEX assets folder from freely licensed texture packs only.

Usage:
  build_free_assets.py --reference assets --out assets3 \
      --libreprog DIR --earth-ash DIR --ppce DIR [--voxelibre DIR] [--pp-minetest DIR] [--oga DIR]

--reference is the current assets folder. It is used as the target look only:
for every image (and every atlas tile) CavEX loads, the candidate from the
free packs that looks most like it is taken. No pixel of it is copied, and a
candidate that copies it (half or more of its pixels identical) is rejected.

Order: LibreProg first (BSD-3-Clause). Every gap it leaves is filled with the
most similar candidate of the other packs; a candidate is only used when it is
closer to the target than leaving the spot empty. TEXTURE_SOURCES.md in the
output lists the source and licence of every file, tile and region.
"""
import argparse
import ast
import glob
import os
import re
import shutil
import sys

import numpy as np
from PIL import Image

TILE = 16
COPY_LIMIT = 0.5

LICENSES = {
    "LibreProg": "BSD-3-Clause, the LibreProg artists and developers, https://github.com/OpenBetaGroup/LibreProg",
    "Earth & Ash": "CC0-1.0, CaveWii project (CavEX ReCrafted), \"Earth & Ash\" pack",
    "CaveWii": "CC0-1.0, CaveWii project (CavEX ReCrafted), isabella-extras originals",
    "CaveWii GPL": "GPL-3.0-or-later, CaveWii project (CavEX ReCrafted)",
    "Pixel Perfection CE": "CC BY-SA 4.0, XSSheep and the Pixel Perfection CE contributors, https://github.com/Athemis/PixelPerfectionCE",
    "VoxeLibre": "CC BY-SA 4.0 (Pixel Perfection by XSSheep; per-mod details in VoxeLibre's LEGAL.md), https://git.minetest.land/VoxeLibre/VoxeLibre",
    "Pixel Perfection (Minetest)": "CC BY-SA 4.0, Hugh \"XSSheep\" Rutland, https://github.com/minetest-texture-packs/Pixel-Perfection",
    "OpenGameArt": "CC0-1.0, \"Assorted Minecraft style textures\", https://opengameart.org/node/154577",
    "CavEX": "GPL-3.0-or-later, CavEX project",
    "CavEX (xtreme8000) font": "CC BY 4.0, 8x8 bitmap font by xtreme8000 (original CavEX)",
    "CavEX (xtreme8000) WiiBrew": "WiiBrew controller button images (Clorox, Flark, Hiker13526, Crayon), licence unknown, as used by the original CavEX",
    "Homebrew Channel": "GPL-2.0, Homebrew Channel pointer by fail0verflow, as used by the original CavEX",
    "Brycen's Modern GUI": "CC0-1.0, BrycenPro15, https://modrinth.com/resourcepack/brycens-modern-gui",
    "Isabella II (fCavEX)": "CC BY 3.0, \"Isabella II\" by Bonemouse, via fCavEX (https://github.com/jilleb/fCavEX), same pixels as the previous CavEX particles",
    "Isabella II": "CC BY 3.0, \"Isabella II\" by Bonemouse, as used by the original CavEX (its author notes some textures are based on Mojang's)",
}

# LibreProg whole files: CavEX path -> LibreProg path
LP_FILES = {
    "mob/char.png": "mob/steve.png",
    "entity/creeper.png": "mob/creeper.png",
    "entity/pig.png": "mob/pig.png",
    "misc/shadow.png": "misc/shadow.png",
}

# LibreProg regions of gui_2.png: (file, source box, destination)
LP_GUI2 = [
    ("gui/gui.png", (0, 0, 182, 22), (0, 0)),
    ("gui/gui.png", (0, 22, 24, 46), (208, 0)),
    ("gui/gui.png", (0, 46, 200, 66), (0, 22)),
    ("gui/gui.png", (0, 66, 200, 86), (0, 42)),
    ("gui/gui.png", (0, 86, 200, 106), (0, 62)),
    ("gui/icons.png", (0, 0, 100, 27), (0, 229)),
    ("gui/background.png", (0, 0, 16, 16), (182, 0)),
]

# Whole-file candidates: CavEX path -> [(source, relative path)]
FILE_CANDIDATES = {
    "anim.png": [("Earth & Ash", "anim.png"), ("CaveWii GPL", "beta-base/anim.png")],
    "default.png": [("CavEX (xtreme8000) font", "default.png"), ("Earth & Ash", "font/default.png"), ("CaveWii", "../packs/isabella-ii/font/default.png"),
                    ("Pixel Perfection CE", "font/ascii.png")],
    "pointer.png": [("CaveWii", "../packs/isabella-ii/pointer.png")],
    "controls.png": [("Earth & Ash", "controls.png")],
    "controls_2.png": [("CaveWii GPL", "gui/controller-pictures.png")],
    "entity/minecart.png": [("Earth & Ash", "item/cart.png"), ("Pixel Perfection CE", "entity/minecart.png")],
    "entity/sheep.png": [("Earth & Ash", "mob/sheep.png"), ("Pixel Perfection CE", "entity/sheep/sheep.png")],
    "entity/sheep_fur.png": [("Earth & Ash", "mob/sheep_fur.png"), ("Pixel Perfection CE", "entity/sheep/sheep_fur.png")],
    "entity/slime.png": [("Earth & Ash", "mob/slime.png"), ("Pixel Perfection CE", "entity/slime/slime.png")],
    "environment/clouds.png": [("Earth & Ash", "environment/clouds.png"), ("Pixel Perfection CE", "environment/clouds.png")],
    "terrain/sun.png": [("Earth & Ash", "terrain/sun.png"), ("Pixel Perfection CE", "environment/sun.png")],
    "terrain/moon.png": [("Earth & Ash", "terrain/moon.png"), ("Pixel Perfection CE", "environment/moon_phases.png#0,0,0.25,0.5")],
    "misc/water.png": [("Earth & Ash", "misc/water.png"), ("Pixel Perfection CE", "misc/underwater.png"),
                       ("Pixel Perfection CE", "block/water_still.png")],
    "misc/lava.png": [("Pixel Perfection CE", "block/lava_still.png"), ("Pixel Perfection CE", "block/lava_flow.png")],
    "gui/inventory.png": [("Brycen's Modern GUI", "gui/container/inventory.png"), ("Earth & Ash", "gui/inventory.png"), ("Pixel Perfection CE", "gui/container/inventory.png")],
    "gui/crafting.png": [("Brycen's Modern GUI", "gui/container/crafting_table.png"), ("Earth & Ash", "gui/crafting.png"), ("Pixel Perfection CE", "gui/container/crafting_table.png")],
    "gui/furnace.png": [("Earth & Ash", "gui/furnace.png"), ("Pixel Perfection CE", "gui/container/furnace.png")],
    "gui/dispenser.png": [("Earth & Ash", "gui/trap.png"), ("Pixel Perfection CE", "gui/container/dispenser.png")],
    "gui/chest.png": [("Brycen's Modern GUI", "gui/container/generic_54.png"), ("Earth & Ash", "gui/chest.png"), ("Earth & Ash", "gui/iron_chest.png"),
                      ("Pixel Perfection CE", "gui/container/generic_54.png")],
    "gui/double_chest.png": [("Brycen's Modern GUI", "gui/container/generic_54.png"), ("Earth & Ash", "gui/chest.png"), ("Earth & Ash", "gui/iron_chest.png"),
                             ("Pixel Perfection CE", "gui/container/generic_54.png")],
    "gui/brewing_stand.png": [("Brycen's Modern GUI", "gui/container/brewing_stand.png"), ("Pixel Perfection CE", "gui/container/brewing_stand.png")],
    "gui/enchanting_table.png": [("Pixel Perfection CE", "gui/container/enchanting_table.png")],
}
for _m, _pp in (("cloth", "leather"), ("chain", "chainmail"), ("iron", "iron"), ("gold", "gold"), ("diamond", "diamond")):
    for _n in (1, 2):
        FILE_CANDIDATES["armor/%s_%d.png" % (_m, _n)] = [
            ("Earth & Ash", "armor/%s_%d.png" % (_m, _n)),
            ("Pixel Perfection CE", "models/armor/%s_layer_%d.png" % (_pp, _n))]

# Taken as they are from the original CavEX (xtreme8000), by the maintainer's choice
FIXED_FILES = {
    "controls.png": ("CavEX (xtreme8000) WiiBrew", "controls.png"),
    "pointer.png": ("Homebrew Channel", "pointer.png"),
    "terrain/sun.png": ("Isabella II", "terrain/sun.png"),
    "terrain/moon.png": ("Isabella II", "terrain/moon.png"),
}

# gui_2.png gaps are filled block by block from these sheets (same layout as CavEX)
GUI2_SHEETS = [("Earth & Ash", "gui_2.png")]

# Tiles whose candidates are fixed by file name (regex on the file name): (atlas, x, y) -> regex
DYES = ["ink_sac|black_dye", "red_dye|rose_red", "green_dye|cactus_green", "cocoa_beans|brown_dye",
        "lapis_lazuli|blue_dye", "purple_dye", "cyan_dye", "light_gray_dye",
        "gray_dye", "pink_dye", "lime_dye", "yellow_dye|dandelion_yellow", "light_blue_dye",
        "magenta_dye", "orange_dye", "bone_meal|white_dye"]
HINTS = {}
for _i, _r in enumerate(DYES):
    HINTS[("items.png", 14 + _i // 8, 4 + _i % 8)] = r"^(item_)?(mcl_dye_)?(%s)\.png$" % _r
for _y in range(9, 14):
    for _x in range(0, 7 if _y < 13 else 4):
        HINTS[("items.png", _x, _y)] = r"^compass_\d+\.png$"
for _y in range(13, 16):
    for _x in range(4, 16):
        HINTS[("items.png", _x, _y)] = r"^clock_\d+\.png$"
for _y in (12, 13):
    for _x in (13, 14, 15):
        HINTS[("terrain.png", _x, _y)] = r"water"
for _y in (14, 15):
    for _x in (13, 14, 15):
        HINTS[("terrain.png", _x, _y)] = r"lava"

# particles.png: the enchanting table book CavEX draws (world.c) lives below y 88, at twice
# the size of Minecraft's book texture: covers (0,0)-(34,10) at (0,90), pages (0,10)-(12,19) at (0,110)
BOOK_TOP = 88
BOOK_PARTS = [((0, 0, 34, 10), (0, 90)), ((0, 10, 12, 19), (0, 110))]

# tiles taken from Earth & Ash's same tile, chosen by hand: the closest candidates by
# measure were a blue Minetest bed and an enderman background as cactus side
EA_TILES = {(5, 4), (6, 4), (7, 4), (5, 9), (6, 9), (7, 9)}

# CavEX's own labelled stand-in tiles (text "FIRE TEX HOST")
CAVEX_LABELS = {("terrain.png", 15, 1), ("terrain.png", 15, 2)}

# redstone dust (white, tinted red by the game): built from Earth & Ash's crossing at (4, 10),
# keeping only the arms the target tile has (crossing, line, T piece)
DUST_TILES = [(4, 10), (5, 10), (4, 11), (5, 11)]

# tripwire: straight, corner, T piece; candidates may be turned or mirrored
TRIPWIRE = {(3, 13): "gunpowder_straight|tripwire_straight", (4, 13): "gunpowder_curved|tripwire_corner",
            (5, 13): "gunpowder_t_junction|tripwire_t"}
for _xy, _r in TRIPWIRE.items():
    HINTS[("terrain.png",) + _xy] = _r
ROTATE = {("terrain.png",) + _xy for _xy in TRIPWIRE}
# tripwire crossing (6, 13): the T piece at (5, 13) plus its right arm mirrored to the left
TRIPWIRE_CROSS = ((6, 13), (5, 13))

PLACEHOLDERS = {"mobs.png"}                  # CavEX's two-colour placeholder grid
OWN_FILES = {"skin_parts.png"}
SKIP = re.compile(r"^(bg/panorama_\d\.png)$")  # made in game with the panorama function

STOP = {"block", "side", "top", "bottom", "front", "back", "on", "off", "item", "tile", "default", "mcl",
        "the", "of", "and", "a", "cast", "inner", "outer", "texture", "png", "particle", "s", "end"}
SYNONYMS = {
    "wood": ["oak", "planks", "wooden"], "wooden": ["wood", "oak"], "gold": ["golden"], "golden": ["gold"],
    "cloth": ["wool", "leather"], "stonebrick": ["stone", "bricks"], "lightgem": ["glowstone"],
    "reeds": ["sugar", "cane", "papyrus"], "sulphur": ["gunpowder"], "workbench": ["crafting", "table"],
    "brick": ["bricks"], "bricks": ["brick"], "leaves": ["leaf"], "redstone": ["mesecons", "redstone"],
    "web": ["cobweb"], "cobwebs": ["cobweb"], "lapis": ["lapis"], "spawner": ["spawner"],
    "pumpkin": ["pumpkin"], "jack": ["lantern"], "rail": ["rails", "rail"], "seeds": ["seeds"],
    "chainmail": ["chain"], "chain": ["chainmail"], "pickaxe": ["pick"], "shovel": ["shovel"],
}


def tokens(name):
    out = set()
    for t in re.split(r"[^a-z0-9]+", name.lower()):
        if t and t not in STOP and not t.isdigit():
            out.add(t)
            out.update(SYNONYMS.get(t, []))
    return out


def tokens_plain(name):
    return {t for t in re.split(r"[^a-z0-9]+", name.lower()) if t and t not in STOP and not t.isdigit()}


def is_placeholder(tile):
    """A flat stand-in (one colour for nearly every visible pixel), not artwork."""
    vis = tile.reshape(-1, 4)
    vis = vis[vis[:, 3] > 0]
    if len(vis) < 0.5 * TILE * TILE:                # outlines and thin lines are drawings
        return False
    _, counts = np.unique(vis, axis=0, return_counts=True)
    return counts.max() >= 0.85 * len(vis)


def rgba(img):
    return np.asarray(img.convert("RGBA"), dtype=np.float32)


def distance(a, b):
    """Mean difference of two equally sized RGBA arrays, on pixels and on 2x2 blocks."""
    def prep(x):
        out = x.copy()
        out[..., :3] *= x[..., 3:4] / 255.0
        return out
    pa, pb = prep(a), prep(b)
    d1 = np.abs(pa - pb).mean() + np.abs(pa.reshape(-1, 4).mean(0) - pb.reshape(-1, 4).mean(0)).mean()
    h, w = (a.shape[0] // 2) * 2, (a.shape[1] // 2) * 2
    if h and w:
        qa = pa[:h, :w].reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
        qb = pb[:h, :w].reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
        return (d1 + np.abs(qa - qb).mean()) / 2
    return d1


def copied(target, cand):
    """True when the candidate reproduces the target (a copy of the original)."""
    mask = target[..., 3] > 0
    if not mask.any():
        return False
    same = np.all(target == cand, axis=-1) & mask
    return same.sum() / mask.sum() >= COPY_LIMIT


def variants(img, size):
    """Ways to fit a candidate image onto the target size."""
    w, h = img.size
    tw, th = size
    out = []
    if (w, h) == (tw, th):
        return [("", img)]
    if w >= tw and h >= th:
        out.append(("crop", img.crop((0, 0, tw, th))))
    if w * th == h * tw:
        out.append(("scaled", img.resize((tw, th), Image.NEAREST)))
    if w == tw and h % w == 0 and h > th:          # animation strip: first frame
        out.append(("first frame", img.crop((0, 0, tw, th))))
    if w < tw and h < th and tw % w == 0 and th % h == 0 and tw // w == th // h:
        out.append(("scaled", img.resize((tw, th), Image.NEAREST)))
    if w < tw or h < th:
        pad = Image.new("RGBA", size)
        pad.paste(img.crop((0, 0, min(w, tw), min(h, th))), (0, 0))
        out.append(("placed top left", pad))
    return out


class Picker:
    def __init__(self):
        self.rejected = []

    def best(self, target, candidates, label, keep_empty=False):
        """candidates: (source, path, note, image). Returns the closest one, or None.

        keep_empty: also None when leaving the spot empty is closer than every candidate.
        """
        t = rgba(target)
        best = (distance(t, np.zeros_like(t)) if keep_empty else float("inf"), None)
        for src, path, note, img in candidates:
            c = rgba(img)
            if copied(t, c):
                self.rejected.append("%s: %s %s" % (label, src, path))
                continue
            d = distance(t, c)
            if d < best[0]:
                best = (d, (src, path, note, img, d))
        return best[1]


def draw_window_frame(img):
    """Draw the window frame gutil_window() reads from gui_2.png.

    gutil_window() takes four corners, (0,82) 13x36, (95,82) 15x36, (0,182) 13x14 and
    (95,182) 15x14, and stretches four 1 pixel slices: left x 0-11 at y 137, right
    x 96-109 at y 138, top y 82-116 at x 36, bottom y 183-195 at x 42. The frame is drawn
    as one box (0,82)-(110,196) around a hole (12,117)-(96,183), so every piece fits.
    """
    px = img.load()
    x0, y0, x1, y1 = 0, 82, 110, 196          # exclusive end
    hx0, hy0, hx1, hy1 = 12, 117, 96, 183     # hole, exclusive end
    black, light, white, fill, shade, dark = ((0, 0, 0, 255), (232, 232, 232, 255), (255, 255, 255, 255),
                                              (198, 198, 198, 255), (139, 139, 139, 255), (55, 55, 55, 255))
    for y in range(y0, y1):
        for x in range(x0, x1):
            if hx0 <= x < hx1 and hy0 <= y < hy1:
                continue
            ox = min(x - x0, x1 - 1 - x)
            oy = min(y - y0, y1 - 1 - y)
            if (ox == 0 and oy <= 1) or (oy == 0 and ox <= 1):
                continue                       # rounded outer corner
            near_end = x1 - 1 - x <= 2 or y1 - 1 - y <= 2
            if ox == 0 or oy == 0 or (ox == 1 and oy == 1):
                c = black
            elif (x - x0 <= 2 or y - y0 <= 2) and not near_end:
                c = white
            elif near_end:
                c = shade
            else:
                c = fill
            # inset ring around the hole: dark top/left, white bottom/right
            if (x == hx0 - 1 and hy0 - 1 <= y <= hy1) or (y == hy0 - 1 and hx0 - 1 <= x <= hx1):
                c = dark
            elif (x == hx1 and hy0 - 1 <= y <= hy1) or (y == hy1 and hx0 - 1 <= x <= hx1):
                c = white
            px[x, y] = c
    # controller screen: four number boxes at (36,117) and the selected mark at (38,129)
    for i in range(4):
        bx = 37 + i * 11
        for k in range(12):
            for (x, y) in ((bx + k, 118), (bx + k, 129), (bx, 118 + k), (bx + 11, 118 + k)):
                px[x, y] = white
    for y in range(129, 137):
        for x in range(38, 46):
            px[x, y] = white


def build_creative(brycen):
    """gui/inventory_creative.png as screen_inventory_creative.c reads it, from Brycen's pack.

    Every part is Minecraft 1.20's creative texture at its own size (1x): inventory tab at
    (0,0), items tab at (0,136), search tab at (195,136), each 195x136; tab buttons 26x32
    from x 195 (left, middle, right; unselected 78 further right), bottom row at y 0, top
    row at y 32; scroll bar at (195,64), disabled at (207,64). The image is 392x280 so both
    sides divide by 4 (Wii texture tiles).
    """
    gui = os.path.join(brycen, "assets/minecraft/textures/gui")
    ci = os.path.join(gui, "container/creative_inventory")
    sp = os.path.join(gui, "sprites/container/creative_inventory")
    img = Image.new("RGBA", (392, 280))
    parts = []

    def put(path, box, at):
        src = Image.open(path).convert("RGBA")
        if box:
            src = src.crop(box)
        img.paste(src, at)
        parts.append((os.path.relpath(path, brycen), at))

    put(os.path.join(ci, "tab_inventory.png"), (0, 0, 195, 136), (0, 0))
    put(os.path.join(ci, "tab_items.png"), (0, 0, 195, 136), (0, 136))
    put(os.path.join(ci, "tab_item_search.png"), (0, 0, 195, 136), (195, 136))
    for row, kind in ((0, "bottom"), (1, "top")):
        for i, n in enumerate((1, 2, 7)):
            put(os.path.join(sp, "tab_%s_selected_%d.png" % (kind, n)), None, (195 + 26 * i, 32 * row))
            put(os.path.join(sp, "tab_%s_unselected_%d.png" % (kind, n)), None, (195 + 78 + 26 * i, 32 * row))
    put(os.path.join(sp, "scroller.png"), None, (195, 64))
    put(os.path.join(sp, "scroller_disabled.png"), None, (207, 64))
    return img, parts


def brycen_windows(brycen):
    """Container windows built from Brycen's Modern GUI (maintainer's choice), laid out for
    the slot positions CavEX's screens use. Returns {CavEX path: (image, note)}."""
    c = os.path.join(brycen, "assets/minecraft/textures/gui/container")
    load = lambda f: Image.open(os.path.join(c, f)).convert("RGBA")
    out = {}
    panel = load("generic_54.png").getpixel((5, 5))

    # inventory: Minecraft 1.20 puts the 2x2 grid at (98,18) and the result at (154,28),
    # CavEX (Beta) at (88,26) and (144,36): move that block by (-10, +8); drop the off hand slot
    inv = load("inventory.png")
    block = inv.crop((96, 16, 173, 55))
    draw = Image.new("RGBA", (173 - 96, 55 - 16), panel)
    inv.paste(draw, (96, 16))
    inv.paste(Image.new("RGBA", (20, 20), panel), (76, 60))
    inv.paste(block, (86, 24))
    out["gui/inventory.png"] = (inv, "container/inventory.png, crafting grid moved to Beta's place, "
                                     "off hand slot removed")

    out["gui/crafting.png"] = (load("crafting_table.png"), "container/crafting_table.png")
    out["gui/brewing_stand.png"] = (load("brewing_stand.png"),
                                    "container/brewing_stand.png, 256x256 at 1x as screen_brewing_stand.c reads it")

    # chest (3 rows, 176x167): the top of the 6 row chest down to row 3, then its inventory part
    g = load("generic_54.png")
    chest = Image.new("RGBA", (256, 256))
    chest.paste(g.crop((0, 0, 176, 71)), (0, 0))
    chest.paste(g.crop((0, 126, 176, 222)), (0, 71))
    out["gui/chest.png"] = (chest, "container/generic_54.png, top 3 rows + inventory part")

    # iron chest (screen_iron_chest.c): a 256x166 panel from the chest's border, slots where
    # the screen puts them (item position minus 1 px for the slot frame)
    w, h = 256, 166
    ic = Image.new("RGBA", (256, 256))
    body = Image.new("RGBA", (w, h), panel)
    e = 4
    src = g.crop((0, 0, 176, 222))
    sw, sh = src.size
    body.paste(src.crop((0, 0, e, e)), (0, 0))
    body.paste(src.crop((sw - e, 0, sw, e)), (w - e, 0))
    body.paste(src.crop((0, sh - e, e, sh)), (0, h - e))
    body.paste(src.crop((sw - e, sh - e, sw, sh)), (w - e, h - e))
    body.paste(src.crop((e, 0, e + 1, e)).resize((w - 2 * e, e)), (e, 0))
    body.paste(src.crop((e, sh - e, e + 1, sh)).resize((w - 2 * e, e)), (e, h - e))
    body.paste(src.crop((0, e + 1, e, e + 2)).resize((e, h - 2 * e)), (0, e))
    body.paste(src.crop((sw - e, e + 1, sw, e + 2)).resize((e, h - 2 * e)), (w - e, e))
    slot = g.crop((8, 17, 24, 35))
    spots = [(8 + (k % 9) * 18, 16 + (k // 9) * 18) for k in range(27)]
    spots += [(170 + (k % 4) * 18, 16 + (k // 4) * 18) for k in range(12)]
    spots += [(8 + (k % 9) * 18, 84 + (k // 9) * 18) for k in range(27)]
    spots += [(178 + (k % 4) * 18, 84 + (k // 4) * 18) for k in range(12)]
    spots += [(8 + k * 18, 142) for k in range(9)] + [(195 + k * 18, 142) for k in range(3)]
    for x, y in spots:
        body.paste(slot, (x, y - 1))
    ic.paste(body, (0, 0))
    out["gui/double_chest.png"] = (ic, "built from container/generic_54.png: its border and slot, "
                                       "at screen_iron_chest.c's slot positions")
    return out


def load_lp_map(lp, name):
    src = open(os.path.join(lp, "make_pack.py"), encoding="utf-8").read()
    start = re.search(name + r"\s*=\s*\{", src).end() - 1
    depth = 0
    for end in range(start, len(src)):
        depth += src[end] == "{"
        depth -= src[end] == "}"
        if depth == 0:
            return ast.literal_eval(re.sub(r"#[^\n]*", "", src[start:end + 1]))


def positions(value):
    if value and isinstance(value[0], (list, tuple)):
        return [tuple(p) for p in value]
    return [tuple(value)]


def cavex_tile_names(repo):
    terrain, items = {}, {}
    atlas = open(os.path.join(repo, "source/graphics/texture_atlas.c")).read()
    for n, x, y in re.findall(r"tex_atlas_reg\(atlas,\s*TEXAT_(\w+),\s*(\d+),\s*(\d+)\)", atlas):
        terrain.setdefault((int(x), int(y)), set()).add(n.lower())
    for f in glob.glob(os.path.join(repo, "source/item/**/*.[ch]"), recursive=True):
        s = open(f).read()
        for m in re.finditer(r'\.name\s*=\s*"([^"]+)".*?\.texture_x\s*=\s*(\d+),\s*\.texture_y\s*=\s*(\d+)', s, re.S):
            items.setdefault((int(m.group(2)), int(m.group(3))), set()).add(m.group(1))
    return terrain, items


def tile_pool(dirs):
    """All square-tile images of the free packs: (source, rel path, tokens, 16x16 image)."""
    pool = []
    for src, root in dirs:
        for p in glob.glob(os.path.join(root, "**", "*.png"), recursive=True):
            try:
                img = Image.open(p)
                w, h = img.size
            except OSError:
                continue
            if w != TILE or h % TILE:
                continue
            img = img.convert("RGBA").crop((0, 0, TILE, TILE))
            rel = os.path.relpath(p, root)
            pool.append((src, rel, tokens(os.path.splitext(os.path.basename(p))[0]), img))
    return pool


def fill_atlas(name, target, current, names, sheets, pool, picker, credits):
    """Fill every empty tile of `current` whose target tile is not empty."""
    tgt = rgba(target)
    cur = rgba(current)
    for ty in range(target.size[1] // TILE):
        for tx in range(target.size[0] // TILE):
            box = (tx * TILE, ty * TILE, (tx + 1) * TILE, (ty + 1) * TILE)
            if cur[box[1]:box[3], box[0]:box[2], 3].any():
                continue
            if not tgt[box[1]:box[3], box[0]:box[2], 3].any():
                continue
            label = "%s (%d, %d)" % (name, tx, ty)
            if name == "terrain.png" and (tx, ty) in EA_TILES and sheets:
                current.paste(sheets[0][1].crop(box), box[:2])
                credits.append((name, "tile (%d, %d) %s" % (tx, ty, ", ".join(sorted(names.get((tx, ty), ())))),
                                "Earth & Ash", "same tile (chosen by hand)", None))
                continue
            if name == "terrain.png" and (tx, ty) == TRIPWIRE_CROSS[0]:
                continue                               # built from (5, 13) below
            if name == "terrain.png" and (tx, ty) in DUST_TILES and sheets:
                cross = rgba(sheets[0][1].crop((4 * TILE, 10 * TILE, 5 * TILE, 11 * TILE)))
                want_t = tgt[box[1]:box[3], box[0]:box[2], 3] > 0
                keep = np.zeros((TILE, TILE), bool)
                keep[5:11, 5:11] = True
                arms = {"left": (slice(4, 12), slice(0, 5)), "right": (slice(4, 12), slice(11, 16)),
                        "up": (slice(0, 5), slice(4, 12)), "down": (slice(11, 16), slice(4, 12))}
                for sl in arms.values():
                    if want_t[sl].sum() >= 4:
                        keep[sl] = True
                cross[~keep] = 0
                current.paste(Image.fromarray(cross.astype(np.uint8), "RGBA"), box[:2])
                credits.append((name, "tile (%d, %d) redstone dust" % (tx, ty), "Earth & Ash",
                                "terrain.png tile (4, 10), arms cut to the tile's shape", None))
                continue
            if ((name, tx, ty) not in HINTS and is_placeholder(tgt[box[1]:box[3], box[0]:box[2]])) \
                    or (name, tx, ty) in CAVEX_LABELS:
                current.paste(target.crop(box), box[:2])
                credits.append((name, "tile (%d, %d)" % (tx, ty), "CavEX", "placeholder (flat colours, no artwork)", None))
                continue
            cands = []
            for src, sheet in sheets:
                tile = sheet.crop(box)
                if rgba(tile)[..., 3].any():
                    cands.append((src, "same tile", "", tile))
            want = set()
            for n in names.get((tx, ty), ()):
                want |= tokens(n)
            hint = HINTS.get((name, tx, ty))
            if hint:
                want = {"hint"}
                for src, rel, _, img in pool:
                    if not re.search(hint, os.path.basename(rel)):
                        continue
                    cands.append((src, rel, "", img))
                    if (name, tx, ty) in ROTATE:
                        for k in (1, 2, 3):
                            cands.append((src, rel, "turned %d deg" % (90 * k), img.rotate(90 * k)))
                        cands.append((src, rel, "mirrored", img.transpose(Image.FLIP_LEFT_RIGHT)))
                        cands.append((src, rel, "flipped", img.transpose(Image.FLIP_TOP_BOTTOM)))
            else:
                strict = [(src, rel, "", img) for src, rel, toks, img in pool
                          if any(all(toks & ({t} | set(SYNONYMS.get(t, []))) for t in tokens_plain(n))
                                 for n in names.get((tx, ty), ()) if tokens_plain(n))]
                if strict:
                    cands += strict
                else:
                    cands += [(src, rel, "", img) for src, rel, toks, img in pool if not want or toks & want]
            # without a name only the look decides: then empty must lose to the candidate
            got = picker.best(target.crop(box), cands, label, keep_empty=not want)
            if got:
                current.paste(got[3], box[:2])
                credits.append((name, "tile (%d, %d) %s" % (tx, ty, ", ".join(sorted(names.get((tx, ty), ())))),
                                got[0], got[1] + (" (" + got[2] + ")" if got[2] else ""), got[4]))
    if name == "terrain.png":
        (cx, cy), (sx, sy) = TRIPWIRE_CROSS
        t = rgba(current.crop((sx * TILE, sy * TILE, (sx + 1) * TILE, (sy + 1) * TILE)))
        cross = t.copy()
        mirror = t[:, ::-1]
        cross[mirror[..., 3] > 0] = mirror[mirror[..., 3] > 0]
        current.paste(Image.fromarray(cross.astype(np.uint8), "RGBA"), (cx * TILE, cy * TILE))
        credits.append((name, "tile (%d, %d) tripwire_cross" % (cx, cy), "mixed",
                        "tile (%d, %d) with its right arm mirrored to the left" % (sx, sy), None))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--reference", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--repo", default=".")
    ap.add_argument("--libreprog", required=True)
    ap.add_argument("--earth-ash", required=True, help="CavEX ReCrafted assets folder")
    ap.add_argument("--ppce", required=True, help="PixelPerfectionCE checkout")
    ap.add_argument("--voxelibre")
    ap.add_argument("--pp-minetest")
    ap.add_argument("--oga")
    ap.add_argument("--brycen", required=True, help="Brycen's Modern GUI resource pack folder")
    ap.add_argument("--fcavex", required=True, help="folder holding fCavEX's particles.png")
    ap.add_argument("--cavex-original", required=True, help="assets folder of the original CavEX (xtreme8000)")
    a = ap.parse_args()

    ea = a.earth_ash
    ppce = os.path.join(a.ppce, "assets/minecraft/textures")
    roots = {"Earth & Ash": ea, "CaveWii": ea, "CaveWii GPL": ea, "Pixel Perfection CE": ppce}
    roots["Brycen's Modern GUI"] = os.path.join(a.brycen, "assets/minecraft/textures")
    for _src in ("CavEX (xtreme8000) font", "CavEX (xtreme8000) WiiBrew", "Homebrew Channel", "Isabella II"):
        roots[_src] = a.cavex_original
    lp_tex = os.path.join(a.libreprog, "textures")

    def open_src(src, rel):
        rel, _, frac = rel.partition("#")
        p = os.path.normpath(os.path.join(roots[src], rel))
        if not os.path.exists(p):
            return None
        img = Image.open(p).convert("RGBA")
        if frac:                                    # part of a sheet, as fractions of its size
            x0, y0, x1, y1 = (float(v) for v in frac.split(","))
            w, h = img.size
            img = img.crop((int(x0 * w), int(y0 * h), int(x1 * w), int(y1 * h)))
        return img

    pool_dirs = [("Pixel Perfection CE", os.path.join(ppce, "block")), ("Pixel Perfection CE", os.path.join(ppce, "item"))]
    if a.voxelibre:
        pool_dirs.append(("VoxeLibre", a.voxelibre))
    if a.pp_minetest:
        pool_dirs.append(("Pixel Perfection (Minetest)", a.pp_minetest))
    if a.oga:
        pool_dirs.append(("OpenGameArt", a.oga))
    pool = tile_pool(pool_dirs)
    print("tile candidates:", len(pool))

    terrain_names, item_names = cavex_tile_names(a.repo)
    for value_map, names in ((load_lp_map(a.libreprog, "terrainMap"), terrain_names),
                             (load_lp_map(a.libreprog, "itemMap"), item_names)):
        for n, v in value_map.items():
            for p in positions(v):
                names.setdefault(p, set()).add(n)

    images = []
    for root, _, files in os.walk(a.reference):
        rel_root = os.path.relpath(root, a.reference)
        if rel_root.split(os.sep)[0] in ("textures", "rest", "sound"):
            continue
        images += [os.path.normpath(os.path.join(rel_root, f)) for f in files if f.endswith(".png")]
    images.sort()

    brycen_built = brycen_windows(a.brycen)
    picker = Picker()
    files, credits = {}, []
    # the output folder is only written into, never cleared: an assets folder also
    # holds sounds and other files this tool does not make
    for rel in images:
        target = Image.open(os.path.join(a.reference, rel)).convert("RGBA")
        dst = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if rel in OWN_FILES or rel in PLACEHOLDERS:
            shutil.copy(os.path.join(a.reference, rel), dst)
            files[rel] = ("CavEX", "own file" if rel in OWN_FILES else "placeholder pattern, no artwork")
            continue
        if SKIP.match(rel):
            if os.path.exists(dst):
                files[rel] = ("CavEX", "captured in CavEX with the panorama function (GPL-3.0-or-later)")
            else:
                Image.new("RGBA", target.size).save(dst)
                files[rel] = (None, "EMPTY on purpose (made in game with the panorama function)")
            continue

        if rel in ("terrain.png", "items.png"):
            lp_map = load_lp_map(a.libreprog, "terrainMap" if rel == "terrain.png" else "itemMap")
            folder = os.path.join(lp_tex, "terrain" if rel == "terrain.png" else "gui/items")
            img = Image.new("RGBA", target.size)
            for n, v in sorted(lp_map.items()):
                p = os.path.join(folder, n + ".png")
                if os.path.exists(p):
                    tile = Image.open(p).convert("RGBA")
                    if tile.size == (TILE, TILE):
                        for x, y in positions(v):
                            img.paste(tile, (x * TILE, y * TILE))
                            credits.append((rel, "tile (%d, %d) %s" % (x, y, n), "LibreProg",
                                            os.path.relpath(p, a.libreprog), None))
            sheet = open_src("Earth & Ash", "terrain.png" if rel == "terrain.png" else "gui/items.png")
            fill_atlas(rel, target, img, terrain_names if rel == "terrain.png" else item_names,
                       [("Earth & Ash", sheet)] if sheet else [], pool, picker, credits)
            img.save(dst)
            files[rel] = ("mixed", "per tile, see below")
            continue

        if rel == "gui_2.png":
            img = Image.new("RGBA", target.size)
            for src, box, at in LP_GUI2:
                img.paste(Image.open(os.path.join(lp_tex, src)).convert("RGBA").crop(box), at)
                credits.append((rel, "region %s -> %s" % (box, at), "LibreProg", "textures/" + src, None))
            # hunger bar (screen_ingame.c): background 10x10 at (34,219); the full icon is drawn
            # 1 px right of it from (17,219), the half icon 2 px right and 1 px down from (26,220)
            for sprite, box, at in (("food_empty", (0, 0, 9, 9), (34, 219)), ("food_full", (1, 0, 9, 9), (17, 219)),
                                    ("food_half", (2, 1, 9, 9), (26, 220))):
                p = "gui/sprites/hud/%s.png" % sprite
                img.paste(open_src("Brycen's Modern GUI", p).crop(box), at)
                credits.append((rel, "hunger icon at %s" % (at,), "Brycen's Modern GUI", p, None))
            draw_window_frame(img)
            credits.append((rel, "window frame (0, 82)-(110, 196) and the controller number boxes", "CavEX",
                            "drawn by tools/build_free_assets.py", None))
            sheets = [(s, p, open_src(s, p)) for s, p in GUI2_SHEETS]
            tgt, cur = rgba(target), rgba(img)
            B = 8
            for by in range(0, target.size[1], B):
                for bx in range(0, target.size[0], B):
                    box = (bx, by, bx + B, by + B)
                    if cur[by:by + B, bx:bx + B, 3].any() or not tgt[by:by + B, bx:bx + B, 3].any():
                        continue
                    cands = [(s, p, "", sh.crop(box)) for s, p, sh in sheets if sh is not None and sh.size == target.size]
                    got = picker.best(target.crop(box), cands, "gui_2.png block %s" % (box,), keep_empty=True)
                    if got:
                        img.paste(got[3], box[:2])
                        credits.append((rel, "8x8 block at (%d, %d)" % (bx, by), got[0], got[1], got[4]))
            img.save(dst)
            files[rel] = ("mixed", "per region, see below")
            continue

        if rel in brycen_built:
            img, note = brycen_built[rel]
            img.save(dst)
            files[rel] = ("Brycen's Modern GUI", note + " (maintainer's choice)")
            continue

        if rel == "gui/inventory_creative.png":
            img, parts = build_creative(a.brycen)
            img.save(dst)
            files[rel] = ("Brycen's Modern GUI", "built from its creative inventory textures at 1x, 392x280 (see below)")
            for path, at in parts:
                credits.append((rel, "at %s" % (at,), "Brycen's Modern GUI", path, None))
            continue

        if rel in FIXED_FILES:
            src, p = FIXED_FILES[rel]
            img = open_src(src, p)
            if img.size != target.size:
                raise SystemExit("size mismatch: " + rel)
            img.save(dst)
            files[rel] = (src, p + " (fixed choice)")
            continue

        if rel == "particles.png":
            img = Image.open(os.path.join(lp_tex, "particles.png")).convert("RGBA")
            files[rel] = ("mixed", "per tile, see below")
            credits.append((rel, "base", "LibreProg", "textures/particles.png", None))
            fc = Image.open(os.path.join(a.fcavex, "particles.png")).convert("RGBA")
            cur, tgt = rgba(img), rgba(target)
            P = 8
            for ty in range(BOOK_TOP // P):
                for tx in range(target.size[0] // P):
                    sl = (slice(ty * P, ty * P + P), slice(tx * P, tx * P + P))
                    if cur[sl][..., 3].any() or not tgt[sl][..., 3].any():
                        continue
                    img.paste(fc.crop((tx * P, ty * P, tx * P + P, ty * P + P)), (tx * P, ty * P))
                    credits.append((rel, "8x8 tile (%d, %d)" % (tx, ty), "Isabella II (fCavEX)",
                                    "assets/particles.png", None))
            book = open_src("Pixel Perfection CE", "entity/enchanting_table_book.png")
            for box, at in BOOK_PARTS:
                part = book.crop(box)
                img.paste(part.resize((part.width * 2, part.height * 2), Image.NEAREST), at)
                credits.append((rel, "enchanting book %s at %s, 2x" % (box, at), "Pixel Perfection CE",
                                "entity/enchanting_table_book.png", None))
            img.save(dst)
            continue

        if rel in LP_FILES:
            src = Image.open(os.path.join(lp_tex, LP_FILES[rel])).convert("RGBA")
            src.save(dst)
            files[rel] = ("LibreProg", "textures/" + LP_FILES[rel])
            continue

        cands = []
        for src, p in FILE_CANDIDATES.get(rel, []):
            img = open_src(src, p)
            if img is None:
                continue
            for note, v in variants(img, target.size):
                cands.append((src, p, note, v))
        got = picker.best(target, cands, rel)
        if got:
            got[3].save(dst)
            files[rel] = (got[0], "%s%s (difference %.1f)" % (got[1], ", " + got[2] if got[2] else "", got[4]))
        else:
            Image.new("RGBA", target.size).save(dst)
            files[rel] = (None, "EMPTY (no free candidate looks closer than nothing)")

    for f in ("fragment.shader", "vertex.shader"):
        shutil.copy(os.path.join(a.reference, f), os.path.join(a.out, f))
        files[f] = ("CavEX", "own file")

    used = {s for s, _ in files.values() if s in LICENSES} | {c[2] for c in credits}
    os.makedirs(os.path.join(a.out, "licenses"), exist_ok=True)
    shutil.copy(os.path.join(a.libreprog, "LICENSE"), os.path.join(a.out, "licenses", "LibreProg-BSD-3-Clause.txt"))
    shutil.copy(os.path.join(ea, "CC0-1.0.txt"), os.path.join(a.out, "licenses", "CC0-1.0.txt"))
    shutil.copy(os.path.join(a.ppce, "LICENSE.md"), os.path.join(a.out, "licenses", "CC-BY-SA-4.0.md"))

    L = ["# Texture sources", "",
         "Generated by tools/build_free_assets.py. Every image, atlas tile and region names its source.",
         "Where a CC BY-SA 4.0 part is used, the file containing it is shared under CC BY-SA 4.0 as well.", "",
         "## Licences", ""]
    L += ["- **%s**: %s" % (s, LICENSES[s]) for s in sorted(used) if s in LICENSES]
    L += ["", "## Files", "", "| File | Source | Detail |", "|---|---|---|"]
    L += ["| `%s` | %s | %s |" % (k, v[0] or "-", v[1]) for k, v in sorted(files.items())]
    by_file = {}
    for c in credits:
        by_file.setdefault(c[0], []).append(c)
    for f, cs in sorted(by_file.items()):
        L += ["", "## `%s`" % f, ""]
        for _, what, src, path, d in cs:
            L.append("- %s: %s `%s`%s" % (what, src, path, "" if d is None else " (difference %.1f)" % d))
    if picker.rejected:
        L += ["", "## Rejected as copies of the original", ""] + ["- " + r for r in picker.rejected]
    open(os.path.join(a.out, "TEXTURE_SOURCES.md"), "w", encoding="utf-8").write("\n".join(L) + "\n")

    empty = [k for k, v in files.items() if v[0] is None]
    print("files:", len(files), "| empty:", len(empty), empty)
    count = {}
    for c in credits:
        count[(c[0], c[2])] = count.get((c[0], c[2]), 0) + 1
    for k, n in sorted(count.items()):
        print("  %s from %s: %d" % (k[0], k[1], n))
    print("rejected as copies:", len(picker.rejected))


if __name__ == "__main__":
    sys.exit(main())
