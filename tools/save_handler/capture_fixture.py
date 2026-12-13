"""Original HGSS capture parameters for generated save-copy fixtures.

No live save or transport API. The host validates the selected stock route,
then generates native records deterministically from the authenticated walk.
"""
from dataclasses import dataclass
from datetime import date
from functools import lru_cache
from hashlib import sha256
import csv
import hmac
from pathlib import Path
import struct

from route_data import choose_entries
from .hgss import BoxMon, decrypt_pk4, encrypt_pk4, experience, personal_table, u16, u32
from .preview import route_catalog
from .reward_fixture import DEX, DEX_MAGIC, item_metadata

METADATA = Path(__file__).resolve().parents[2]/"content/hgss/metadata"
POKEWALKER_LOCATION = 233
FARAWAY_PLACE = 3002
ENGLISH = 2
SHELLOS = 422
SHELLOS_FORM_ORDER = DEX+0x108
DEX_CAUGHT_LANGUAGES = DEX+0x144


@dataclass(frozen=True)
class CaptureContext:
    """Private host data; the authentication key is not gameplay content."""
    seed: int
    key: bytes
    encounters: list
    met_date: date


@lru_cache(maxsize=1)
def capture_metadata():
    species={}
    with (METADATA/"capture_species.csv").open(encoding="utf-8",newline="") as f:
        for r in csv.DictReader(f):
            i=int(r["species"])
            fields=tuple(int(r[x]) for x in ("gender_ratio","ability1","ability2","friendship"))
            if i in species or i not in personal_table() or any(not 0<=n<=255 for n in fields) or not fields[1]:
                raise ValueError("invalid native capture species metadata")
            species[i]=(*fields,r["name"])
    moves={}
    with (METADATA/"capture_move_pp.csv").open(encoding="ascii",newline="") as f:
        for r in csv.DictReader(f):
            move,pp=int(r["move"]),int(r["pp"])
            if move in moves or not 1<=move<=467 or not 1<=pp<=40:
                raise ValueError("invalid native capture move PP metadata")
            moves[move]=pp
    if len(species)!=118 or len(moves)!=213:
        raise ValueError("incomplete native capture metadata")
    return species,moves


def gender_for_pid(pid,ratio):
    if ratio==255:return 2
    if ratio==254:return 1
    if ratio==0:return 0
    return int((pid&255)<ratio)


def pokewalker_pid(id32,nature,gender,ratio):
    """Native nonshiny PID construction, checked against Gen IV oracle.

    The original female conversion has an equality edge where it can leave
    the wrong sex. Avoid that candidate instead of manufacturing a mismatch.
    """
    if not 0<=nature<24 or gender not in (0,1,2):
        raise ValueError("invalid walker PID request")
    ts=(id32^(id32>>16))&0xffff
    pid=(((ts>>8)^255)<<24)
    pid=(pid+nature-pid%25)&0xffffffff
    if ratio not in (0,254,255) and gender_for_pid(pid,ratio)!=gender:
        low=pid&255
        if gender==0:
            pid=(pid+25*((ratio-low)//25+1))&0xffffffff
            if pid&1!=nature&1: pid=(pid+25)&0xffffffff
        else:
            if low==ratio: return None
            pid=(pid-25*((low-ratio)//25+1))&0xffffffff
            if pid&1!=nature&1: pid=(pid-25)&0xffffffff
    if (gender_for_pid(pid,ratio)!=gender or pid%25!=nature or
            (ts^(pid>>16)^(pid&0xffff))<8 or pid&0x00ffff00 not in (0,0x00ffff00)):
        return None
    return pid


def next_seed(seed):
    return (seed*0x41c64e6d+0x6073)&0xffffffff


def iv_stream(seed,count):
    """Three native route draws, then two 15-bit LCRNG outputs per catch."""
    if type(seed) is not int or not 0<=seed<86400:
        raise ValueError("capture requires a verified native time-of-day seed")
    for _ in range(3): seed=next_seed(seed)
    for _ in range(count):
        seed=next_seed(seed)
        first=(seed>>16)&0x7fff
        seed=next_seed(seed)
        second=(seed>>16)&0x7fff
        yield first|(second<<15)


def _english_name(name):
    # Exact Gen IV uppercase, half-width English species-name code points.
    special={" ":0x1de,".":0x1ae,"'":0x1b3,"-":0x1be,"♂":0x1bb,"♀":0x1bc}
    values=[]
    for c in name:
        if "A"<=c<="Z":values.append(0x12b+ord(c)-ord("A"))
        elif c in special:values.append(special[c])
        elif "0"<=c<="9":values.append(0x121+ord(c)-ord("0"))
        else:raise ValueError("unsupported English species-name character")
    if not 1<=len(values)<=10:
        raise ValueError("species name exceeds native Gen IV length")
    return struct.pack("<11H",*(values+[0xffff]+[0]*(10-len(values))))


def _trainer_name(general):
    values=list(struct.unpack_from("<8H",general,0x64))
    end=next((i for i,v in enumerate(values) if v in (0,0xffff)),None)
    if end is None or not 1<=end<=7:
        raise ValueError("native trainer name has no valid terminator")
    # Preserve exact native visible code points, not lossy LCD name.
    return struct.pack("<8H",*(values[:end]+[0xffff]+[0]*(7-end)))


def _selected(context,course):
    if type(context.seed) is not int or not 0<=context.seed<86400 or len(context.key)!=32:
        raise ValueError("capture requires a verified native time-of-day seed and walk key; entire walk remains active")
    if (not isinstance(context.met_date,date) or
            not 2000<=context.met_date.year<=2099):
        raise ValueError("capture date is outside native DS clock range")
    stock=choose_entries(route_catalog()[course][1],context.seed)
    if len(context.encounters)!=3:
        raise ValueError("invalid retained encounter count")
    fields=("species","form","level","gender","held_item","moves","shiny")
    for expected,actual in zip(stock,context.encounters):
        if any(expected.get(k)!=actual.get(k) for k in fields):
            raise ValueError("retained encounter is not the seeded stock HGSS encounter")
    return stock


def make_captures(save,course,indices,context,original_pk4):
    """Generate exact native records; reject unsupported cases before write."""
    if len(indices)>3 or any(type(i) is not int or not 0<=i<=2 for i in indices):
        raise ValueError("invalid captured encounter indices")
    if not indices:return []
    if context is None:
        raise ValueError("capture requires a verified native seed; entire walk remains active")
    if save.general[0x7D]!=ENGLISH or save.general[0x7C] not in (0,1):
        raise ValueError("capture generation currently supports English HGSS trainers; entire walk remains active")
    stock=_selected(context,course)
    species_data,pp=capture_metadata()
    trainer_id=u32(save.general,0x74)
    ot=_trainer_name(save.general)
    original=decrypt_pk4(original_pk4)
    if original is None:raise ValueError("empty original companion")
    records=[]
    for ordinal,(index,iv32) in enumerate(zip(indices,iv_stream(context.seed,len(indices)))):
        e=stock[index]
        species,level,held=e["species"],e["level"],e["held_item"]
        if species not in species_data or e["form"]!=0 or e["shiny"] or not 1<=level<=100:
            raise ValueError("unsupported native captured species/form")
        ratio,a1,a2,friendship,name=species_data[species]
        # Staryu's underlying stock record uses 0 but species is genderless.
        gender=2 if ratio==255 else e["gender"]
        if ratio in (0,254) and gender!=(1 if ratio==254 else 0):
            raise ValueError("stock encounter sex conflicts with native species")
        if held and held not in item_metadata():
            raise ValueError("unverified native captured held item")
        # Stable deterministic host draw across capacity retries, not a
        # caller-controlled PID/nature. Choose a valid native nature,
        # excluding the one-in-a-while native equality bug and collisions
        # with the original companion's identity.
        entropy=hmac.new(context.key,b"pwx-capture-nature-v1"+bytes([ordinal,index]),sha256).digest()
        nature0=int.from_bytes(entropy,"big")%24
        pid=None
        for attempt in range(24):
            candidate=pokewalker_pid(trainer_id,(nature0+attempt)%24,gender,ratio)
            if candidate is None: continue
            if (candidate==u32(original,0) and species==u16(original,8) and
                    trainer_id==u32(original,0xC)):
                continue
            pid=candidate
            break
        if pid is None:
            raise ValueError("no supported captured PID; entire walk remains active")
        record=bytearray(136)
        struct.pack_into("<IHHII",record,0,pid,0,0, species|(held<<16),trainer_id)
        struct.pack_into("<I",record,0x10,experience(personal_table()[species][2],level))
        record[0x14]=friendship
        record[0x15]=a2 if a2 and pid&1 else a1
        record[0x17]=ENGLISH
        moves=e["moves"]
        if len(moves)!=4 or not moves[0] or any(m and m not in pp for m in moves):
            raise ValueError("unverified native captured moves")
        struct.pack_into("<4H",record,0x28,*moves)
        record[0x30:0x34]=bytes(pp.get(m,0) for m in moves)
        # Native initial level-up PP is not cleared when the encounter
        # overwrites its fourth move with zero. Verified from native
        # learnsets and independent PKHeX stock encounter implementation.
        if (species,level) in ((25,10),(74,8)) and not moves[3]:
            record[0x33]=20
        struct.pack_into("<I",record,0x38,iv32)
        record[0x40]=gender<<1
        struct.pack_into("<H",record,0x46,POKEWALKER_LOCATION)
        record[0x48:0x5E]=_english_name(name)
        record[0x5F]=save.general[0x80]
        record[0x68:0x78]=ot
        record[0x7B:0x7E]=bytes((context.met_date.year-2000,context.met_date.month,context.met_date.day))
        struct.pack_into("<H",record,0x80,FARAWAY_PLACE)
        record[0x83]=4
        record[0x84]=level|(save.general[0x7C]<<7)
        record[0x86]=4
        raw=encrypt_pk4(record)
        dec=decrypt_pk4(raw)
        mon=BoxMon(raw,dec,0,0)
        if (mon.species!=species or mon.level!=level or mon.egg or mon.companion()["shiny"] or
                mon.companion()["gender"]!=gender or list(mon.companion()["moves"])!=moves):
            raise ValueError("generated native capture failed read-back")
        records.append(raw)
    return records


def register_capture(general,raw):
    """Native seen/caught/gender/language and stock Shellos form registration."""
    if u32(general,DEX)!=DEX_MAGIC:
        raise ValueError("invalid native Pokédex header")
    mon=decrypt_pk4(raw)
    if mon is None:raise ValueError("empty captured native record")
    species=u16(mon,8)
    gender=(mon[0x40]>>1)&3
    form=mon[0x40]>>3
    if species not in capture_metadata()[0] or gender>2 or form!=0 or mon[0x17]!=ENGLISH:
        raise ValueError("unsupported native Pokédex capture registration")
    byte,bit=divmod(species-1,8)
    mask=1<<bit
    caught=DEX+4+byte
    seen=caught+0x40
    first=seen+0x40
    second=first+0x40
    previously_seen=bool(general[seen]&mask)
    if general[caught]&mask and not previously_seen:
        raise ValueError("native Pokédex caught without seen")
    # Native Pokedex_SetSeenGenderFlag maps genderless to zero.
    g=0 if gender==2 else gender
    def set_flag(off,value):
        general[off]=(general[off]|mask) if value else (general[off]&~mask)
    if not previously_seen:
        set_flag(first,g)
        set_flag(second,g)
    elif bool(general[first]&mask)!=bool(g):
        set_flag(second,g)
    # Shellos is the only stock encounter with a native form-order field;
    # all stock Shellos encounters are form 0. The first discovery writes
    # both low bits; if first seen form1-only, append 0 as second form.
    if species==SHELLOS:
        value=general[SHELLOS_FORM_ORDER]
        if not previously_seen:
            general[SHELLOS_FORM_ORDER]=value&~3
        elif value&3==3:
            general[SHELLOS_FORM_ORDER]=value&~2
    general[DEX_CAUGHT_LANGUAGES+species]|=1<<1  # English language index
    general[caught]|=mask
    general[seen]|=mask
