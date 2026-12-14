"""Generate native-only factual HGSS transaction metadata from pinned CSVs."""
import argparse
import csv
import struct
from pathlib import Path
from save_handler.capture_fixture import _english_name

ROOT=Path(__file__).resolve().parents[1]
META=ROOT/"content/hgss/metadata"
OUT=ROOT/"host/hgss"

def rows(name):
    with (META/name).open(newline="",encoding="utf-8") as f:
        return list(csv.DictReader(f))

def generate():
    pokemon=rows("species.csv")
    assert [int(r["species"]) for r in pokemon]==list(range(1,494))
    types="// Generated from content/hgss/metadata/species.csv; native type pairs.\n{255,255},\n"+ "".join(
        "{%s,%s},\n"%(r["type1"],r["type2"]) for r in pokemon)
    pockets=["items","key_items","tmhms","mail","medicine","berries","balls","battle_items"]
    items={int(r["item"]):(pockets.index(r["pocket"]),r["walker_reward"]) for r in rows("items.csv")}
    assert len(items)==513
    item_table="// Generated from factual HGSS item pocket/reward metadata.\n"+ "".join(
        "{%s,%s},\n"%items.get(i,(255,0)) for i in range(537))
    species={int(r["species"]):r for r in rows("capture_species.csv")}
    assert len(species)==118
    capture="// Generated from factual native capture metadata.\n"+ "".join(
        "{"+",".join([r["gender_ratio"],r["ability1"],r["ability2"],r["friendship"]]) +
        ",{"+",".join(str(c) for c in struct.unpack("<11H",_english_name(r["name"])))+"}},\n" if (r:=species.get(i)) else "{},\n"
        for i in range(494))
    pp={int(r["move"]):int(r["pp"]) for r in rows("capture_move_pp.csv")}
    assert len(pp)==213
    move_pp="// Generated from factual stock encounter move PP metadata.\n"+",".join(str(pp.get(i,0)) for i in range(468))+"\n"
    return {"types.inc":types,"items.inc":item_table,"capture_species.inc":capture,"capture_pp.inc":move_pp}

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--check",action="store_true")
    check=p.parse_args().check
    for name,content in generate().items():
        path=OUT/name
        if check:
            if path.read_text(encoding="ascii")!=content:raise SystemExit(f"{name} is out of date")
        else:path.write_text(content,encoding="ascii")
