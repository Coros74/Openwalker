"""Read-only HeartGold/SoulSilver native 512 KiB save adapter.

Verify both native chunks in a coherent flash sector before reading data.
No game-save write API is exposed at this stage.
"""
from __future__ import annotations

from binascii import crc_hqx
from dataclasses import dataclass
import csv
from pathlib import Path
import struct
from functools import lru_cache

SAVE_SIZE = 0x80000
SECTOR = 0x40000
GENERAL_SIZE = 0xF628
STORAGE_START = 0xF700
STORAGE_SIZE = 0x12310
FOOTER_SIZE = 16
MAGICS = {0x20060623, 0x20070903}
PK4_SIZE = 136
BOX_COUNT = 18
BOX_SLOTS = 30
BOX_STRIDE = 0x1000
PERSONAL = Path(__file__).resolve().parents[2] / "content/hgss/metadata/species.csv"
WALKER = 0xE5DC

# Logical block A/B/C/D locations within the encrypted, shuffled payload.
# Order follows the five PID shuffle bits, not lexicographic permutations.
ORDERS = (
    "ABCD", "ABDC", "ACBD", "ADBC", "ACDB", "ADCB",
    "BACD", "BADC", "CABD", "DABC", "CADB", "DACB",
    "BCAD", "BDAC", "CBAD", "DBAC", "CDAB", "DCAB",
    "BCDA", "BDCA", "CBDA", "DBCA", "CDBA", "DCBA",
)


def u16(data, pos):
    return struct.unpack_from("<H", data, pos)[0]


def u32(data, pos):
    return struct.unpack_from("<I", data, pos)[0]


def crc(data):
    return crc_hqx(data, 0xFFFF)


def crypt_payload(data, seed):
    out = bytearray()
    for (word,) in struct.iter_unpack("<H", data):
        seed = (seed * 0x41C64E6D + 0x6073) & 0xFFFFFFFF
        out.extend(struct.pack("<H", word ^ (seed >> 16)))
    return bytes(out)


def decrypt_pk4(raw):
    if len(raw) != PK4_SIZE:
        raise ValueError("PK4 must contain exactly 136 bytes")
    if not any(raw):
        return None
    if u16(raw, 4) != 0:
        raise ValueError("PK4 has an invalid or decrypted on-disk header")
    checksum = u16(raw, 6)
    shuffled = crypt_payload(raw[8:], checksum)
    if sum(w[0] for w in struct.iter_unpack("<H", shuffled)) & 0xFFFF != checksum:
        raise ValueError("PK4 checksum mismatch")
    order = ORDERS[((u32(raw, 0) >> 13) & 31) % 24]
    # Each order lists the physical slots for the logical A,B,C,D blocks.
    body = b"".join(shuffled[(ord(c)-65)*32:(ord(c)-64)*32] for c in order)
    if u16(body, 0) == 0:
        if any(body):
            raise ValueError("empty PK4 contains unexpected data")
        return None
    return raw[:8] + body


def encrypt_pk4(plain):
    """Inverse of decrypt_pk4 for a complete nonempty native boxed record."""
    if len(plain)!=PK4_SIZE or u16(plain,4)!=0 or not u16(plain,8):
        raise ValueError("invalid decrypted boxed Pokémon")
    data=bytearray(plain)
    checksum=sum(w[0] for w in struct.iter_unpack("<H",data[8:]))&0xFFFF
    struct.pack_into("<H",data,6,checksum)
    order=ORDERS[((u32(data,0)>>13)&31)%24]
    shuffled=bytearray(128)
    for logical,physical in enumerate(order):
        off=(ord(physical)-65)*32
        shuffled[off:off+32]=data[8+logical*32:8+(logical+1)*32]
    encrypted=bytes(data[:8])+crypt_payload(shuffled,checksum)
    if decrypt_pk4(encrypted)!=data:
        raise ValueError("PK4 encryption failed native roundtrip verification")
    return encrypted


def decode_lcd(raw, fallback):
    """LCD's printable ASCII subset; unsupported glyphs become '?'.

    The original bytes remain untouched in the save. Western and fullwidth
    Latin names map directly; this is not a full Japanese/Korean text codec.
    """
    chars = []
    punctuation = {0x1: " ", 0x1DE: " ", 0x1AB: "!", 0x1AC: "?",
                   0x1AD: ",", 0x1AE: ".", 0x1B1: "/", 0x1B3: "'",
                   0x1B9: "(", 0x1BA: ")", 0x1BB: "M", 0x1BC: "F",
                   0x1BD: "+", 0x1BE: "-", 0x1C0: "#", 0x1C2: "&",
                   0x1D0: "@", 0x1E9: "_"}
    for (code,) in struct.iter_unpack("<H", raw):
        if code in (0, 0xFFFF):
            break
        for start, base, count in ((0x121, "0", 10), (0x12B, "A", 26),
                                   (0x145, "a", 26), (0xA2, "0", 10),
                                   (0xAC, "A", 26), (0xC6, "a", 26)):
            if start <= code < start + count:
                chars.append(chr(ord(base) + code - start))
                break
        else:
            chars.append(punctuation.get(code, "?"))
    return "".join(chars).strip() or fallback


@lru_cache(maxsize=1)
def personal_table():
    with PERSONAL.open(newline="", encoding="ascii") as f:
        table = {int(row["species"]): (int(row["type1"]), int(row["type2"]), row["growth"])
                 for row in csv.DictReader(f)}
    if set(table) != set(range(1, 494)):
        raise ValueError("incomplete HGSS species metadata")
    return table


def experience(growth, n):
    if n <= 1:
        return 0
    cube = n ** 3
    if growth == "medium_fast":
        return cube
    if growth == "fast":
        return 4 * cube // 5
    if growth == "slow":
        return 5 * cube // 4
    if growth == "medium_slow":
        return 6 * cube // 5 - 15*n*n + 100*n - 140
    if growth == "erratic":
        if n <= 50:
            return cube * (100-n) // 50
        if n <= 68:
            return cube * (150-n) // 100
        if n <= 98:
            return cube * ((1911-10*n)//3) // 500
        return cube * (160-n) // 100
    if growth == "fluctuating":
        if n <= 15:
            return cube * ((n+1)//3+24) // 50
        if n <= 36:
            return cube * (n+14) // 50
        return cube * (n//2+32) // 50
    raise ValueError("unsupported experience curve")


def get_level(growth, exp):
    if not 0 <= exp <= experience(growth, 100):
        raise ValueError("PK4 experience exceeds species maximum")
    return max(n for n in range(1, 101) if experience(growth, n) <= exp)


@dataclass(frozen=True)
class BoxMon:
    raw: bytes
    data: bytes
    box: int
    slot: int

    @property
    def species(self):
        return u16(self.data, 8)

    @property
    def egg(self):
        return bool(u32(self.data, 0x38) & (1 << 30))

    @property
    def form(self):
        if self.species == 493 and self.data[0x15] == 121:  # Multitype
            item = u16(self.data, 0xA)
            # Plates 298..313 have the original Gen IV type IDs in this order.
            plate_types = (10, 11, 13, 12, 15, 1, 3, 4, 2, 14, 6, 5, 7, 16, 17, 8)
            return plate_types[item-298] if 298 <= item <= 313 else 0
        return self.data[0x40] >> 3

    @property
    def types(self):
        a, b, _ = personal_table()[self.species]
        # Actual Gen IV alternate form types (Rotom's appliances remain
        # Electric/Ghost in this generation).
        if self.species == 413 and self.form in (1, 2):
            b = 4 if self.form == 1 else 8
        elif self.species == 492 and self.form == 1:
            b = 2
        elif self.species == 493 and self.data[0x15] == 121:
            a = b = self.form
        return a, b

    @property
    def level(self):
        return get_level(personal_table()[self.species][2], u32(self.data, 0x10))

    def companion(self):
        d = self.data
        return {"species": self.species,
                "name": decode_lcd(d[0x48:0x5E], f"SPECIES {self.species}"),
                "level": self.level, "held_item": u16(d, 0xA),
                "form": self.form, "gender": (d[0x40] >> 1) & 3,
                "shiny": (u16(d, 0) ^ u16(d, 2) ^ u16(d, 0xC) ^ u16(d, 0xE)) < 8,
                "moves": list(struct.unpack_from("<4H", d, 0x28)),
                "friendship": d[0x14]}

    def inspect(self):
        d = self.data
        return {**self.companion(), "box": self.box, "slot": self.slot,
                "egg": self.egg, "types": list(self.types), "pid": u32(d, 0),
                "tid": u16(d, 0xC), "sid": u16(d, 0xE),
                "experience": u32(d, 0x10), "ability": d[0x15],
                "ivs": [(u32(d, 0x38) >> (5*i)) & 31 for i in range(6)],
                "evs": list(d[0x18:0x1E]), "origin_game": d[0x5F]}


def valid_chunk(data, sector, start, size, slot):
    base = sector * SECTOR + start
    block = data[base:base+size]
    count, length, magic, index, checksum = struct.unpack_from("<IIIHH", block, size-FOOTER_SIZE)
    if length != size or magic not in MAGICS or index != slot:
        return None
    if crc(block[:-FOOTER_SIZE]) != checksum:
        return None
    return count, magic


def newer(a, b):
    if a == b:
        return False
    if a == 0 and b == 0xFFFFFFFF:
        return True
    if a == 0xFFFFFFFF and b == 0:
        return False
    return a > b


class HGSSSave:
    """Immutable native save snapshot; no mixed-sector recovery."""

    def __init__(self, data):
        if len(data) != SAVE_SIZE:
            raise ValueError("expected a raw 512 KiB HGSS save (.sav), not a save state")
        self.data = bytes(data)
        candidates = []
        self.sector_status = []
        for sector in range(2):
            general = valid_chunk(data, sector, 0, GENERAL_SIZE, 0)
            storage = valid_chunk(data, sector, STORAGE_START, STORAGE_SIZE, 1)
            coherent = general is not None and general == storage
            self.sector_status.append({"sector": sector, "general": general is not None,
                                       "storage": storage is not None, "coherent": coherent,
                                       "counter": general[0] if general else None})
            if coherent:
                candidates.append((sector, general[0]))
        if not candidates:
            raise ValueError("no coherent HGSS save sector with valid general and storage checksums")
        self.sector, self.counter = candidates[0]
        for sector, count in candidates[1:]:
            if newer(count, self.counter):
                self.sector, self.counter = sector, count
        base = self.sector * SECTOR
        self.general = self.data[base:base+GENERAL_SIZE]
        self.storage = self.data[base+STORAGE_START:base+STORAGE_START+STORAGE_SIZE]
        if self.general[0x80] not in (7, 8):
            raise ValueError("valid block layout but trainer ROM code is not HG/SS")

    @classmethod
    def read(cls, path):
        with Path(path).open("rb") as f:
            return cls(f.read(SAVE_SIZE+1))

    @property
    def trainer(self):
        g = self.general
        return {"name": decode_lcd(g[0x64:0x74], "TRAINER"),
                "tid": u16(g, 0x74), "sid": u16(g, 0x76),
                "gender": g[0x7C], "language": g[0x7D],
                "game": "HeartGold" if g[0x80] == 7 else "SoulSilver"}

    @property
    def walker(self):
        g = self.general
        return {"state": u16(g, WALKER), "original_box": u16(g, WALKER+2),
                "native_companion_present": any(g[WALKER+4:WALKER+4+PK4_SIZE]),
                "course": u16(g, 0xE6D4), "steps": u32(g, 0xE704),
                "watts": u32(g, 0xE708),
                "unlocked_routes": [i for i in range(27) if u32(g, 0xE70C) & (1<<i)]}

    def mon(self, box, slot):
        if not 1 <= box <= BOX_COUNT or not 1 <= slot <= BOX_SLOTS:
            raise ValueError("box must be 1..18 and slot 1..30")
        offset = (box-1)*BOX_STRIDE + (slot-1)*PK4_SIZE
        raw = self.storage[offset:offset+PK4_SIZE]
        data = decrypt_pk4(raw)
        if data is None:
            return None
        if not 1 <= u16(data, 8) <= 493:
            raise ValueError("PK4 species outside HGSS range")
        mon = BoxMon(raw, data, box, slot)
        # Ensure invalid experience is reported at the selected slot.
        _ = mon.level
        if (data[0x40] >> 1) & 3 == 3:
            raise ValueError("PK4 gender is invalid")
        return mon

    def inspect(self):
        mons, errors = [], []
        for box in range(1, BOX_COUNT+1):
            for slot in range(1, BOX_SLOTS+1):
                try:
                    mon = self.mon(box, slot)
                    if mon:
                        mons.append(mon.inspect())
                except ValueError as e:
                    errors.append({"box": box, "slot": slot, "error": str(e)})
        return {"trainer": self.trainer, "walker": self.walker, "sector": self.sector,
                "counter": self.counter, "sectors": self.sector_status,
                "pokemon": mons, "invalid_slots": errors}
