"""Native HGSS no-capture rewards, pure generated-fixture/copy transforms.

The caller must verify a durable transfer binding and publish the complete
image atomically. No live save, cartridge or communication API is here.
"""
from collections import Counter
import csv
import hmac
from functools import lru_cache
from pathlib import Path
import struct

from .hgss import BoxMon, decrypt_pk4, encrypt_pk4, experience, get_level, personal_table, u16, u32

ITEM_METADATA = Path(__file__).resolve().parents[2] / "content/hgss/metadata/items.csv"
BAG = 0x644
# Pocket layout from native Bag struct, verified against PlayerBag4HGSS.
POCKETS = {
    "items": (0x000,165), "key_items": (0x294,50),
    "tmhms": (0x35C,101), "mail": (0x4F0,12),
    "medicine": (0x520,40), "berries": (0x5C0,64),
    "balls": (0x6C0,24), "battle_items": (0x720,30),
}
LIFETIME_STEPS = 0xE704
CUMULATIVE_WATTS = 0xE708
UNLOCKED_COURSES = 0xE70C
COUNTER_LIMIT = 9_999_999
DEX = 0x12B8
NATIONAL_DEX = DEX+0x337
DEX_MAGIC = 0xBEEFCAFE
SOOTHE_BELL = 218
LUXURY_BALL = 11
FARAWAY_PLACE = 3002
FRIENDSHIP_STEP_INTERVAL = 128


@lru_cache(maxsize=1)
def item_metadata():
    """Pinned factual field-pocket mapping; stock walker reward allow-list."""
    table={}
    with ITEM_METADATA.open(newline="",encoding="ascii") as f:
        for row in csv.DictReader(f):
            item=int(row["item"])
            pocket=row["pocket"]
            reward=row["walker_reward"]
            if item in table or not 1<=item<=536 or pocket not in POCKETS or reward not in ("0","1"):
                raise ValueError("invalid HGSS item metadata")
            table[item]=(pocket,reward=="1")
    if len(table)!=513 or sum(reward for _,reward in table.values())!=156:
        raise ValueError("incomplete HGSS item metadata")
    return table


def stack_cap(item,pocket):
    if pocket=="key_items" or 420<=item<=427:  # unique key items and HMs
        return 1
    return 99 if pocket=="tmhms" else 999


def _read_pocket(general,pocket,table):
    rel,n=POCKETS[pocket]
    offset=BAG+rel
    slots=[]
    seen=set()
    for i in range(n):
        item,count=struct.unpack_from("<HH",general,offset+4*i)
        if item==0 and count==0:
            slots.append((0,0))
            continue
        meta=table.get(item)
        if (meta is None or meta[0]!=pocket or item in seen or
                not 1<=count<=stack_cap(item,pocket)):
            raise ValueError(f"invalid or duplicate native bag stack in {pocket}")
        seen.add(item)
        slots.append((item,count))
    return offset,slots


def apply_bag_rewards(general,items):
    """All touched pockets preflight before altering the bytearray.

    HGSS has one stack per item. Ordinary unsorted pockets retain their
    ordering; TM/HM and berries are sorted by ID with empty slots at the
    end, matching native Bag_AddItem. Other pockets are untouched.
    """
    if not items:
        return
    table=item_metadata()
    if any(type(item) is not int for item in items):
        raise ValueError("invalid item reward ID")
    additions=Counter(items)
    pockets={}
    for item,count in additions.items():
        if type(item) is not int or item not in table or not table[item][1]:
            raise ValueError(f"item {item} is not a verified stock HGSS walker reward")
        pocket=table[item][0]
        pockets.setdefault(pocket,[]).append((item,count))
    plans=[]
    for pocket,rewards in pockets.items():
        offset,slots=_read_pocket(general,pocket,table)
        for item,count in rewards:
            index=next((i for i,(old,_) in enumerate(slots) if old==item),None)
            if index is None:
                index=next((i for i,pair in enumerate(slots) if pair==(0,0)),None)
            if index is None:
                raise ValueError(f"not enough bag capacity in {pocket}")
            qty=slots[index][1]+count
            if qty>stack_cap(item,pocket):
                raise ValueError(f"not enough bag capacity for item {item} stack")
            slots[index]=(item,qty)
        if pocket in ("tmhms","berries"):
            slots.sort(key=lambda pair:(pair[1]==0,pair[0]))
        plans.append((offset,b"".join(struct.pack("<HH",i,n) for i,n in slots)))
    for offset,data in plans:
        general[offset:offset+len(data)]=data


def _friendship_after_level(friendship,plain):
    # Native MonApplyFriendshipMod(GROW_LEVEL, location 8) is called for the
    # original single-level stroll. Apply once per actual level gained under
    # OpenWalker's explicitly expanded (uncapped) stroll XP rule.
    increment=5 if friendship<100 else 3 if friendship<200 else 2
    if plain[0x83]==LUXURY_BALL:  # native MON_DATA_DP_POKEBALL
        increment+=1
    egg_location=u16(plain,0x7E)
    extended=u16(plain,0x44)
    if egg_location==FARAWAY_PLACE and extended:
        egg_location=extended
    if egg_location==8:  # native overlay passes location 8
        increment+=1
    if u16(plain,0xA)==SOOTHE_BELL:
        increment=increment*150//100
    return min(255,friendship+increment)


def walking_friendship(friendship, plain, steps, seed):
    """HGSS field-walking reward adapted to accepted real steps.

    The field grants one point (all friendship tiers) on a 50% roll at
    every 128 steps. Luxury Ball adds one; Soothe Bell multiplies by 1.5,
    rounded down. A real-world walk has no in-game map section, so does
    not grant the native same-location bonus.

    Use independent domain-separated rolls from a host-derived walk seed.
    Replaying or reloading the same walk always produces identical rolls.
    """
    if type(seed) is not bytes or len(seed)!=32:
        raise ValueError("invalid walking friendship seed")
    if type(steps) is not int or not 0<=steps<=COUNTER_LIMIT:
        raise ValueError("invalid stroll step count")
    increment=1+(plain[0x83]==LUXURY_BALL)
    if u16(plain,0xA)==SOOTHE_BELL:
        increment=increment*150//100
    for index in range(steps//FRIENDSHIP_STEP_INTERVAL):
        if friendship>=255:
            break
        draw=hmac.digest(seed,index.to_bytes(4,"little"),"sha256")
        if draw[0]&1==0:
            friendship=min(255,friendship+increment)
    return friendship


def companion_rewards(raw,steps,*,uncapped_walking_xp=False,walking_friendship_seed=None):
    """Preserve all native PK4 fields except XP, friendship and checksum."""
    if type(steps) is not int or not 0<=steps<=COUNTER_LIMIT:
        raise ValueError("invalid stroll step count")
    if type(uncapped_walking_xp) is not bool:
        raise ValueError("invalid walking XP rule")
    decoded=decrypt_pk4(raw)
    if decoded is None:
        raise ValueError("empty outgoing PK4")
    mon=BoxMon(raw,decoded,0,0)
    if mon.egg or mon.species not in personal_table():
        raise ValueError("invalid outgoing companion")
    growth=personal_table()[mon.species][2]
    start_exp=u32(decoded,0x10)
    old_level=get_level(growth,start_exp)
    # Native ov112_021EE8BC caps the accepted XP at the exact next-level
    # threshold, not the final XP before a second level. Level 100 gains none.
    # The explicitly selected enhancement alone lifts this per-walk cap.
    cap=experience(growth,100 if uncapped_walking_xp else min(100,old_level+1))
    new_exp=min(cap,start_exp+steps)
    new_level=get_level(growth,new_exp)
    friendship=decoded[0x14]
    for _ in range(new_level-old_level):
        friendship=_friendship_after_level(friendship,decoded)
    # Native ov112_021EE970 grants one extra point once per >=5000-step
    # stroll, without held-item/ball multipliers and even at level 100.
    if walking_friendship_seed is not None:
        # Enhanced field-style walking replaces the one-time stroll bonus;
        # level-up friendship remains independent in both modes.
        friendship=walking_friendship(friendship,decoded,steps,walking_friendship_seed)
    elif steps>=5000:
        friendship=min(255,friendship+1)
    if new_exp==start_exp and friendship==decoded[0x14]:
        return raw
    plain=bytearray(decoded)
    struct.pack_into("<I",plain,0x10,new_exp)
    plain[0x14]=friendship
    return encrypt_pk4(plain)


def apply_native_progress(general,steps,watts):
    if (type(steps) is not int or not 0<=steps<=COUNTER_LIMIT or
            type(watts) is not int or not 0<=watts<=9999):
        raise ValueError("invalid walk reward counters")
    old_steps,old_watts=struct.unpack_from("<II",general,LIFETIME_STEPS)
    if old_steps>COUNTER_LIMIT or old_watts>COUNTER_LIMIT:
        raise ValueError("native walker counters exceed their cap")
    if u32(general,DEX)!=DEX_MAGIC or general[NATIONAL_DEX] not in (0,1):
        raise ValueError("invalid native Pokédex header/progression flag")
    new_steps=min(COUNTER_LIMIT,old_steps+steps)
    new_watts=min(COUNTER_LIMIT,old_watts+watts)
    # Native overlay unlocks at most ONE eligible locked ordinary course
    # per return, scanning 0..7 or 0..19 depending on the actual Pokédex
    # flag (not just the duplicate trainer-profile progress bit).
    from .preview import route_catalog
    catalog=route_catalog()
    flags=u32(general,UNLOCKED_COURSES)
    limit=20 if general[NATIONAL_DEX] else 8
    for i in range(limit):
        route=catalog[i][1]
        if route["unlock_kind"] not in ("Initial","Watts","NationalDexWatts"):
            raise ValueError("invalid ordinary HGSS course unlock metadata")
        if not flags&(1<<i) and route["unlock_watts"]<=new_watts:
            flags|=1<<i
            break
    struct.pack_into("<II",general,LIFETIME_STEPS,new_steps,new_watts)
    struct.pack_into("<I",general,UNLOCKED_COURSES,flags)
