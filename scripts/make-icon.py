#!/usr/bin/env python3
"""Generate resources/icons/winsnow.ico from an xsnow flake XPM.

The XPM files are C sources, so the string literals of the enabled
preprocessor branches are extracted the same way src/snow/flake.cpp does it.
Each set pixel becomes a filled circle, which is also what the GDI+ sprite
renderer does, so the icon matches the snow on screen.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SUPERSAMPLE = 16          # tiles per pattern pixel while drawing
SIZES = [16, 24, 32, 48, 64, 128, 256]


def literals(path: Path):
    out = []
    stack = []            # list of [parent_active, branch_active, taken]
    for raw in path.read_text(errors="replace").splitlines():
        line = raw.strip()
        if line.startswith("#"):
            word = line[1:].strip().split()
            keyword = word[0] if word else ""
            if keyword in ("if", "ifdef", "ifndef"):
                condition = word[1] if len(word) > 1 else "1"
                parent = all(s[0] and s[1] for s in stack)
                branch = keyword == "if" and condition != "0"
                if keyword != "if":
                    branch = True
                stack.append([parent, branch, branch])
            elif keyword == "else" and stack:
                stack[-1][1] = not stack[-1][2]
                stack[-1][2] = True
            elif keyword == "endif" and stack:
                stack.pop()
            continue
        if not all(s[0] and s[1] for s in stack):
            continue
        parts = line.split('"')
        for i in range(1, len(parts), 2):
            out.append(parts[i])
    return out


def parse(path: Path):
    items = literals(path)
    columns, rows, colors, cpp = (int(v) for v in items[0].split()[:4])
    palette = {}
    for i in range(1, 1 + colors):
        entry = items[i]
        key = entry[:cpp]
        spec = entry[cpp:].strip()
        if spec[:1] in "cgm":
            spec = spec[1:].strip()
        palette[key] = None if spec.lower() in ("none", "transparent") else True
    grid = []
    for y in range(rows):
        row = items[1 + colors + y]
        grid.append([palette.get(row[x * cpp:(x + 1) * cpp]) for x in range(columns)])
    return grid


def render(grid, target):
    rows, columns = len(grid), len(grid[0])
    tile = max(1, target * SUPERSAMPLE // max(columns, rows))
    size = tile * max(columns, rows)
    image = Image.new("RGBA", (size, size), (255, 255, 255, 0))
    draw = ImageDraw.Draw(image)
    # Slightly wider than the sprite renderer's 1.3 so the arms of the flake
    # join into continuous lines; at 16 px a chain of separate dots reads as
    # noise.
    diameter = tile * 1.5
    radius = diameter / 2.0
    for y in range(rows):
        for x in range(columns):
            if not grid[y][x]:
                continue
            cx = (x + 0.5) * tile
            cy = (y + 0.5) * tile
            draw.ellipse([cx - radius, cy - radius, cx + radius, cy + radius],
                         fill=(255, 255, 255, 255))
    # Crop to the content box before scaling so the flake fills the icon.
    bbox = image.getbbox()
    if bbox:
        image = image.crop(bbox)
    square = Image.new("RGBA", (max(image.size), max(image.size)), (255, 255, 255, 0))
    square.paste(image, ((square.width - image.width) // 2,
                         (square.height - image.height) // 2))
    return square


def main():
    root = Path(__file__).resolve().parent.parent
    source = root / "resources" / "pixmaps" / "flake3.xpm"
    target = root / "resources" / "icons" / "winsnow.ico"

    grid = parse(source)
    master = render(grid, 256)

    frames = [master.resize((s, s), Image.LANCZOS) for s in SIZES]
    target.parent.mkdir(parents=True, exist_ok=True)

    # Pillow stores the base image plus every appended one; the explicit sizes
    # list keeps the 16..256 ladder in the file.
    frames[-1].save(target, format="ICO",
                    append_images=frames[:-1],
                    sizes=[(s, s) for s in SIZES])
    print(f"wrote {target} ({', '.join(str(s) for s in SIZES)} px)")


if __name__ == "__main__":
    sys.exit(main())
