"""Fictional native save fixtures; no personal saves, ROMs, or game artwork."""
import hashlib
import itertools
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from save_handler.hgss import HGSSSave, BoxMon, decrypt_pk4, encrypt_pk4, experience, get_level
from save_handler.preview import prepare

# Independent fixture writer: physical order is the lexicographic permutation
# of logical blocks. The reader instead maps logical block to physical offset.
def text4(value, size):
    codes = [0x12B+ord(c)-ord("A") for c in value]
    return struct.pack("<"+"H"*(size//2), *(codes+[0xFFFF]*(size//2-len(codes))))


def pk4(pid, species=25, egg=False, form=0, gender=1, held_item=149, ability=9):
    plain = bytearray(136)
    struct.pack_into("<I", plain, 0, pid)
    struct.pack_into("<HHHHI", plain, 8, species, held_item, 123, 456, 15625)
    plain[0x14:0x1E] = bytes([91, ability, 0, 2, 1, 2, 3, 4, 5, 6])
    struct.pack_into("<4H", plain, 0x28, 84, 86, 98, 0)
    iv = sum((i+10) << (5*i) for i in range(6)) | ((1<<30) if egg else 0)
    struct.pack_into("<I", plain, 0x38, iv)
    plain[0x40] = (form<<3) | (gender<<1)
    plain[0x48:0x5E] = text4("PIKA", 22)
    plain[0x5F] = 7
    plain[0x68:0x78] = text4("ISAAC", 16)
    checksum = sum(struct.unpack("<64H", plain[8:])) % 65536
    struct.pack_into("<H", plain, 6, checksum)
    order = list(itertools.permutations(range(4)))[((pid>>13)&31)%24]
    payload = b"".join(plain[8+32*i:8+32*(i+1)] for i in order)
    seed = checksum
    encrypted = bytearray()
    for word in struct.unpack("<64H", payload):
        seed = (1103515245 * seed + 24691) % (1<<32)
        encrypted += struct.pack("<H", word ^ (seed//65536))
    return bytes(plain), bytes(plain[:8] + encrypted)


def crc_fixture(data):
    # Independent bitwise implementation of native CRC-16/CCITT-FALSE.
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc<<1)^0x1021) & 0xFFFF if crc&0x8000 else (crc<<1)&0xFFFF
    return crc


def finish(data, offset, length, counter, chunk):
    end = offset + length
    footer = struct.pack("<IIIHH", counter, length, 0x20060623, chunk,
                         crc_fixture(data[offset:end-16]))
    data[end-16:end] = footer


def fixture():
    data = bytearray(0x80000)
    for sector, count in ((0, 2), (1, 3)):
        start = sector*0x40000
        data[start+0x64:start+0x74] = text4("ISAAC" if sector else "OLDER", 16)
        struct.pack_into("<HH", data, start+0x74, 123, 456)
        data[start+0x7C:start+0x7E] = bytes((0, 2))
        data[start+0x80] = 7 if sector else 8
        # Native Pokédex struct signature and pre-National progression.
        struct.pack_into("<I",data,start+0x12B8,0xBEEFCAFE)
        data[start+0x15EF]=0
        data[start+0x12B8+0x108:start+0x12B8+0x144]=bytes([0xFF])*60
        data[start+0x12B8+0x338:start+0x12B8+0x33F]=bytes([0xFF])*7
        struct.pack_into("<III", data, start+0xE704, 123456, 42, (1<<0)|(1<<1)|(1<<22))
        # Slot 1 of box 1 is an encrypted empty record; box 18 last slot occupied.
        # Encrypt an all-zero payload with seed zero, matching ZeroBoxMonData.
        blank = bytearray(136)
        seed = 0
        for i in range(8, 136, 2):
            seed=(seed*1103515245+24691)%(1<<32)
            struct.pack_into("<H", blank, i, seed>>16)
        data[start+0xF700:start+0xF700+136] = blank
        _, mon = pk4((19<<13)+sector)
        offset = start+0xF700+17*0x1000+29*136
        data[offset:offset+136] = mon
        _, egg = pk4(3<<13, egg=True)
        data[start+0xF700+136:start+0xF700+272] = egg
        finish(data, start, 0xF628, count, 0)
        finish(data, start+0xF700, 0x12310, count, 1)
    return data


class HGSSSaveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = bytes(fixture())

    def test_all_32_native_shuffles(self):
        for i in range(32):
            plain, encrypted = pk4((i<<13)+7)
            self.assertEqual(decrypt_pk4(encrypted), plain)
            self.assertEqual(encrypt_pk4(plain), encrypted)
        _, malformed = pk4(3<<13)
        broken = bytearray(malformed)
        broken[-1] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decrypt_pk4(broken)

    def test_save_read(self):
        save = HGSSSave(self.raw)
        self.assertEqual((save.sector, save.counter), (1, 3))
        self.assertEqual(save.trainer["name"], "ISAAC")
        self.assertEqual(save.trainer["game"], "HeartGold")
        self.assertEqual(save.walker["unlocked_routes"], [0, 1, 22])
        self.assertEqual(save.walker["watts"], 42)
        self.assertIsNone(save.mon(1, 1))
        self.assertTrue(save.mon(1, 2).egg)
        mon = save.mon(18, 30)
        self.assertEqual(mon.raw, self.raw[0x40000+0xF700+17*0x1000+29*136:
                                          0x40000+0xF700+17*0x1000+30*136])
        result = mon.inspect()
        self.assertEqual((result["species"], result["name"], result["level"]), (25, "PIKA", 25))
        self.assertEqual(result["types"], [13, 13])
        self.assertEqual(result["ivs"], [10, 11, 12, 13, 14, 15])
        self.assertEqual(result["evs"], [1, 2, 3, 4, 5, 6])
        self.assertEqual(result["moves"], [84, 86, 98, 0])
        self.assertEqual(len(save.inspect()["pokemon"]), 2)
        self.assertEqual(save.inspect()["invalid_slots"], [])
        self.assertEqual(save.data, self.raw)

    def test_recovery_and_conflicting_halves(self):
        broken = bytearray(self.raw)
        broken[0x40000+0xF700+100] ^= 1
        save = HGSSSave(broken)
        self.assertEqual(save.sector, 0)
        self.assertEqual(save.trainer["game"], "SoulSilver")
        # Opposite-half general/box CRCs alone are not a coherent in-game
        # snapshot. Do not synthesize a mixed trainer/PC from mismatched saves.
        broken[42] ^= 1
        with self.assertRaisesRegex(ValueError, "no coherent"):
            HGSSSave(broken)
        broken = bytearray(self.raw)
        # Simulate interrupted save with valid CRC but mismatched native count.
        struct.pack_into("<I", broken, 0x40000+0xF700+0x12310-16, 4)
        self.assertEqual(HGSSSave(broken).sector, 0)
        with self.assertRaises(ValueError):
            HGSSSave(self.raw[:-1])
        with self.assertRaises(ValueError):
            HGSSSave(bytes(0x80000))

    def test_generation_four_form_types(self):
        for species, form, item, ability, expected in (
            (413,1,0,9,(6,4)), (413,2,0,9,(6,8)),
            (479,1,0,9,(13,7)), (492,1,0,9,(12,2)),
            (493,0,300,121,(13,13)), (493,10,0,121,(0,0)),
        ):
            plain, raw = pk4(15<<13, species=species, form=form, held_item=item, ability=ability)
            mon = BoxMon(raw,decrypt_pk4(raw),1,1)
            self.assertEqual(mon.types, expected)

    def test_experience_boundaries(self):
        for growth, maximum in (("medium_fast",1000000), ("fast",800000),
                                ("slow",1250000), ("medium_slow",1059860),
                                ("erratic",600000), ("fluctuating",1640000)):
            self.assertEqual(experience(growth, 100), maximum)
            for level in range(2, 101):
                self.assertEqual(get_level(growth, experience(growth, level)), level)
                self.assertEqual(get_level(growth, experience(growth, level)-1), level-1)

    def test_preview_and_extractor_pack(self):
        save = HGSSSave(self.raw)
        with tempfile.TemporaryDirectory() as tmp:
            pack = Path(tmp)
            for i in range(2):
                (pack/f"big{i}.txt").write_text(("3"*64+"\n")*48, encoding="ascii")
                (pack/f"small{i}.txt").write_text(("1"*32+"\n")*24, encoding="ascii")
            (pack/"background2.txt").write_text(("2"*32+"\n")*24, encoding="ascii")
            (pack/"manifest.json").write_text(json.dumps({"schema":1,"species_namespace":"national",
                "entries":[{"species":25,"gender":1,"large":["big0.txt","big1.txt"],
                            "small":["small0.txt","small1.txt"]}]}))
            (pack/"route-backgrounds.json").write_text(json.dumps({"schema":1,"catalog":"hgss",
                     "backgrounds":{"2":"background2.txt"}}))
            session = prepare(save,18,30,22,seed=0,sprite_pack=pack)
            self.assertTrue(session["host_preview"])
            self.assertEqual(session["route"]["art"], "2"*768)
            self.assertEqual(session["companion"]["art"]["large"][0], "3"*3072)
            self.assertEqual(session["companion"]["art"]["small"][1], "1"*768)
            self.assertEqual([e["minimum_steps"] for e in session["encounters"]],[7500,1500,0])
            self.assertNotIn("art",prepare(save,18,30,22,seed=0)["companion"])
            with self.assertRaisesRegex(ValueError,"locked"):
                prepare(save,18,30,26,seed=0)
            with self.assertRaisesRegex(ValueError,"egg"):
                prepare(save,1,2,0,seed=0)
            with self.assertRaisesRegex(ValueError,"empty"):
                prepare(save,1,1,0,seed=0)
            # CLI round trip and byte-identical original save.
            path=pack/"fictional.sav"
            path.write_bytes(self.raw)
            out=pack/"session.json"
            cmd=[sys.executable,str(ROOT/"tools/hgss_save.py"),"preview",str(path),
                 "--box","18","--slot","30","--course","22","--seed","0",
                 "--sprite-pack",str(pack),"--out",str(out)]
            before=hashlib.sha256(path.read_bytes()).digest()
            run=subprocess.run(cmd,capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stderr)
            self.assertEqual(json.loads(out.read_text()),session)
            self.assertEqual(hashlib.sha256(path.read_bytes()).digest(),before)
            self.assertNotEqual(subprocess.run(cmd,capture_output=True).returncode,0)
            inspected=subprocess.run([sys.executable,str(ROOT/"tools/hgss_save.py"),"inspect",
                                      str(path),"--json"],capture_output=True,text=True,check=True)
            self.assertEqual(json.loads(inspected.stdout)["courses"][-1]["id"],22)
            # On CI, send the actual CLI output through the real C++ desktop
            # renderer, rather than merely validating JSON on the host side.
            executable = os.environ.get("OPENWALKER_SMOKE_EXE")
            if executable:
                snap = pack/"preview.bmp"
                launch = subprocess.run([executable,"--session",str(out),"--steps","1000",
                                         "--snapshot",str(snap)],
                                        env={**os.environ,"SDL_VIDEODRIVER":"dummy","SDL_AUDIODRIVER":"dummy"},
                                        capture_output=True,text=True,timeout=30)
                self.assertEqual(launch.returncode,0,launch.stderr)
                self.assertGreater(snap.stat().st_size, 54)
        # Existing native companion blocks preview rather than pretending to transfer.
        modified=bytearray(self.raw)
        modified[0x40000+0xE5E0]=1
        finish(modified,0x40000,0xF628,3,0)
        with self.assertRaisesRegex(ValueError,"outgoing companion"):
            prepare(HGSSSave(modified),18,30,22,seed=0)


if __name__=="__main__":
    unittest.main()
