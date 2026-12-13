"""EXPERIMENTAL native HGSS save image mutations, for generated fixtures only.

No live cartridge, emulator save or overwrite API. Each transformation
returns a new byte string and verifies both native chunks with HGSSSave.
"""
from hashlib import sha256
import struct

from .hgss import (
    HGSSSave, SAVE_SIZE, SECTOR, GENERAL_SIZE, STORAGE_START, STORAGE_SIZE,
    FOOTER_SIZE, PK4_SIZE, BOX_COUNT, BOX_SLOTS, BOX_STRIDE, WALKER,
    crc, crypt_payload, decrypt_pk4, u16, u32,
)

OUTGOING = WALKER + 4
COURSE = 0xE6D4
MODIFIED_BOXES = 0x12004


def digest(data):
    return sha256(data).hexdigest()


def trainer_identity(save):
    """Raw stable trainer name/IDs/gender/language/game, not lossy LCD text."""
    g = save.general
    return digest(g[0x64:0x78] + g[0x7C:0x7E] + g[0x80:0x81])


def original_identity(raw):
    mon = decrypt_pk4(raw)
    if mon is None:
        raise ValueError("native outgoing Pokémon is empty")
    # PID, OT ID32 and species; detects a conflicting clone even if edited.
    return mon[:4] + mon[8:10] + mon[12:16]


def box_offset(box, slot):
    if type(box) is not int or type(slot) is not int or not 1 <= box <= BOX_COUNT or not 1 <= slot <= BOX_SLOTS:
        raise ValueError("invalid PC box/slot")
    return (box-1)*BOX_STRIDE + (slot-1)*PK4_SIZE


def occupied_slots(save, identity=None):
    """Fail closed on a corrupt slot; never assume it is empty."""
    for box in range(1, BOX_COUNT+1):
        for slot in range(1, BOX_SLOTS+1):
            mon = save.mon(box, slot)
            if mon is not None and (identity is None or original_identity(mon.raw) == identity):
                yield box, slot


def _publish_image(save, general, storage, boxes):
    # Original HGSS writes the next counter to the opposite flash sector.
    # Copy both active chunks in full so any older stale boxes are replaced.
    # Keep all other bytes, including the previous coherent sector and
    # independent Hall of Fame/other records; mark touched PC box dirty so
    # the game's next incremental save copies it back to the other sector.
    flags=u32(storage,MODIFIED_BOXES)
    for box in boxes:
        if not 1<=box<=BOX_COUNT:raise ValueError("invalid modified PC box")
        flags|=1<<(box-1)
    struct.pack_into("<I",storage,MODIFIED_BOXES,flags)
    target = 1-save.sector
    count = (save.counter+1)&0xFFFFFFFF
    image = bytearray(save.data)
    for idx, start, length, data in (
        (0, 0, GENERAL_SIZE, general),
        (1, STORAGE_START, STORAGE_SIZE, storage),
    ):
        if len(data) != length:
            raise ValueError("native chunk length changed")
        magic = u32(data, length-8)
        struct.pack_into("<IIIHH", data, length-FOOTER_SIZE,
                         count, length, magic, idx, crc(data[:-FOOTER_SIZE]))
        off = target*SECTOR+start
        image[off:off+length] = data
    rewritten = HGSSSave(bytes(image))
    if len(image) != SAVE_SIZE or rewritten.sector != target or rewritten.counter != count:
        raise ValueError("generated save failed native sector verification")
    if rewritten.general != general or rewritten.storage != storage:
        raise ValueError("generated save native chunks differ")
    if trainer_identity(rewritten) != trainer_identity(save):
        raise ValueError("generated save changed trainer identity")
    return rewritten


def stage_native_departure(save, box, slot, course):
    """Move the exact encrypted boxed record to the outgoing native slot."""
    w = save.walker
    if w["state"] not in (0,1) or w["native_companion_present"]:
        raise ValueError("native Pokéwalker already outgoing or in unknown state")
    if type(course) is not int or course not in w["unlocked_routes"]:
        raise ValueError("course is not unlocked")
    off = box_offset(box,slot)
    mon = save.mon(box,slot)
    if mon is None or mon.egg:
        raise ValueError("empty slot or egg")
    if list(occupied_slots(save, original_identity(mon.raw))) != [(box,slot)]:
        raise ValueError("selected Pokémon identity is duplicated in the PC")
    general,storage = bytearray(save.general),bytearray(save.storage)
    struct.pack_into("<HH",general,WALKER,2,box-1)
    general[OUTGOING:OUTGOING+PK4_SIZE] = mon.raw
    struct.pack_into("<H",general,COURSE,course)
    # Native ZeroBoxMonData encrypts the all-zero payload with checksum 0.
    storage[off:off+PK4_SIZE] = bytes(8)+crypt_payload(bytes(128),0)
    changed = _publish_image(save,general,storage,[box])
    if changed.mon(box,slot) is not None or changed.general[OUTGOING:OUTGOING+PK4_SIZE] != mon.raw:
        raise ValueError("outbound Pokémon ownership verification failed")
    return changed


def verify_native_return(save, expected_trainer, expected_pk4, course, original_box):
    if trainer_identity(save) != expected_trainer:
        raise ValueError("wrong trainer/game")
    if (save.walker["state"] != 2 or save.walker["course"] != course or
            save.walker["original_box"] != original_box-1):
        raise ValueError("native outgoing walk does not match")
    raw = save.general[OUTGOING:OUTGOING+PK4_SIZE]
    if raw != expected_pk4:
        raise ValueError("native outgoing Pokémon differs from departure")
    if list(occupied_slots(save, original_identity(raw))):
        raise ValueError("outgoing Pokémon already exists in the PC")


def return_native_fixture(save, *, expected_trainer, expected_pk4, course,
                          original_box, original_slot, prior_state, prior_box, prior_course,
                          total_steps=0,watts=0,items=(),friend_gifts=(),captures=(),capture_context=None, recovery=False,
                          uncapped_walking_xp=False,walking_friendship_seed=None):
    """Experimental captured and companion return; one indivisible image."""
    from .reward_fixture import companion_rewards, apply_bag_rewards, apply_native_progress
    from .capture_fixture import make_captures, register_capture
    if len(items)>3 or len(friend_gifts)>10 or len(captures)>3:
        raise ValueError("walk inventory exceeds native reward capacity")
    verify_native_return(save,expected_trainer,expected_pk4,course,original_box)
    # Prefer the departed slot, then scan the original box and following
    # boxes, reserving all required PC slots (companion plus catches).
    choices=[(original_box,original_slot)]
    choices.extend((1+((original_box-1+b)%BOX_COUNT),s)
                   for b in range(BOX_COUNT) for s in range(1,BOX_SLOTS+1)
                   if (1+((original_box-1+b)%BOX_COUNT),s)!=(original_box,original_slot))
    targets=[]
    for b,s in choices:
        if save.mon(b,s) is None:
            targets.append((b,s))
            if len(targets)==1+len(captures):break
    if len(targets)!=1+len(captures):
        raise ValueError("not enough PC box capacity for companion and captures; entire walk remains active")
    if prior_state not in (0,1):
        raise ValueError("invalid stored prior walker state")
    general,storage=bytearray(save.general),bytearray(save.storage)
    # Private copy only: capacity, legality or identity failure aborts this
    # whole operation before the pending image can be staged or published.
    if recovery and (total_steps or watts or items or friend_gifts or captures or walking_friendship_seed is not None):
        raise ValueError("recovery cannot grant walk rewards")
    returned_pk4=expected_pk4 if recovery else companion_rewards(
        expected_pk4,total_steps,uncapped_walking_xp=uncapped_walking_xp,
        walking_friendship_seed=walking_friendship_seed)
    captured=make_captures(save,course,captures,capture_context,expected_pk4)
    if captured:
        existing={save.mon(b,s).raw for b,s in occupied_slots(save)}
        new=set()
        for raw in captured:
            # Duplicate PIDs with different IVs are possible in the native
            # walker algorithm. Refuse exact encoded record collisions,
            # not merely identical species/PID/OT among separate catches.
            if raw in existing or raw in new or raw==returned_pk4:
                raise ValueError("captured record would duplicate an existing Pokémon; entire walk remains active")
            new.add(raw)
            register_capture(general,raw)
    if not recovery:
        apply_bag_rewards(general,tuple(items)+tuple(friend_gifts))
        apply_native_progress(general,total_steps,watts)
    struct.pack_into("<HH",general,WALKER,prior_state,prior_box)
    general[OUTGOING:OUTGOING+PK4_SIZE]=bytes(PK4_SIZE)
    struct.pack_into("<H",general,COURSE,prior_course)
    records=[returned_pk4,*captured]
    for (box,slot),raw in zip(targets,records):
        off=box_offset(box,slot)
        storage[off:off+PK4_SIZE]=raw
    changed=_publish_image(save,general,storage,[b for b,_ in targets])
    if changed.walker["native_companion_present"] or any(changed.mon(*pos).raw!=raw
            for pos,raw in zip(targets,records)):
        raise ValueError("return ownership verification failed")
    if list(occupied_slots(changed,original_identity(expected_pk4)))!=[targets[0]]:
        raise ValueError("return did not produce exactly one PC companion")
    return changed,targets[0],targets[1:]
