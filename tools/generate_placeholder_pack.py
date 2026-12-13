#!/usr/bin/env python3
"""Generate a complete original HGSS-compatible placeholder sprite pack."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
ORIGINAL = ROOT / "examples/sprite-pack"

README = """# OpenWalker placeholder sprite pack

This is original OpenWalker placeholder artwork, not extracted game graphics.

- Every National species ID 1–493 uses the same original little creature,
  but has its own individually replaceable frame files.
- The folder layout matches the extractor: large/, small/, box/, ui/, and routes/.
  Filenames use NNN-0 and NNN-1 for animation frames 0 and 1.
  In this template, the base species index is National ID minus one;
  the extractor's real archive indices can differ, so always use manifest.json.
- The large pair is 64×48 pixels per frame; the small pair is 32×24.
- Optional full-color box icons have two 32×32 RGBA8 frames and use the .rgba
  format: 32 rows of 32 RRGGBBAA pixels. The PNG previews preserve color/alpha.
  Older packs without box icons fall back to centered small art.
- The ui/ directory contains individually named editable walker UI icons.
  Compile a standalone walker.theme.json with tools/ui_theme.py; they remain
  independent of the walk session.
- Eight original 32×24 route backgrounds cover HGSS background IDs 1–8.
- All canonical artwork is indexed TXT (0 = light background, 1 = light shade,
  2 = mid shade, 3 = dark ink, . = transparent). Exactly one row per line.
- PNG companions are previews of the identical frames. PNG may also be used
  directly in manifests; the current Python importer requires Pillow for PNG.
- Edit manifest.json to reference your own art. For example, change the
  species 25 record references large/024-0.txt, large/024-1.txt and the
  corresponding small files. Replace these files or change the paths, and
  optionally add a more-specific entry with form, gender (0 male, 1 female, 2 genderless)
  or shiny selectors. Every path is relative to this pack's directory.
- route-backgrounds.json maps route background IDs to artwork. Routes that
  share a background intentionally reuse the same file.

Import this folder (or a ZIP of it) through the host-side sprite pack importer.
The core receives only the selected Pokémon, encounter, and route art.
You can freely adapt this original artwork under the project's MIT license.
"""


def png(path, rows):
    shades = {"0": (255,255,255,255), "1": (170,170,170,255),
              "2": (85,85,85,255), "3": (0,0,0,255), ".": (0,0,0,0)}
    raw = b"".join(b"\0" + bytes(v for c in row for v in shades[c]) for row in rows)
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind+data) & 0xffffffff))
    data = struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", data)
                    + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def box_png(path, pixels):
    raw=b"".join(b"\0"+pixels[y*128:(y+1)*128] for y in range(32))
    def chunk(kind,data):
        return struct.pack(">I",len(data))+kind+data+struct.pack(">I",zlib.crc32(kind+data)&0xffffffff)
    header=struct.pack(">IIBBBBB",32,32,8,6,0,0,0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",header)+chunk(b"IDAT",zlib.compress(raw,9))+chunk(b"IEND",b""))


def original_box(frame):
    # Original small mascot, slightly colored and centered, no game art.
    rows=(ORIGINAL/f"small-{frame}.txt").read_text(encoding="ascii").splitlines()
    shades={".":(0,0,0,0),"0":(255,255,255,255),"1":(210,231,188,255),
            "2":(99,159,123,255),"3":(38,66,56,255)}
    return bytes(4*32*4)+bytes(v for row in rows for c in row for v in shades[c])+bytes(4*32*4)


def background(number):
    pixels = [["0"]*32 for _ in range(24)]
    def put(x,y,shade):
        if 0 <= x < 32 and 0 <= y < 24:
            pixels[y][x] = str(shade)
    def rectangle(x0,y0,x1,y1,shade):
        for y in range(y0,y1):
            for x in range(x0,x1): put(x,y,shade)
    def tree(x, y, height=9):
        for py in range(height-2):
            half = min(4, py//2+1)
            rectangle(x-half,y+py,x+half+1,y+py+1,2)
        rectangle(x-1,y+height-2,x+1,y+height+1,3)
    def mountain(x, y, height):
        for dy in range(height):
            half=dy
            rectangle(x-half,y+dy,x+half+1,y+dy+1,1 if dy<3 else 2)
    rectangle(0,18,32,24,1)
    for x in range(0,32,4):
        put(x,21+(x%3),2)
    if number == 1:  # bright meadow
        for x in range(3,32,8):
            put(x,16,3); put(x-1,17,2); put(x+1,17,2)
        rectangle(5,4,9,8,1)
    elif number == 2:  # forest
        for x,y,h in [(4,5,11),(13,3,13),(22,6,10),(29,4,12)]:
            tree(x,y,h)
    elif number == 3:  # town
        for x,y in [(2,10),(13,7),(24,11)]:
            rectangle(x,y,x+7,18,2)
            rectangle(x+1,y+2,x+3,y+4,0)
            rectangle(x+4,15,x+6,18,3)
            rectangle(x-1,y-1,x+8,y,3)
    elif number == 4:  # waves
        rectangle(0,12,32,24,1)
        for y in (14,17,20,23):
            for x in range((y%4),32,8): rectangle(x,y,x+5,y+1,2)
    elif number == 5:  # mountains
        mountain(7,3,15); mountain(23,5,13)
    elif number == 6:  # cavern
        rectangle(0,0,32,4,3)
        for x in range(1,32,5):
            for y in range(4,8+x%4):
                rectangle(x-(8-y)//3,y,x+(8-y)//3+1,y+1,2)
        rectangle(0,18,32,24,2)
        for x in range(0,32,7): rectangle(x,19,x+4,20,3)
    elif number == 7:  # shore
        rectangle(0,12,32,17,1)
        for x in range(1,32,6): rectangle(x,14,x+4,15,2)
        for x in (4,22): tree(x,5,12)
    else:  # night
        rectangle(0,0,32,18,2)
        rectangle(23,3,28,8,0); rectangle(25,3,29,6,2)
        for x,y in [(4,3),(8,9),(14,2),(19,11),(29,14)]: put(x,y,0)
        for x in (5,16,29): tree(x,10,8)
    return ["".join(row) for row in pixels]


def generate(out):
    out = Path(out)
    out.mkdir(parents=False, exist_ok=False)
    try:
        (out/"routes").mkdir()
        for size in ("large","small"):
            folder=out/size
            folder.mkdir()
            for frame in range(2):
                canonical=ORIGINAL/f"{size}-{frame}.txt"
                first=folder/f"000-{frame}.txt"
                shutil.copyfile(canonical,first)
                png(first.with_suffix(".png"),first.read_text(encoding="ascii").splitlines())
                pixels=first.read_bytes()
                preview=first.with_suffix(".png").read_bytes()
                for index in range(1,493):
                    (folder/f"{index:03d}-{frame}.txt").write_bytes(pixels)
                    (folder/f"{index:03d}-{frame}.png").write_bytes(preview)
        box=out/"box"
        box.mkdir()
        for frame in range(2):
            pixels=original_box(frame)
            rgba="\n".join(pixels[y*128:(y+1)*128].hex() for y in range(32))+"\n"
            first=box/f"000-{frame}.png"
            box_png(first,pixels)
            preview=first.read_bytes()
            for index in range(493):
                (box/f"{index:03d}-{frame}.rgba").write_text(rgba,encoding="ascii",newline="\n")
                (box/f"{index:03d}-{frame}.png").write_bytes(preview)
        entries=[{"species":i,"large":[f"large/{i-1:03d}-{f}.txt" for f in range(2)],
                  "small":[f"small/{i-1:03d}-{f}.txt" for f in range(2)],
                  "box":[f"box/{i-1:03d}-{f}.rgba" for f in range(2)]}
                 for i in range(1,494)]
        from ui_theme import write_author_assets
        ui=write_author_assets(out)
        (out/"manifest.json").write_text(json.dumps({"schema":1,"species_namespace":"national",
                 "entries":entries,"ui":ui},indent=2)+"\n",encoding="ascii")
        backgrounds={}
        for i in range(1,9):
            name=f"routes/background-{i}.txt"
            rows=background(i)
            (out/name).write_text("\n".join(rows)+"\n",encoding="ascii")
            png((out/name).with_suffix(".png"),rows)
            backgrounds[str(i)]=name
        (out/"route-backgrounds.json").write_text(json.dumps({"schema":1,"catalog":"hgss",
                "backgrounds":backgrounds},indent=2)+"\n",encoding="ascii")
        (out/"README.md").write_text(README,encoding="utf-8")
        shutil.copyfile(ROOT/"LICENSE",out/"LICENSE")
    except Exception:
        shutil.rmtree(out)
        raise
    return out


def cpp_include():
    """Same canonical pixels as the downloadable example pack."""
    assets=[]
    for size in ("Large","Small"):
        for i in range(2):
            rows=(ORIGINAL/f"{size.lower()}-{i}.txt").read_text(encoding="ascii").splitlines()
            assets.append((f"k{size}{i}",rows))
    for i in range(1,9):
        assets.append((f"kBackground{i}",background(i)))
    lines=["// Generated by tools/generate_placeholder_pack.py; do not edit.",
           "// Original generic default artwork, no species/game lookup.", ""]
    for name,rows in assets:
        lines.append(f"constexpr char {name}[] =")
        lines.extend(f'    "{row}"' for row in rows)
        lines[-1]+=";"
        lines.append("")
    return "\n".join(lines)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    action=parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--out",type=Path)
    action.add_argument("--write-include",action="store_true")
    action.add_argument("--check-include",action="store_true")
    args=parser.parse_args()
    try:
        target=ROOT/"core/src/default_sprite_pixels.inc"
        if args.write_include:
            target.write_text(cpp_include(),encoding="ascii",newline="\n")
        elif args.check_include:
            if target.read_text(encoding="ascii")!=cpp_include():
                raise ValueError("built-in artwork is stale; run --write-include")
        else:
            print(f"Generated {generate(args.out)}")
    except (OSError,ValueError) as e:
        parser.exit(1,f"Pack error: {e}\n")


if __name__=="__main__":
    main()
