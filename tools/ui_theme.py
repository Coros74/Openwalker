#!/usr/bin/env python3
"""Compile and generate independently installable walker UI icon themes."""
import argparse
import json
from pathlib import Path
import re

from build_session import raster, within

ROOT=Path(__file__).resolve().parents[1]


def slot_specs():
    specs={}
    for row in (ROOT/"core/include/pwx/ui_icons.def").read_text(encoding="ascii").splitlines():
        m=re.fullmatch(r'PWX_ICON\(\w+,"([a-z0-9.-]+)",(\d+),(\d+)\)',row)
        if m:
            name,w,h=m.groups()
            if name in specs:raise ValueError("duplicate UI slot definition")
            specs[name]=(int(w),int(h))
    if not specs:raise ValueError("missing UI slot catalog")
    return specs


def validate_theme(obj):
    if (type(obj) is not dict or set(obj)!={"schema","icons"} or type(obj["schema"]) is not int
        or obj["schema"]!=1 or type(obj["icons"]) is not dict):
        raise ValueError("invalid UI theme schema")
    specs=slot_specs()
    for name,pixels in obj["icons"].items():
        if name not in specs:raise ValueError(f"unknown UI icon slot {name}")
        w,h=specs[name]
        if type(pixels) is not str or len(pixels)!=w*h or any(c not in "0123." for c in pixels):
            raise ValueError(f"{name}: expected {w}x{h} indexed pixels")
    return obj


def compile_theme(manifest):
    from route_data import load_json
    from sprite_pack import relative_path
    path=Path(manifest)
    if path.is_dir():path=path/"manifest.json"
    raw=load_json(path,limit=1024*1024)
    if type(raw) is not dict or type(raw.get("schema")) is not int or raw["schema"]!=1 or type(raw.get("ui")) is not dict:
        raise ValueError("expected schema-1 manifest with optional ui icon paths")
    result={"schema":1,"icons":{}}
    specs=slot_specs()
    for name,value in raw["ui"].items():
        if name not in specs:raise ValueError(f"unknown UI icon slot {name}")
        rel=relative_path(value)
        result["icons"][name]=raster(within(path.parent,str(rel)),*specs[name])
    return validate_theme(result)


def write_author_assets(root):
    """Original fallback artwork from the checked C++ renderer, editable TXT/PNG."""
    from generate_placeholder_pack import png
    root=Path(root)
    art=root/"ui"
    art.mkdir()
    default=validate_theme(json.loads((ROOT/"examples/ui-theme.json").read_text(encoding="ascii")))
    paths={}
    for name,(w,h) in slot_specs().items():
        pixels=default["icons"][name]
        rows=[pixels[y*w:(y+1)*w] for y in range(h)]
        rel=f"ui/{name}.txt"
        (root/rel).write_text("\n".join(rows)+"\n",encoding="ascii",newline="\n")
        png((root/rel).with_suffix(".png"),rows)
        paths[name]=rel
    return paths


def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="action",required=True)
    make=sub.add_parser("compile");make.add_argument("manifest",type=Path);make.add_argument("--out",type=Path,required=True)
    check=sub.add_parser("validate");check.add_argument("theme",type=Path)
    template=sub.add_parser("template");template.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    try:
        if a.action=="compile":
            theme=compile_theme(a.manifest)
            with a.out.open("x",encoding="ascii") as f:json.dump(theme,f,separators=(",",":"));f.write("\n")
            print(f"Compiled {len(theme['icons'])} icons into {a.out}")
        elif a.action=="validate":
            from route_data import load_json
            theme=validate_theme(load_json(a.theme,limit=64*1024))
            print(f"Valid UI theme; {len(theme['icons'])} overrides")
        else:
            import shutil
            a.out.mkdir(exist_ok=False)
            try:
                paths=write_author_assets(a.out)
                (a.out/"manifest.json").write_text(json.dumps({"schema":1,"ui":paths},indent=2)+"\n",encoding="ascii")
            except Exception:
                shutil.rmtree(a.out);raise
    except (ValueError,OSError) as e:p.exit(1,f"UI theme error: {e}\n")


if __name__=="__main__":main()
