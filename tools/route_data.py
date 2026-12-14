"""Host-side route validation and encounter selection. No game/save APIs."""
import json
import pathlib

KINDS = {"Initial", "Watts", "NationalDexWatts", "External"}

def integer(value, name, maximum, minimum=0):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f"{name} must be an integer in {minimum}..{maximum}")
    return value

def label(value, name, limit=22):
    if not isinstance(value, str) or not 1 <= len(value) <= limit or not all(32 <= ord(c) <= 126 for c in value):
        raise ValueError(f"{name} must be 1..{limit} printable ASCII characters")
    return value

def load_json(path, limit=128*1024):
    with pathlib.Path(path).open("rb") as f:
        raw = f.read(limit+1)
    if len(raw)>limit: raise ValueError(f"JSON exceeds {limit} bytes")
    def unique(pairs):
        obj={}
        for k,v in pairs:
            if k in obj: raise ValueError(f"Duplicate field {k}")
            obj[k]=v
        return obj
    return json.loads(raw, object_pairs_hook=unique)

def encounter(raw, rule=True):
    if not isinstance(raw,dict): raise ValueError("encounter must be an object")
    record={ "species":integer(raw.get("species"),"species",65535,1),
        "name":label(raw.get("name"),"name"),
        "level":integer(raw.get("level"),"level",65535,1),
        "held_item":integer(raw.get("held_item",0),"held item",65535),
        "form":integer(raw.get("form",0),"form",255),
        "gender":integer(raw.get("gender",0),"gender",255)}
    moves=raw.get("moves",[0]*4)
    if not isinstance(moves,list) or len(moves)!=4: raise ValueError("moves needs four IDs")
    record["moves"]=[integer(x,"move",65535) for x in moves]
    shiny=raw.get("shiny",False)
    if type(shiny) is not bool: raise ValueError("shiny must be boolean")
    record["shiny"]=shiny
    if "fixed_facing" in raw:
        if type(raw["fixed_facing"]) is not bool: raise ValueError("fixed_facing must be boolean")
        record["fixed_facing"]=raw["fixed_facing"]
    if rule:
        record["minimum_steps"]=integer(raw.get("minimum_steps"),"minimum_steps",4294967295)
        record["chance"]=integer(raw.get("chance"),"chance",100)
    else:
        record["friendship"]=integer(raw.get("friendship",70),"friendship",255)
    return record

def route(raw):
    if not isinstance(raw,dict) or integer(raw.get("schema"),"schema",1,1)!=1:
        raise ValueError("unsupported route schema")
    result={ "schema":1, "catalog":label(raw.get("catalog"),"catalog",80),
        "species_namespace":label(raw.get("species_namespace","national"),"species_namespace",80),
        "id":label(raw.get("id"),"route ID",80), "name":label(raw.get("name"),"route name") }
    if "description" in raw: result["description"]=label(raw["description"],"route description",240)
    types=raw.get("favored_types")
    if not isinstance(types,list) or len(types)!=3: raise ValueError("favored_types needs three IDs")
    result["favored_types"]=[integer(t,"type",255) for t in types]
    entries=raw.get("encounters")
    if not isinstance(entries,list) or len(entries)!=6: raise ValueError("route needs six encounter candidates")
    result["encounters"]=[encounter(e) for e in entries]
    if any(e["minimum_steps"]!=0 or e["chance"]!=100 for e in result["encounters"][4:]):
        raise ValueError("both group C candidates must be guaranteed fallback")
    items=raw.get("items")
    if not isinstance(items,list) or not 1<=len(items)<=64: raise ValueError("route needs 1..64 items")
    result["items"]=[]
    names={}
    for i in items:
        if not isinstance(i,dict): raise ValueError("invalid item record")
        item={"id":integer(i.get("id"),"item ID",65535,1),"name":label(i.get("name"),"item name"),
              "minimum_steps":integer(i.get("minimum_steps"),"minimum_steps",4294967295),
              "chance":integer(i.get("chance"),"chance",100)}
        if item["id"] in names and names[item["id"]]!=item["name"]: raise ValueError("conflicting item names")
        names[item["id"]]=item["name"]
        result["items"].append(item)
    if result["items"][-1]["minimum_steps"]!=0 or result["items"][-1]["chance"]!=100:
        raise ValueError("final item must be guaranteed fallback")
    kind=raw.get("unlock_kind","External")
    if kind not in KINDS: raise ValueError("invalid unlock kind")
    result.update(unlock_kind=kind, unlock_watts=integer(raw.get("unlock_watts",0),"unlock watts",4294967295),
                  background_id=integer(raw.get("background_id",0),"background ID",4294967295))
    if "background" in raw: result["background"]=label(raw["background"],"background path",240)
    return result

def choose_entries(r, seed, type1=255, type2=255):
    seed=integer(seed,"seed",0xffffffff)
    integer(type1,"type1",255); integer(type2,"type2",255)
    favored=type1 in r["favored_types"] or type2 in r["favored_types"]
    selected=[]
    for i in range(3):
        seed=(seed*0x41C64E6D+0x6073)&0xffffffff
        entry=dict(r["encounters"][2*i+((seed>>16)&1)])
        if favored: entry["minimum_steps"]=entry["minimum_steps"]*75//100
        selected.append(entry)
    return selected
