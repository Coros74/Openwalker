"""Compare already-built native/JNI preview to the reference on fiction-only saves."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from test_hgss_save import fixture, finish, pk4, HGSSSave
from save_handler.hgss import encrypt_pk4, experience, personal_table
from save_handler.preview import route_catalog


def cases():
    normal = fixture()
    yield "newest", normal
    damaged = bytearray(normal)
    damaged[0x40000 + 0xF700 + 32] ^= 1
    yield "older-coherent", damaged

    varied = bytearray(normal)
    base = 0x40000
    struct.pack_into("<H", varied, base + 0xE5DC, 2)
    varied[base + 0xE5DC + 4] = 1
    for offset, species in enumerate(range(1, 494)):
        # All 493 growth curves and all nonempty shuffle orders.
        pid = ((offset % 32) << 13) | (123 ^ 456 if offset % 2 else 0)
        plain, _ = pk4(pid, species=species, egg=offset % 13 == 0,
                       form=offset % 5, gender=offset % 3,
                       held_item=308, ability=121 if species == 493 else 9)
        mon = bytearray(plain)
        exp = experience(personal_table()[species][2], 1 + offset % 100)
        struct.pack_into("<I", mon, 0x10, exp)
        at = base + 0xF700 + (offset // 30) * 0x1000 + offset % 30 * 136
        varied[at:at + 136] = encrypt_pk4(mon)
    varied[base + 0xF700 + 8] ^= 1  # Individually corrupt, coherent containing sector.
    finish(varied, base, 0xF628, 0, 0)
    finish(varied, base + 0xF700, 0x12310, 0, 1)
    finish(varied, 0, 0xF628, 0xffffffff, 0)
    finish(varied, 0xF700, 0x12310, 0xffffffff, 1)
    yield "dense-rollover-corrupt-slot-and-outgoing", varied

    wrong_game = bytearray(normal)
    wrong_game[base + 0x80] = 6
    finish(wrong_game, base, 0xF628, 3, 0)
    yield "wrong-game", wrong_game
    yield "too-long", normal + b"\x00"
    yield "too-short", normal[:-1]
    yield "no-valid-sector", bytearray(len(normal))


def main(command):
    with TemporaryDirectory() as tmp:
        for name, data in cases():
            file = Path(tmp) / (name + ".sav")
            file.write_bytes(data)
            before = hashlib.sha256(data).digest()
            actual = json.loads(subprocess.check_output([*command, str(file)], encoding="utf-8"))
            assert hashlib.sha256(file.read_bytes()).digest() == before
            try:
                expected = HGSSSave(data).inspect()
            except ValueError:
                assert actual["ok"] is False and actual["error"], name
                continue
            assert actual["ok"], (name, actual)
            for key in ("trainer", "walker", "sector", "counter", "invalid_slots"):
                assert actual[key] == expected[key], (name, key)
            keys = ("box", "slot", "species", "name", "level", "form", "gender", "shiny", "egg")
            assert [{k: p[k] for k in keys} for p in actual["pokemon"]] == [{k: p[k] for k in keys} for p in expected["pokemon"]], name
            for mon in actual["pokemon"]:
                assert mon["species_name"] and mon["species_name"] != "Unknown species", name
                if mon["species"] == 25:
                    assert mon["species_name"] == "Pikachu", name
            assert actual["routes"] == [
                {"id": i, "name": r["name"].upper(), "background_id": r["background_id"], "description":r["description"]}
                for i, (_, r) in route_catalog().items()
            ], name
    print("Read-only HGSS preview: native and reference agree on all synthetic saves.")


if __name__ == "__main__":
    main(sys.argv[1:])
