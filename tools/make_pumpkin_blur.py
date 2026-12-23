#!/usr/bin/env python3
"""Draw the pumpkin blur overlay (seen while wearing a carved pumpkin).

A dark pumpkin-shell overlay with the carved face of the pumpkin block cut
out, on a coarse pixel grid with a stepped (square) blur at the edges. No
pixels are copied from any texture pack; only the hole layout follows the
pumpkin_front tile (LibreProg, BSD-3-Clause) so the overlay matches the block.

Usage:
  make_pumpkin_blur.py [--out assets/misc/pumpkin.png] [--size 64]

Only the Python standard library is used.
"""
import argparse
import struct
import zlib

GRID = 64  # drawing resolution, scaled up to --size with nearest neighbour

SHELL = (38, 22, 8)  # inside of the pumpkin shell
SHELL_ALPHA = 235  # shell opacity, slightly see-through
RIM = 1  # width of the stepped blur inside each hole, in grid cells


# The carved face as seen from inside, on the 16x16 grid of the block
# texture ('#' = hole): the shape of the pumpkin_front tile of the terrain
# atlas (LibreProg, BSD-3-Clause), mirrored left to right because the
# player looks at it from behind.
FACE = [
    "................",
    "................",
    "..........#.....",
    "....###..###....",
    "...####..####...",
    "...####..#####..",
    "..#####..#####..",
    "...###...####...",
    "................",
    "...#.##.##...#..",
    "..#########.##..",
    "..#############.",
    ".##.##.#.######.",
    ".#.....#.....#..",
    "................",
    "................",
]


def hole_mask():
    """True for every grid cell that is carved out (fully visible)."""
    scale = GRID // len(FACE)
    return [[FACE[y // scale][x // scale] == "#" for x in range(GRID)]
            for y in range(GRID)]


def distance_field(mask):
    """Chebyshev distance of every cell to the nearest hole cell."""
    inf = GRID * 2
    dist = [[0 if mask[y][x] else inf for x in range(GRID)] for y in range(GRID)]
    for y in range(GRID):
        for x in range(GRID):
            for dy, dx in ((-1, -1), (-1, 0), (-1, 1), (0, -1)):
                yy, xx = y + dy, x + dx
                if 0 <= yy < GRID and 0 <= xx < GRID:
                    dist[y][x] = min(dist[y][x], dist[yy][xx] + 1)
    for y in reversed(range(GRID)):
        for x in reversed(range(GRID)):
            for dy, dx in ((1, 1), (1, 0), (1, -1), (0, 1)):
                yy, xx = y + dy, x + dx
                if 0 <= yy < GRID and 0 <= xx < GRID:
                    dist[y][x] = min(dist[y][x], dist[yy][xx] + 1)
    return dist


def draw():
    holes = hole_mask()
    # distance of each hole cell to the shell: the blur steps sit inside the
    # holes, so the carved outline (and the teeth) keep their size
    dist = distance_field([[not c for c in row] for row in holes])
    pixels = []
    for y in range(GRID):
        row = []
        for x in range(GRID):
            if not holes[y][x]:
                a = SHELL_ALPHA
                warm = 0
            else:
                d = dist[y][x]  # 1 = touches the shell
                a = SHELL_ALPHA * max(0, RIM + 1 - d) // (RIM + 2)
                # cut edge of the shell: lighter, warmer towards the opening
                warm = max(0, RIM + 1 - d) * 8
            r = min(255, SHELL[0] + warm * 2)
            g = min(255, SHELL[1] + warm)
            b = SHELL[2]
            row.append((r, g, b, a))
        pixels.append(row)
    return pixels


def write_png(path, pixels, size):
    scale = size // GRID
    raw = bytearray()
    for y in range(size):
        raw.append(0)  # filter: none
        src = pixels[y // scale]
        for x in range(size):
            raw.extend(src[x // scale])

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default="assets/misc/pumpkin.png")
    ap.add_argument("--size", type=int, default=64,
                    help="edge length in pixels, a multiple of %d" % GRID)
    a = ap.parse_args()
    if a.size % GRID:
        ap.error("--size must be a multiple of %d" % GRID)
    write_png(a.out, draw(), a.size)


if __name__ == "__main__":
    main()
