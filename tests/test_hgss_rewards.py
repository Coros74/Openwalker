"""Independent generated fixture checks for native ordinary walk rewards."""
import json
from pathlib import Path
import struct
import sys
import unittest
import glob

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from test_hgss_save import pk4, fixture
from save_handler.hgss import decrypt_pk4, encrypt_pk4, experience, u16, u32, HGSSSave
from save_handler.reward_fixture import (companion_rewards, item_metadata, apply_bag_rewards,
    apply_native_progress, BAG, POCKETS, NATIONAL_DEX, DEX, LIFETIME_STEPS, CUMULATIVE_WATTS,
    UNLOCKED_COURSES, COUNTER_LIMIT, walking_friendship)


class RewardTests(unittest.TestCase):
    def test_stock_route_items_covered(self):
        expected={i["id"] for p in (ROOT/"content/hgss/routes").glob("*.json")
                  for i in json.loads(p.read_text())["items"]}
        table=item_metadata()
        self.assertEqual(expected,{i for i,(_,reward) in table.items() if reward})
        self.assertEqual(table[17],("medicine",True))
        self.assertEqual(table[149],("berries",True))
        self.assertEqual(table[395],("tmhms",True))
        self.assertEqual(table[236],("items",True))
        self.assertEqual(table[4],("balls",True))

    def test_uncapped_xp_and_native_friendship_all_shuffles(self):
        for i in range(32):
            plain,raw=pk4((i<<13)+123)
            self.assertEqual(companion_rewards(raw,0),raw)
            new=companion_rewards(raw,5000,uncapped_walking_xp=True)
            dec=decrypt_pk4(new)
            # Pikachu starts level 25, gains two levels with 5000 steps.
            # Friendship 91 -> 96 -> 101 plus native >=5000 bonus.
            expected=bytearray(plain)
            struct.pack_into("<I",expected,0x10,20625)
            expected[0x14]=102
            self.assertEqual(dec[:6]+dec[8:],expected[:6]+expected[8:])
            self.assertEqual(u16(dec,6),sum(struct.unpack("<64H",dec[8:]))&0xffff)
            self.assertEqual(encrypt_pk4(dec),new)

    def test_luxury_soothe_egg_location_and_level_cap(self):
        p,_=pk4(6<<13,held_item=218)
        p=bytearray(p)
        p[0x14]=99
        p[0x83]=11
        struct.pack_into("<H",p,0x7E,3002)
        struct.pack_into("<H",p,0x44,8)
        raw=encrypt_pk4(p)
        decoded=decrypt_pk4(companion_rewards(raw,5000,uncapped_walking_xp=True))
        # (5+luxury+egg)*1.5=10, then (3+luxury+egg)*1.5=7, then +1.
        self.assertEqual(decoded[0x14],117)
        self.assertEqual(u32(decoded,0x10),20625)
        capped=decrypt_pk4(companion_rewards(raw,COUNTER_LIMIT,uncapped_walking_xp=True))
        self.assertEqual(u32(capped,0x10),experience("medium_fast",100))
        self.assertEqual(capped[0x14],255)
        struct.pack_into("<I",p,0x10,experience("medium_fast",100))
        p[0x14]=200
        at100=decrypt_pk4(companion_rewards(encrypt_pk4(p),4999))
        self.assertEqual(at100[0x14],200)
        at100=decrypt_pk4(companion_rewards(encrypt_pk4(p),5000))
        self.assertEqual(at100[0x14],201)
        self.assertEqual(u32(at100,0x10),1000000)

    def test_authentic_next_level_threshold_and_friendship(self):
        plain,raw=pk4(123)
        # Start level 25. Native gain caps at the exact level-26 threshold.
        remaining=experience("medium_fast",26)-u32(plain,0x10)
        for steps in (0,1,remaining-1,remaining,remaining+1,5000,COUNTER_LIMIT):
            result=decrypt_pk4(companion_rewards(raw,steps))
            self.assertEqual(u32(result,0x10),min(u32(plain,0x10)+steps,experience("medium_fast",26)))
            self.assertEqual(result[0x14],91+(5 if steps>=remaining else 0)+(1 if steps>=5000 else 0))
            expected=bytearray(plain)
            struct.pack_into("<I",expected,0x10,u32(result,0x10))
            expected[0x14]=result[0x14]
            self.assertEqual(result[:6]+result[8:],expected[:6]+expected[8:])
        # Non-threshold starting XP, all six curves, level 99 and 100.
        from save_handler.hgss import personal_table
        species_by_growth={}
        for species,metadata in personal_table().items():
            species_by_growth.setdefault(metadata[2],species)
        self.assertEqual(len(species_by_growth),6)
        for growth,species in species_by_growth.items():
            p=bytearray(plain)
            struct.pack_into("<H",p,8,species)
            for level in (5,99,100):
                start=experience(growth,level)+(3 if level<100 else 0)
                struct.pack_into("<I",p,0x10,start)
                original=encrypt_pk4(p)
                end=decrypt_pk4(companion_rewards(original,COUNTER_LIMIT))
                self.assertEqual(u32(end,0x10),experience(growth,min(level+1,100)))
                self.assertEqual(end[0x14],91+(5 if level<100 else 0)+1)
                # No new moves, evolution, or any unrelated native fields.
                self.assertEqual(end[8:10],p[8:10])
                self.assertEqual(end[0x28:0x30],p[0x28:0x30])

    def test_walking_friendship_interval_success_failure_and_cap(self):
        p,_=pk4(123)
        p=bytearray(p)
        p[0x83]=4
        struct.pack_into("<H",p,0xA,0)
        struct.pack_into("<H",p,0x7E,8)  # real-life steps cannot claim an in-game location
        seed=bytes(range(32))
        # Known deterministic test sequence: successes, successes, failure,
        # failure, successes (0,0,1,1,0) low bits from HMAC-SHA256.
        for steps,expected in ((0,91),(127,91),(128,92),(255,92),(256,93),
                               (384,93),(512,93),(640,94),(5000,109)):
            self.assertEqual(walking_friendship(91,p,steps,seed),expected)
        self.assertEqual(walking_friendship(254,p,128,seed),255)
        self.assertEqual(walking_friendship(255,p,COUNTER_LIMIT,seed),255)
        self.assertEqual(walking_friendship(0,p,COUNTER_LIMIT,seed),255)
        # Luxury Ball +1, Soothe Bell *1.5 rounded down, not a free +1.
        struct.pack_into("<H",p,0xA,218)
        self.assertEqual(walking_friendship(91,p,128,seed),92)
        p[0x83]=11
        self.assertEqual(walking_friendship(91,p,128,seed),94)
        struct.pack_into("<H",p,0xA,0)
        self.assertEqual(walking_friendship(91,p,128,seed),93)
        with self.assertRaisesRegex(ValueError,"seed"):
            walking_friendship(91,p,128,b"short")
        with self.assertRaisesRegex(ValueError,"step"):
            walking_friendship(91,p,COUNTER_LIMIT+1,seed)

    def test_walking_friendship_replaces_stroll_bonus_and_combines_with_xp(self):
        p,raw=pk4(123)
        seed=bytes(range(32))
        auth=decrypt_pk4(companion_rewards(raw,5000))
        enhanced=decrypt_pk4(companion_rewards(raw,5000,walking_friendship_seed=seed))
        combined=decrypt_pk4(companion_rewards(raw,5000,uncapped_walking_xp=True,walking_friendship_seed=seed))
        self.assertEqual((u32(auth,0x10),auth[0x14]),(17576,97))
        self.assertEqual((u32(enhanced,0x10),enhanced[0x14]),(17576,114)) # 91+5+18; no +1
        self.assertEqual((u32(combined,0x10),combined[0x14]),(20625,119)) # 91+5+5+18
        self.assertEqual(companion_rewards(raw,5000,uncapped_walking_xp=True,walking_friendship_seed=seed),encrypt_pk4(combined))
        expected=bytearray(p)
        struct.pack_into("<I",expected,0x10,20625)
        expected[0x14]=119
        self.assertEqual(combined[:6]+combined[8:],expected[:6]+expected[8:])
        # Maximum level still bonds from walking, and the original bonus is unchanged.
        p=bytearray(p)
        struct.pack_into("<I",p,0x10,experience("medium_fast",100))
        p[0x14]=251
        raw100=encrypt_pk4(p)
        at100=decrypt_pk4(companion_rewards(raw100,5000,walking_friendship_seed=seed))
        self.assertEqual((u32(at100,0x10),at100[0x14]),(1000000,255))
        self.assertEqual(decrypt_pk4(companion_rewards(raw100,5000))[0x14],252)

    def test_bag_sort_stacking_and_unrelated_bytes(self):
        g=bytearray(HGSSSave(fixture()).general)
        items=BAG+POCKETS["items"][0]
        berries=BAG+POCKETS["berries"][0]
        tms=BAG+POCKETS["tmhms"][0]
        struct.pack_into("<HHHH",g,items,87,2,83,3)
        struct.pack_into("<HHHH",g,berries,153,3,149,1)
        struct.pack_into("<HH",g,tms,395,2)
        prior=bytes(g)
        apply_bag_rewards(g,[87,236,149,152,149,334,395])
        self.assertEqual(struct.unpack_from("<6H",g,items),(87,3,83,3,236,1))
        self.assertEqual(struct.unpack_from("<6H",g,berries),(149,3,152,1,153,3))
        self.assertEqual(struct.unpack_from("<4H",g,tms),(334,1,395,3))
        spans=[(BAG+p,BAG+p+n*4) for p,n in (POCKETS[x] for x in ("items","berries","tmhms"))]
        self.assertTrue(all(a==b or any(lo<=i<hi for lo,hi in spans)
                            for i,(a,b) in enumerate(zip(g,prior))))

    def test_bag_capacity_failure_atomic_and_malformed(self):
        g=bytearray(HGSSSave(fixture()).general)
        meds=BAG+POCKETS["medicine"][0]
        struct.pack_into("<HH",g,meds,17,999)
        prior=bytes(g)
        with self.assertRaisesRegex(ValueError,"bag capacity"):
            apply_bag_rewards(g,[236,17])
        self.assertEqual(g,prior)
        tms=BAG+POCKETS["tmhms"][0]
        struct.pack_into("<HH",g,tms,395,99)
        prior=bytes(g)
        with self.assertRaisesRegex(ValueError,"bag capacity"):
            apply_bag_rewards(g,[395])
        self.assertEqual(g,prior)
        with self.assertRaisesRegex(ValueError,"not a verified stock"):
            apply_bag_rewards(g,[218])  # allowed held item, not stock dowsing reward
        self.assertEqual(g,prior)
        # Existing duplicate native item stacks are not silently repaired.
        struct.pack_into("<HHHH",g,meds,17,1,17,3)
        prior=bytes(g)
        with self.assertRaisesRegex(ValueError,"duplicate"):
            apply_bag_rewards(g,[18])
        self.assertEqual(g,prior)

    def test_native_steps_watts_and_one_unlock(self):
        g=bytearray(HGSSSave(fixture()).general)
        apply_native_progress(g,1234,999)
        self.assertEqual(u32(g,LIFETIME_STEPS),124690)
        self.assertEqual(u32(g,CUMULATIVE_WATTS),1041)
        self.assertEqual(u32(g,UNLOCKED_COURSES),3|(1<<2)|(1<<22))
        # Check the actual Pokédex flag rather than trainer profile's bit.
        struct.pack_into("<II",g,LIFETIME_STEPS,COUNTER_LIMIT-1,COUNTER_LIMIT-1)
        struct.pack_into("<I",g,UNLOCKED_COURSES,0xFF|(1<<22))
        g[0x81]|=2
        apply_native_progress(g,100,80)
        self.assertEqual(u32(g,LIFETIME_STEPS),COUNTER_LIMIT)
        self.assertEqual(u32(g,CUMULATIVE_WATTS),COUNTER_LIMIT)
        self.assertEqual(u32(g,UNLOCKED_COURSES),0xFF|(1<<22))
        g[NATIONAL_DEX]=1
        apply_native_progress(g,0,0)
        self.assertEqual(u32(g,UNLOCKED_COURSES),0x1FF|(1<<22))
        # All ordinary routes unlocked; external routes remain locked.
        struct.pack_into("<I",g,UNLOCKED_COURSES,(1<<20)-1|(1<<22))
        apply_native_progress(g,0,0)
        self.assertEqual(u32(g,UNLOCKED_COURSES),(1<<20)-1|(1<<22))
        g[DEX]=0
        prior=bytes(g)
        with self.assertRaisesRegex(ValueError,"Pokédex"):
            apply_native_progress(g,40,2)
        self.assertEqual(g,prior)


if __name__=="__main__":
    unittest.main()
