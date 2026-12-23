#!/usr/bin/env python3
"""Check that every changed texture is registered in assets/TEXTURE_SOURCES.md.

Compares the PNG files under assets/ with a git revision (default: HEAD):

Only visible changes count: the colour of fully transparent pixels is
ignored.

- atlases with per-tile entries ("- tile (x, y)" or "- 8x8 tile (x, y)" in a
  "## `file.png`" section, e.g. terrain.png, items.png, particles.png) are
  compared tile by tile; a changed tile whose line in TEXTURE_SOURCES.md is
  the same as in the revision is reported as not registered,
- every other PNG is compared as a whole; it counts as registered when its
  row in the "## Files" table (or its own section) changed,
- new PNGs must have a row in the "## Files" table.

Lines of TEXTURE_SOURCES.md that changed although their tile did not are
listed too: usually an image that was not saved yet.

Usage:
  check_texture_sources.py [--base REV] [--assets DIR]

Exit status: 0 when everything is registered, 1 otherwise.
"""
import argparse
import io
import os
import re
import subprocess
import sys

from PIL import Image

SOURCES = "TEXTURE_SOURCES.md"
TILE_RE = re.compile(r"^- (?:(\d+)x\d+ )?tile \((\d+), (\d+)\)")


def git_show(rev, path):
    try:
        return subprocess.check_output(["git", "show", "%s:%s" % (rev, path)],
                                       stderr=subprocess.DEVNULL)
    except subprocess.CalledProcessError:
        return None


def parse_sources(text):
    """{section file: {(size, x, y): line}}, {file: files table row}, and
    {section file: [lines]}."""
    tiles, rows, sections = {}, {}, {}
    section = None
    for line in text.splitlines():
        m = re.match(r"^## `(.+)`", line)
        if m:
            section = m.group(1)
            sections[section] = []
            continue
        if line.startswith("## "):
            section = None
            continue
        m = re.match(r"^\| `([^`]+)` \|", line)
        if m and section is None:
            rows[m.group(1)] = line
            continue
        if section is not None:
            sections[section].append(line)
            m = TILE_RE.match(line)
            if m:
                size = int(m.group(1) or 16)
                key = (size, int(m.group(2)), int(m.group(3)))
                tiles.setdefault(section, {})[key] = line
    return tiles, rows, sections


def visible(img):
    """The image with the colour of fully transparent pixels cleared: image
    editors often rewrite it on save, but it cannot be seen."""
    data = [p if p[3] else (0, 0, 0, 0) for p in img.getdata()]
    out = Image.new("RGBA", img.size)
    out.putdata(data)
    return out


def tile_bytes(img, size, x, y):
    return img.crop((x * size, y * size, (x + 1) * size,
                     (y + 1) * size)).tobytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--base", default="HEAD", help="git revision to compare with")
    ap.add_argument("--assets", default="assets")
    a = ap.parse_args()

    with open(os.path.join(a.assets, SOURCES), encoding="utf-8") as f:
        now_text = f.read()
    old_raw = git_show(a.base, "%s/%s" % (a.assets, SOURCES))
    old_text = old_raw.decode("utf-8") if old_raw else ""

    now_tiles, now_rows, now_sections = parse_sources(now_text)
    old_tiles, old_rows, old_sections = parse_sources(old_text)

    problems = 0
    for root, _, files in sorted(os.walk(a.assets)):
        for name in sorted(files):
            if not name.lower().endswith(".png"):
                continue
            path = os.path.join(root, name)
            rel = os.path.relpath(path, a.assets).replace(os.sep, "/")
            with open(path, "rb") as f:
                now_raw = f.read()
            old_raw = git_show(a.base, "%s/%s" % (a.assets, rel))
            if old_raw == now_raw:
                continue

            if old_raw is None:
                ok = rel in now_rows or rel in now_sections
                print("%s %s: new file%s" % ("ok " if ok else "!! ", rel,
                      "" if ok else ", no row in ## Files"))
                problems += not ok
                continue

            now_img = visible(Image.open(io.BytesIO(now_raw)).convert("RGBA"))
            old_img = visible(Image.open(io.BytesIO(old_raw)).convert("RGBA"))
            if now_img.tobytes() == old_img.tobytes():
                continue  # only invisible pixels changed

            if rel in now_tiles and now_img.size == old_img.size:
                sizes = {k[0] for k in now_tiles[rel]} or {16}
                changed = set()
                for size in sizes:
                    for y in range(now_img.size[1] // size):
                        for x in range(now_img.size[0] // size):
                            if (tile_bytes(now_img, size, x, y)
                                    != tile_bytes(old_img, size, x, y)):
                                changed.add((size, x, y))
                for key in sorted(changed, key=lambda k: (k[2], k[1])):
                    size, x, y = key
                    line = now_tiles[rel].get(key)
                    if line is None:
                        if size == 16 and len(sizes) > 1:
                            continue  # covered by the finer tiles
                        print("!!  %s tile (%d, %d): changed, no entry" % (rel, x, y))
                        problems += 1
                    elif line == old_tiles.get(rel, {}).get(key):
                        print("!!  %s tile (%d, %d): changed, entry not updated: %s"
                              % (rel, x, y, line[2:]))
                        problems += 1
                    else:
                        print("ok  %s tile (%d, %d): %s" % (rel, x, y, line[2:]))
                # entries updated for tiles that did not change
                for key, line in sorted(now_tiles[rel].items(),
                                        key=lambda kv: (kv[0][2], kv[0][1])):
                    if key not in changed and line != old_tiles.get(rel, {}).get(key):
                        print("??  %s tile (%d, %d): entry changed, pixels not: %s"
                              % (rel, key[1], key[2], line[2:]))
                continue

            ok = (now_rows.get(rel) != old_rows.get(rel)
                  or now_sections.get(rel) != old_sections.get(rel))
            print("%s %s: changed, %s" % ("ok " if ok else "!! ", rel,
                  "entry updated" if ok else "entry not updated"))
            problems += not ok

    # atlases whose image did not change at all but whose entries did
    for rel, entries in sorted(now_tiles.items()):
        path = os.path.join(a.assets, rel)
        if not os.path.exists(path):
            continue
        with open(path, "rb") as f:
            if git_show(a.base, "%s/%s" % (a.assets, rel)) != f.read():
                continue
        for key, line in sorted(entries.items(), key=lambda kv: (kv[0][2], kv[0][1])):
            if line != old_tiles.get(rel, {}).get(key):
                print("??  %s tile (%d, %d): entry changed, pixels not: %s"
                      % (rel, key[1], key[2], line[2:]))

    print("\n%d problem(s)" % problems)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
