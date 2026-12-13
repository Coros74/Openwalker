"""Native capture fixture regression cases (no real saves)."""
from datetime import date
from pathlib import Path
import struct
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from test_hgss_save import fixture
from save_handler.hgss import HGSSSave, BoxMon, decrypt_pk4
from save_handler.capture_fixture import (CaptureContext, make_captures, register_capture,
    capture_metadata, gender_for_pid, pokewalker_pid, iv_stream, next_seed,
    DEX, SHELLOS_FORM_ORDER, DEX_CAUGHT_LANGUAGES)
from save_handler.preview import route_catalog
from route_data import choose_entries


class CaptureTests(unittest.TestCase):
    def setUp(self):
        self.s=HGSSSave(fixture())
        self.original=self.s.mon(18,30).raw
        self.catalog=route_catalog()

    def context(self,course,seed):
        return CaptureContext(seed,b"X"*32,choose_entries(self.catalog[course][1],seed),date(2026,12,13))

    def test_native_rng_and_pid_constraints(self):
        # Independent fixed inputs and arithmetic from the native LCRNG.
        state=0
        outputs=[]
        for _ in range(9):
            state=(1103515245*state+24691)%2**32
            outputs.append(state//65536)
        expected=[(outputs[i]&32767)|((outputs[i+1]&32767)*32768)
                  for i in (3,5,7)]
        self.assertEqual(list(iv_stream(0,3)),expected)
        for ratio in (0,31,63,127,191,254,255):
            genders=(0,) if ratio==0 else (1,) if ratio==254 else (2,) if ratio==255 else (0,1)
            for gender in genders:
                for id32 in (0,0xffffffff,0x01c8007b,0xff000000,0xabcd1234,*[h<<8 for h in range(256)]):
                    valid=0
                    for nature in range(24):
                        pid=pokewalker_pid(id32,nature,gender,ratio)
                        if pid is None:continue
                        valid+=1
                        self.assertEqual(pid%25,nature)
                        self.assertEqual(gender_for_pid(pid,ratio),gender)
                        self.assertGreaterEqual(((id32>>16)^(id32&65535)^(pid>>16)^(pid&65535)),8)
                    self.assertGreater(valid,0)

    def test_all_stock_routes_and_exact_selected_metadata(self):
        species_data,moves_pp=capture_metadata()
        self.assertEqual(len(species_data),118)
        self.assertEqual(len(moves_pp),213)
        for course in range(27):
            slots=set()
            for seed in range(86400):
                state=seed
                selection=[]
                for _ in range(3):state=next_seed(state);selection.append((state>>16)&1)
                if all((g,slot) in slots for g,slot in enumerate(selection)):continue
                context=self.context(course,seed)
                raws=make_captures(self.s,course,[0,1,2],context,self.original)
                self.assertEqual(raws,make_captures(self.s,course,[0,1,2],context,self.original))
                for g,slot in enumerate(selection):
                    p=decrypt_pk4(raws[g])
                    mon=BoxMon(raws[g],p,0,0)
                    e=context.encounters[g]
                    self.assertEqual((mon.species,mon.level),(e["species"],e["level"]))
                    self.assertEqual(mon.companion()["moves"],e["moves"])
                    self.assertFalse(mon.companion()["shiny"])
                    self.assertEqual(mon.companion()["held_item"],e["held_item"])
                    self.assertEqual(p[0x7B:0x7E],bytes([26,12,13]))
                    self.assertEqual(struct.unpack_from("<HH",p,12),(123,456))
                    if e["species"]==120:
                        self.assertEqual(mon.companion()["gender"],2)
                    if (e["species"],e["level"]) in ((25,10),(74,8)) and not e["moves"][3]:
                        self.assertEqual(p[0x33],20)
                    slots.add((g,slot))
                if len(slots)==6:break
            self.assertEqual(len(slots),6)

    def test_shellos_form_order_and_seen_language(self):
        # Stock Shellos in course 16 (White Lake) or 17 (Stormy Beach);
        # locate exact selected Shellos by canonical metadata.
        raw=None
        for course in range(27):
            for seed in range(24):
                context=self.context(course,seed)
                for i,e in enumerate(context.encounters):
                    if e["species"]==422:
                        raw=make_captures(self.s,course,[i],context,self.original)[0]
                        break
                if raw:break
            if raw:break
        self.assertIsNotNone(raw)
        general=bytearray(self.s.general)
        byte,bit=divmod(421,8);mask=1<<bit
        seen=DEX+4+0x40+byte
        caught=seen-0x40
        first=seen+0x40
        second=first+0x40
        # Prior male Shellos, form 1 only; preserve that discovery.
        general[seen]|=mask
        general[first]&=~mask
        general[second]&=~mask
        general[SHELLOS_FORM_ORDER]=0xff
        register_capture(general,raw)
        self.assertEqual(general[SHELLOS_FORM_ORDER],0xfd)
        self.assertTrue(general[caught]&mask)
        self.assertFalse(general[first]&mask)
        self.assertTrue(general[second]&mask)
        self.assertTrue(general[DEX_CAUGHT_LANGUAGES+422]&2)
        old=bytes(general)
        register_capture(general,raw)
        self.assertEqual(bytes(general),old)

    def test_modified_seed_selection_rejected(self):
        ctx=self.context(22,0)
        ctx.encounters[0]["held_item"]=999
        with self.assertRaisesRegex(ValueError,"seeded stock"):
            make_captures(self.s,22,[0],ctx,self.original)


if __name__=="__main__":unittest.main()
