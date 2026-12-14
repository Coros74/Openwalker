#!/usr/bin/env python3
"""Prepare a standalone walker session from host route and optional sprite pack.

This is a test/host-side importer, not a game save editor or a transport.
Only the chosen route and required sprite frames enter the output.
"""
import argparse
import json
import pathlib
import time
from route_data import choose_entries, encounter, integer, label, load_json, route

def within(base, relative):
    root=pathlib.Path(base).resolve()
    file=(root/label(relative,"asset path",240)).resolve()
    if root not in file.parents or not file.is_file():
        raise ValueError(f"Asset must be a file within the pack: {relative}")
    return file

def raster(file,width,height):
    """Import exact dimensions. TXT uses rows of 0..3 or . for transparent.
    PNG uses Pillow if installed; black = ink, white = LCD background."""
    file=pathlib.Path(file)
    if file.suffix.lower()==".txt":
        with file.open("r",encoding="ascii") as f: raw=f.read(8193)
        rows=raw.splitlines()
        if len(rows)!=height or any(len(row)!=width or any(c not in "0123." for c in row) for row in rows):
            raise ValueError(f"{file}: expected {width}x{height} indexed pixel text")
        return "".join(rows)
    if file.suffix.lower()!=".png": raise ValueError(f"{file}: use .png or .txt pixel files")
    try:
        from PIL import Image
    except ImportError as e:
        raise ValueError("PNG import needs Pillow (python -m pip install Pillow)") from e
    with Image.open(file) as im:
        if im.format!="PNG" or im.size!=(width,height):
            raise ValueError(f"{file}: expected {width}x{height} PNG")
        pixels=im.convert("RGBA").getdata()
        return "".join("." if a<128 else str(3-min(3,(299*r+587*g+114*b)*4//256000)) for r,g,b,a in pixels)

def parse_pack(path):
    path=pathlib.Path(path)
    if path.is_dir(): path=path/"manifest.json"
    manifest=load_json(path,limit=1024*1024)
    if not isinstance(manifest,dict) or manifest.get("schema")!=1: raise ValueError("invalid sprite manifest schema")
    namespace=label(manifest.get("species_namespace"),"species namespace",80)
    entries=manifest.get("entries")
    if not isinstance(entries,list) or len(entries)>8192: raise ValueError("invalid sprite pack entry count")
    resolved=[]
    for e in entries:
        if not isinstance(e,dict): raise ValueError("invalid sprite entry")
        record={"species":integer(e.get("species"),"sprite species",65535,1)}
        for key in ("form","gender"):
            if key in e: record[key]=integer(e[key],key,255)
        if "shiny" in e:
            if type(e["shiny"]) is not bool: raise ValueError("shiny selector must be boolean")
            record["shiny"]=e["shiny"]
        for k in ("large","small","box"):
            if k in e:
                pair=e[k]
                if not isinstance(pair,list) or len(pair)!=2: raise ValueError(f"{k} must contain two frame paths")
                # Validate paths without reading/decoding all artwork.
                record[k]=[within(pathlib.Path(path).parent,x) for x in pair]
        if not any(k in record for k in ("large","small","box")): raise ValueError("sprite entry has no images")
        resolved.append(record)
    return namespace,resolved

def artwork(pokemon,pack,include_large):
    if pack is None: return {}
    _,entries=pack
    matches=[]
    for e in entries:
        if e["species"]!=pokemon["species"]: continue
        keys=[k for k in ("form","gender","shiny") if k in e]
        if all(e[k]==pokemon[k] for k in keys): matches.append((len(keys),e))
    if not matches: return {}
    # Select independently for large and small, so a specific form can supply
    # one size while a species-wide entry provides the other.
    result={}
    for kind,w,h in [("small",32,24),("large",64,48)]:
        if kind=="large" and not include_large: continue
        candidates=[(score,e) for score,e in matches if kind in e]
        if not candidates: continue
        best=max(score for score,_ in candidates)
        chosen=[e for score,e in candidates if score==best]
        if len(chosen)!=1: raise ValueError(f"ambiguous {kind} sprite for species {pokemon['species']}")
        result[kind]=[raster(f,w,h) for f in chosen[0][kind]]
    return result

def build(route_path,seed,trainer,companion_path=None,pack_path=None,route_sprite=None,type1=255,type2=255):
    companion_record=load_json(companion_path) if companion_path else None
    return build_from_record(route_path,seed,trainer,companion_record,pack_path,route_sprite,type1,type2)

def build_from_record(route_path,seed,trainer,companion_record=None,pack_path=None,route_sprite=None,type1=255,type2=255):
    """Host adapter entry point; pure data, no temporary companion file."""
    if pack_path and pathlib.Path(pack_path).suffix.lower()==".zip":
        from sprite_pack import source_manifest
        with source_manifest(pack_path) as manifest:
            return build_from_record(route_path,seed,trainer,companion_record,manifest,route_sprite,type1,type2)
    r=route(load_json(route_path))
    pack=parse_pack(pack_path) if pack_path else None
    if pack and pack[0]!=r["species_namespace"]: raise ValueError("sprite and route species namespaces differ")
    selected=choose_entries(r,seed,type1,type2)
    for i,e in enumerate(selected):
        art=artwork(e,pack,i==2)
        if art: e["art"]=art
    companion=None
    if companion_record is not None:
        companion=encounter(companion_record,rule=False)
        art=artwork(companion,pack,True)
        if art: companion["art"]=art
    route_data={"id":r["id"],"name":r["name"],"items":r["items"]}
    if route_sprite: route_data["art"]=raster(route_sprite,32,24)
    elif "background" in r: route_data["art"]=raster(within(pathlib.Path(route_path).parent,r["background"]),32,24)
    elif r["catalog"]=="hgss" and 1 <= r["background_id"] <= 8:
        from generate_placeholder_pack import background
        route_data["art"]="".join(background(r["background_id"]))
    return {"schema":1,"catalog":r["catalog"],"species_namespace":r["species_namespace"],
        "trainer":{"name":label(trainer,"trainer")},"route":route_data,"companion":companion,
        "encounters":selected}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--route",required=True,type=pathlib.Path)
    parser.add_argument("--out",required=True,type=pathlib.Path)
    parser.add_argument("--trainer",default="DEMO")
    parser.add_argument("--seed",type=int,default=None)
    parser.add_argument("--type1",type=int,default=255)
    parser.add_argument("--type2",type=int,default=255)
    companion=parser.add_mutually_exclusive_group(required=True)
    companion.add_argument("--companion",type=pathlib.Path)
    companion.add_argument("--empty",action="store_true")
    parser.add_argument("--sprite-pack",type=pathlib.Path,help="pack folder, manifest.json or ZIP")
    parser.add_argument("--route-sprite",type=pathlib.Path)
    args=parser.parse_args()
    try:
        now=time.localtime()
        seed=args.seed if args.seed is not None else now.tm_hour*3600+now.tm_min*60+now.tm_sec
        result=build(args.route,seed,args.trainer,args.companion,args.sprite_pack,args.route_sprite,args.type1,args.type2)
        encoded=json.dumps(result,separators=(",",":"),ensure_ascii=True)+"\n"
        if len(encoded)>128*1024: raise ValueError("session exceeds 128 KiB")
        with args.out.open("x",encoding="ascii",newline="\n") as f: f.write(encoded)
    except (ValueError,OSError) as e:
        parser.exit(1,f"Session error: {e}\n")
    print(f"Wrote {args.out} ({len(encoded)} bytes)")
if __name__=="__main__": main()
