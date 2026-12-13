#!/usr/bin/env python3
"""Host-side sprite pack validation and import; no game assets are bundled."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
from pathlib import Path, PurePosixPath
import json
import shutil
import stat
import tempfile
import zipfile

from build_session import parse_pack, raster, within
from box_art import rgba_frame
from ui_theme import slot_specs
from route_data import label, load_json

MAX_FILES = 20000
MAX_FILE = 2*1024*1024
MAX_BYTES = 64*1024*1024


def relative_path(value):
    value=label(value,"asset path",240)
    parts=value.split("/")
    reserved={"CON","PRN","AUX","NUL",*(f"COM{i}" for i in range(1,10)),
              *(f"LPT{i}" for i in range(1,10))}
    if (any(c in value for c in '\\:<>|?*"') or any(p in ("",".","..") or
            p.rstrip(" .")!=p or p.split(".")[0].upper() in reserved for p in parts)):
        raise ValueError(f"expected safe relative asset path: {value}")
    return PurePosixPath(value)


@contextmanager
def source_manifest(source):
    source=Path(source)
    if source.is_dir():
        yield source/"manifest.json"
    elif source.name=="manifest.json":
        yield source
    elif source.suffix.lower()==".zip":
        # Extract only bounded regular files into private temporary storage.
        # Do not trust archive member paths, symlinks or declared sizes.
        with tempfile.TemporaryDirectory(prefix="openwalker-pack-") as tmp:
            root=Path(tmp)
            seen=set()
            total=0
            with zipfile.ZipFile(source) as archive:
                entries=archive.infolist()
                if len(entries)>MAX_FILES:
                    raise ValueError("pack archive has too many members")
                for entry in entries:
                    name=entry.filename.rstrip("/") if entry.is_dir() else entry.filename
                    path=relative_path(name)
                    key=str(path).casefold()
                    if key in seen:
                        raise ValueError("duplicate or case-conflicting archive path")
                    seen.add(key)
                    mode=stat.S_IFMT(entry.external_attr>>16)
                    if mode not in (0,stat.S_IFREG,stat.S_IFDIR) or (entry.flag_bits&1):
                        raise ValueError("archive links, special files and encryption are unsupported")
                    target=root.joinpath(*path.parts)
                    if entry.is_dir():
                        target.mkdir(parents=True,exist_ok=True)
                        continue
                    if entry.file_size>MAX_FILE or total+entry.file_size>MAX_BYTES:
                        raise ValueError("pack archive exceeds uncompressed size limit")
                    target.parent.mkdir(parents=True,exist_ok=True)
                    with archive.open(entry) as f:
                        data=f.read(MAX_FILE+1)
                    if len(data)!=entry.file_size or len(data)>MAX_FILE:
                        raise ValueError("invalid archive member length")
                    with target.open("xb") as f:
                        f.write(data)
                    total+=len(data)
            candidates=list(root.glob("manifest.json"))+list(root.glob("*/manifest.json"))
            if len(candidates)!=1:
                raise ValueError("ZIP must include one manifest.json at its root or inside one folder")
            yield candidates[0]
    else:
        raise ValueError("select a pack directory, manifest.json or ZIP archive")


def inspect_manifest(manifest):
    manifest=Path(manifest)
    raw=load_json(manifest,limit=1024*1024)
    namespace,parsed=parse_pack(manifest)
    if not parsed:
        raise ValueError("sprite pack contains no entries")
    paths={}
    validated=set()
    selectors=set()
    total=0
    def asset(value,w,h,color=False):
        nonlocal total
        rel=relative_path(value)
        src=within(manifest.parent,str(rel))
        key=(src,w,h,color)
        if key not in validated:
            size=src.stat().st_size
            if size>MAX_FILE or total+size>MAX_BYTES:
                raise ValueError("sprite pack exceeds size limit")
            if color: rgba_frame(src)
            else: raster(src,w,h)
            validated.add(key)
            total+=size
        folded=str(rel).casefold()
        if folded in paths and paths[folded][0]!=str(rel):
            raise ValueError("case-conflicting asset filenames")
        if folded in ("manifest.json","route-backgrounds.json"):
            raise ValueError("asset conflicts with pack metadata")
        paths[folded]=(str(rel),src)

    box_selectors=0
    for entry,normalized in zip(raw["entries"],parsed):
        key=tuple((k,normalized[k]) for k in ("species","form","gender","shiny") if k in normalized)
        for size,w,h in (("large",64,48),("small",32,24),("box",32,32)):
            if size not in entry:
                continue
            selector=(key,size)
            if selector in selectors:
                raise ValueError(f"duplicate sprite selector for species {entry['species']}")
            selectors.add(selector)
            if size=="box": box_selectors+=1
            for name in entry[size]:
                asset(name,w,h,color=size=="box")

    ui=raw.get("ui",{})
    if type(ui) is not dict:raise ValueError("invalid UI icon mapping")
    specs=slot_specs()
    for name,value in ui.items():
        if name not in specs:raise ValueError(f"unknown UI icon slot {name}")
        asset(value,*specs[name])

    index_path=manifest.parent/"route-backgrounds.json"
    route_index=None
    if index_path.exists():
        route_index=load_json(index_path)
        if not isinstance(route_index,dict) or route_index.get("schema")!=1:
            raise ValueError("invalid route-backgrounds.json schema")
        label(route_index.get("catalog"),"route catalog",80)
        backgrounds=route_index.get("backgrounds")
        if not isinstance(backgrounds,dict) or len(backgrounds)>8192:
            raise ValueError("invalid route background index")
        for identifier,value in backgrounds.items():
            label(identifier,"background ID",80)
            asset(value,32,24)
    return {"species_namespace":namespace,"entries":len(parsed),
            "species":len({e["species"] for e in parsed}),
            "assets":len(paths),"backgrounds":len(route_index["backgrounds"]) if route_index else 0,
            "box_entries":box_selectors,"ui_icons":len(ui)},raw,route_index,paths


def validate(source):
    with source_manifest(source) as manifest:
        return inspect_manifest(manifest)[0]


def import_pack(source,destination):
    """Validate before publishing a new private local pack directory.

    Preserve manifest semantics and only import referenced assets; optional
    PNG previews and unrelated files remain safely in the source pack.
    """
    destination=Path(destination)
    if destination.exists() or destination.is_symlink():
        raise ValueError("destination pack already exists")
    with source_manifest(source) as manifest:
        summary,raw,index,paths=inspect_manifest(manifest)
        destination.mkdir(parents=False,exist_ok=False)
        try:
            (destination/"manifest.json").write_text(json.dumps(raw,indent=2)+"\n",encoding="ascii")
            if index is not None:
                (destination/"route-backgrounds.json").write_text(json.dumps(index,indent=2)+"\n",encoding="ascii")
            copied=0
            for rel,src in paths.values():
                target=destination.joinpath(*PurePosixPath(rel).parts)
                target.parent.mkdir(parents=True,exist_ok=True)
                with within(manifest.parent,rel).open("rb") as inp:
                    data=inp.read(MAX_FILE+1)
                if len(data)>MAX_FILE or copied+len(data)>MAX_BYTES:
                    raise ValueError("pack changed or exceeds size limits")
                with target.open("xb") as out:
                    out.write(data)
                copied+=len(data)
            # Check the installed copy, not just the source.
            if inspect_manifest(destination/"manifest.json")[0]!=summary:
                raise ValueError("installed pack validation mismatch")
        except Exception:
            shutil.rmtree(destination)
            raise
    return summary


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest="action",required=True)
    check=sub.add_parser("validate")
    check.add_argument("source",type=Path)
    install=sub.add_parser("import")
    install.add_argument("source",type=Path)
    install.add_argument("--out",required=True,type=Path)
    args=parser.parse_args()
    try:
        result=validate(args.source) if args.action=="validate" else import_pack(args.source,args.out)
        print(json.dumps(result,indent=2))
        if args.action=="import": print(f"Imported pack: {args.out}")
    except (ValueError,OSError,zipfile.BadZipFile,RuntimeError) as e:
        parser.exit(1,f"Pack error: {e}\n")


if __name__=="__main__":
    main()
