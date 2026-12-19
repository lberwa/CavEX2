#!/usr/bin/env python3
# Copyright (c) 2026 lberwa
#
# This file is part of CavEX. CavEX is free software under the GNU General
# Public License version 3 or later; see the LICENSE file.
"""Generates the template parts of the skin builder (assets/skin_parts.png).

Every part is a 64x32 RGBA image in the classic skin layout (the layout of
assets/mob/char.png). Pure grey pixels (R == G == B) of a colourable
category are tinted with the chosen palette colour by the game, so grey
values only give the shading. Pixels that must keep their colour (eye
whites, soles, ...) are written slightly off-grey.

All parts are stacked in one 64 pixel wide file, one category after the
other in the order of enum skin_cat (skin, face, eyes, hair, top, trousers,
shoes, beard, glasses); a fully transparent 64x32 slot ends each category.
"None" (hair, beard, glasses) is not stored.

Usage: python3 gen_skin_parts.py <output file>
All art is original and drawn here pixel by pixel.
"""

import sys

from PIL import Image

W, H = 64, 32

# box faces: (x, y, width, height) in the skin layout
HEAD = {"top": (8, 0, 8, 8), "bottom": (16, 0, 8, 8), "right": (0, 8, 8, 8),
        "front": (8, 8, 8, 8), "left": (16, 8, 8, 8), "back": (24, 8, 8, 8)}
HAT = {k: (x + 32, y, w, h) for k, (x, y, w, h) in HEAD.items()}
LEG = {"top": (4, 16, 4, 4), "bottom": (8, 16, 4, 4), "right": (0, 20, 4, 12),
       "front": (4, 20, 4, 12), "left": (8, 20, 4, 12), "back": (12, 20, 4, 12)}
BODY = {"top": (20, 16, 8, 4), "bottom": (28, 16, 8, 4),
        "right": (16, 20, 4, 12), "front": (20, 20, 8, 12),
        "left": (28, 20, 4, 12), "back": (32, 20, 8, 12)}
ARM = {"top": (44, 16, 4, 4), "bottom": (48, 16, 4, 4),
       "right": (40, 20, 4, 12), "front": (44, 20, 4, 12),
       "left": (48, 20, 4, 12), "back": (52, 20, 4, 12)}
SIDES = ("right", "front", "left", "back")

# shading per face (grey value of the base colour)
SHADE = {"top": 255, "front": 236, "right": 222, "left": 222, "back": 210,
         "bottom": 190}

WHITE = (255, 255, 254, 255)  # off-grey: not tinted
BLACK = (24, 22, 26, 255)
DARK = (58, 56, 62, 255)


def grey(v, a=255):
    return (v, v, v, a)


class Part:
    def __init__(self):
        self.img = Image.new("RGBA", (W, H), (0, 0, 0, 0))

    def px(self, x, y, c):
        if 0 <= x < W and 0 <= y < H:
            self.img.putpixel((x, y), c)

    def rect(self, x, y, w, h, c):
        for j in range(h):
            for i in range(w):
                self.px(x + i, y + j, c)

    def face(self, box, name, c=None, rows=None, shade=0):
        """Fills one face; rows=(first, last) limits it to some rows."""
        x, y, w, h = box[name]
        r0, r1 = rows if rows else (0, h - 1)
        col = c or grey(max(0, SHADE[name] - shade))
        for j in range(max(0, r0), min(h - 1, r1) + 1):
            for i in range(w):
                self.px(x + i, y + j, col)

    def sides(self, box, rows=None, shade=0, c=None):
        for s in SIDES:
            self.face(box, s, c, rows, shade)

    def save(self, path):
        self.img.save(path)


def front_px(box, fx, fy):
    x, y, _, _ = box["front"]
    return x + fx, y + fy


# ---------------------------------------------------------------- skin
def skin_base():
    p = Part()
    for box in (HEAD, LEG, BODY, ARM):
        for name in box:
            p.face(box, name)
    # a little nose shadow and cheeks give the face some shape
    p.px(*front_px(HEAD, 3, 5), grey(214))
    p.px(*front_px(HEAD, 4, 5), grey(214))
    # knuckles and knees
    p.face(ARM, "bottom", shade=12)
    return [p]


# ---------------------------------------------------------------- face
MOUTH = (150, 70, 70, 255)
BROW = (70, 48, 34, 255)


def faces():
    out = []
    # 0: friendly
    p = Part()
    for fx in (1, 2, 5, 6):
        p.px(*front_px(HEAD, fx, 3), BROW)
    for fx in (3, 4):
        p.px(*front_px(HEAD, fx, 6), MOUTH)
    p.px(*front_px(HEAD, 2, 6), (120, 60, 60, 255))
    p.px(*front_px(HEAD, 5, 6), (120, 60, 60, 255))
    out.append(p)
    # 1: big smile
    p = Part()
    for fx in (1, 2, 5, 6):
        p.px(*front_px(HEAD, fx, 3), BROW)
    for fx in (2, 3, 4, 5):
        p.px(*front_px(HEAD, fx, 6), WHITE)
    p.px(*front_px(HEAD, 1, 5), MOUTH)
    p.px(*front_px(HEAD, 6, 5), MOUTH)
    for fx in (2, 3, 4, 5):
        p.px(*front_px(HEAD, fx, 7), MOUTH)
    out.append(p)
    # 2: serious
    p = Part()
    for fx in (1, 2, 3, 4, 5, 6):
        if fx not in (3, 4):
            p.px(*front_px(HEAD, fx, 3), BROW)
    p.px(*front_px(HEAD, 3, 3), BROW)
    for fx in (2, 3, 4, 5):
        p.px(*front_px(HEAD, fx, 6), (110, 60, 58, 255))
    out.append(p)
    # 3: surprised
    p = Part()
    for fx in (1, 2, 5, 6):
        p.px(*front_px(HEAD, fx, 2), BROW)
    p.rect(*front_px(HEAD, 3, 6), 2, 2, (90, 30, 34, 255))
    out.append(p)
    return out


# ---------------------------------------------------------------- eyes
def eyes():
    out = []
    # 0: white + iris, looking straight
    p = Part()
    p.px(*front_px(HEAD, 1, 4), WHITE)
    p.px(*front_px(HEAD, 2, 4), grey(200))
    p.px(*front_px(HEAD, 5, 4), grey(200))
    p.px(*front_px(HEAD, 6, 4), WHITE)
    out.append(p)
    # 1: big eyes with a dark pupil
    p = Part()
    for fx, iris in ((1, False), (2, True), (5, True), (6, False)):
        p.px(*front_px(HEAD, fx, 4), grey(200) if iris else WHITE)
        p.px(*front_px(HEAD, fx, 5), BLACK if iris else WHITE)
    out.append(p)
    # 2: narrow, eyelashes
    p = Part()
    for fx in (1, 2, 5, 6):
        p.px(*front_px(HEAD, fx, 4), grey(200) if fx in (2, 5) else WHITE)
    p.px(*front_px(HEAD, 0, 3), BLACK)
    p.px(*front_px(HEAD, 7, 3), BLACK)
    out.append(p)
    return out


# ---------------------------------------------------------------- hair
def hair_top(p, shade=0):
    p.face(HEAD, "top", shade=shade)


def hairs():
    out = []
    # 1: short
    p = Part()
    hair_top(p)
    p.face(HEAD, "front", rows=(0, 0))
    p.face(HEAD, "right", rows=(0, 2))
    p.face(HEAD, "left", rows=(0, 2))
    p.face(HEAD, "back", rows=(0, 4))
    p.px(*front_px(HEAD, 0, 1), grey(236))
    p.px(*front_px(HEAD, 7, 1), grey(236))
    out.append(p)
    # 2: long (to the shoulders, over the hat layer)
    p = Part()
    hair_top(p)
    p.face(HEAD, "front", rows=(0, 1))
    for s in ("right", "left", "back"):
        p.face(HEAD, s)
    p.px(*front_px(HEAD, 0, 2), grey(236))
    p.px(*front_px(HEAD, 7, 2), grey(236))
    for s in ("right", "left", "back"):
        p.face(HAT, s, rows=(4, 7), shade=10)
    p.face(BODY, "back", rows=(0, 3))
    out.append(p)
    # 3: spiky (hat layer)
    p = Part()
    hair_top(p)
    p.face(HEAD, "front", rows=(0, 0))
    p.face(HEAD, "right", rows=(0, 1))
    p.face(HEAD, "left", rows=(0, 1))
    p.face(HEAD, "back", rows=(0, 3))
    x, y, _, _ = HAT["front"]
    for i in range(8):
        if i % 2 == 0:
            p.px(x + i, y, grey(236))
    x, y, w, h = HAT["top"]
    for j in range(h):
        for i in range(w):
            if (i + j) % 3 == 0:
                p.px(x + i, y + j, grey(255))
    out.append(p)
    # 4: bob with fringe
    p = Part()
    hair_top(p)
    p.face(HEAD, "front", rows=(0, 1))
    for s in ("right", "left"):
        p.face(HEAD, s, rows=(0, 6))
    p.face(HEAD, "back", rows=(0, 6))
    p.px(*front_px(HEAD, 0, 2), grey(236))
    p.px(*front_px(HEAD, 0, 3), grey(236))
    p.px(*front_px(HEAD, 7, 2), grey(236))
    p.px(*front_px(HEAD, 7, 3), grey(236))
    out.append(p)
    # 5: ponytail
    p = Part()
    hair_top(p)
    p.face(HEAD, "front", rows=(0, 0))
    p.face(HEAD, "right", rows=(0, 2))
    p.face(HEAD, "left", rows=(0, 2))
    p.face(HEAD, "back", rows=(0, 7))
    x, y, _, _ = HAT["back"]
    p.rect(x + 3, y + 3, 2, 5, grey(200))
    x, y, _, _ = BODY["back"]
    p.rect(x + 3, y, 2, 3, grey(200))
    p.px(*front_px(HEAD, 0, 1), grey(236))
    p.px(*front_px(HEAD, 7, 1), grey(236))
    out.append(p)
    # 6: buzz cut
    p = Part()
    hair_top(p, shade=30)
    p.face(HEAD, "right", rows=(0, 1), shade=30)
    p.face(HEAD, "left", rows=(0, 1), shade=30)
    p.face(HEAD, "back", rows=(0, 2), shade=30)
    out.append(p)
    return out


# ---------------------------------------------------------------- tops
def top_body(p):
    for name in BODY:
        p.face(BODY, name)


def tops():
    out = []
    # 0: t-shirt
    p = Part()
    top_body(p)
    p.face(ARM, "top")
    p.sides(ARM, rows=(0, 3))
    p.rect(*front_px(BODY, 2, 0), 4, 1, grey(200))  # collar
    out.append(p)
    # 1: long sleeves
    p = Part()
    top_body(p)
    p.face(ARM, "top")
    p.sides(ARM, rows=(0, 9))
    p.sides(ARM, rows=(9, 9), shade=40)  # cuffs
    out.append(p)
    # 2: tank top
    p = Part()
    top_body(p)
    p.face(BODY, "top", c=(0, 0, 0, 0))
    x, y, _, _ = BODY["top"]
    p.rect(x, y + 1, 8, 2, grey(255))
    p.rect(*front_px(BODY, 2, 0), 4, 2, (0, 0, 0, 0))  # neckline: skin
    out.append(p)
    # 3: hoodie
    p = Part()
    top_body(p)
    p.face(ARM, "top")
    p.sides(ARM, rows=(0, 9))
    p.sides(ARM, rows=(9, 9), shade=40)
    p.rect(*front_px(BODY, 1, 7), 6, 3, grey(205))  # front pocket
    p.px(*front_px(BODY, 3, 0), WHITE)  # strings
    p.px(*front_px(BODY, 3, 1), WHITE)
    p.px(*front_px(BODY, 4, 0), WHITE)
    p.px(*front_px(BODY, 4, 1), WHITE)
    x, y, _, _ = BODY["back"]
    p.rect(x + 1, y, 6, 3, grey(190))  # hood
    out.append(p)
    # 4: open jacket over a dark shirt
    p = Part()
    top_body(p)
    p.face(ARM, "top")
    p.sides(ARM, rows=(0, 9))
    p.rect(*front_px(BODY, 3, 0), 2, 12, DARK)
    p.px(*front_px(BODY, 2, 0), grey(190))  # lapels
    p.px(*front_px(BODY, 5, 0), grey(190))
    p.px(*front_px(BODY, 2, 1), grey(190))
    p.px(*front_px(BODY, 5, 1), grey(190))
    out.append(p)
    return out


# ---------------------------------------------------------------- trousers
def trousers():
    out = []
    # 0: long trousers with a belt
    p = Part()
    p.sides(LEG, rows=(0, 10))
    p.face(LEG, "top")
    p.sides(BODY, rows=(10, 11), shade=30)
    out.append(p)
    # 1: shorts
    p = Part()
    p.sides(LEG, rows=(0, 4))
    p.face(LEG, "top")
    p.sides(BODY, rows=(10, 11), shade=30)
    out.append(p)
    # 2: skirt
    p = Part()
    p.sides(LEG, rows=(0, 5))
    p.face(LEG, "top")
    p.sides(BODY, rows=(9, 11))
    p.sides(LEG, rows=(5, 5), shade=40)
    out.append(p)
    # 3: jeans with seams and pockets
    p = Part()
    p.sides(LEG, rows=(0, 10))
    p.face(LEG, "top")
    p.sides(BODY, rows=(10, 11), shade=30)
    x, y, _, _ = LEG["front"]
    for j in range(0, 11):
        p.px(x, y + j, grey(200))
    p.rect(*front_px(BODY, 1, 11), 2, 1, grey(180))
    p.rect(*front_px(BODY, 5, 11), 2, 1, grey(180))
    out.append(p)
    return out


# ---------------------------------------------------------------- shoes
SOLE = (235, 233, 226, 255)


def shoes():
    out = []
    # 0: sneakers
    p = Part()
    p.sides(LEG, rows=(10, 10))
    p.sides(LEG, rows=(11, 11), c=SOLE)
    p.face(LEG, "bottom", c=SOLE)
    out.append(p)
    # 1: boots
    p = Part()
    p.sides(LEG, rows=(7, 11), shade=20)
    p.sides(LEG, rows=(7, 7))
    p.face(LEG, "bottom", shade=40)
    out.append(p)
    # 2: low shoes
    p = Part()
    p.sides(LEG, rows=(11, 11))
    p.face(LEG, "bottom", shade=40)
    out.append(p)
    return out


# ---------------------------------------------------------------- beards
def beards():
    out = []
    # 1: stubble
    p = Part()
    for fx, fy in ((1, 6), (2, 7), (4, 7), (6, 6), (5, 7), (3, 7), (0, 6),
                   (7, 6)):
        p.px(*front_px(HEAD, fx, fy), grey(200))
    out.append(p)
    # 2: full beard
    p = Part()
    for fx in range(8):
        p.px(*front_px(HEAD, fx, 7), grey(236))
    for fx in (0, 1, 2, 5, 6, 7):
        p.px(*front_px(HEAD, fx, 6), grey(236))
    for fx in (0, 7):
        p.px(*front_px(HEAD, fx, 5), grey(236))
    p.rect(*front_px(HEAD, 2, 5), 4, 1, grey(236))
    p.face(HEAD, "bottom")
    out.append(p)
    # 3: moustache
    p = Part()
    p.rect(*front_px(HEAD, 2, 5), 4, 1, grey(236))
    p.px(*front_px(HEAD, 1, 6), grey(236))
    p.px(*front_px(HEAD, 6, 6), grey(236))
    out.append(p)
    return out


# ---------------------------------------------------------------- glasses
def glasses():
    out = []
    x, y, _, _ = HAT["front"]
    # 1: round frames (hat layer)
    p = Part()
    for fx in (0, 3, 4, 7):
        p.px(x + fx, y + 4, BLACK)
    for fx in (1, 2, 5, 6):
        p.px(x + fx, y + 3, BLACK)
        p.px(x + fx, y + 5, BLACK)
    for s in ("right", "left"):
        sx, sy, _, _ = HAT[s]
        for i in range(4):
            p.px(sx + (7 - i if s == "right" else i), sy + 4, BLACK)
    out.append(p)
    # 2: sunglasses
    p = Part()
    p.rect(x, y + 4, 8, 1, BLACK)
    p.rect(x + 1, y + 4, 2, 2, (30, 30, 40, 255))
    p.rect(x + 5, y + 4, 2, 2, (30, 30, 40, 255))
    for s in ("right", "left"):
        sx, sy, _, _ = HAT[s]
        for i in range(4):
            p.px(sx + (7 - i if s == "right" else i), sy + 4, BLACK)
    out.append(p)
    return out


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    out = sys.argv[1]
    # the order of enum skin_cat in source/game/skin.h
    sets = [("skin", skin_base()), ("face", faces()), ("eyes", eyes()),
            ("hair", hairs()), ("top", tops()), ("trousers", trousers()),
            ("shoes", shoes()), ("beard", beards()), ("glasses", glasses())]
    slots = []
    for name, parts in sets:
        slots += [p.img for p in parts]
        slots.append(None)  # end of the category
        print("%s: %d" % (name, len(parts)))
    slots.pop()  # nothing follows the last category
    atlas = Image.new("RGBA", (W, H * len(slots)), (0, 0, 0, 0))
    for i, img in enumerate(slots):
        if img:
            atlas.paste(img, (0, H * i))
    atlas.save(out, optimize=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
