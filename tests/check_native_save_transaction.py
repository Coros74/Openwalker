"""Differential check pure native departure/recovery; no personal save access."""
from pathlib import Path
import subprocess
import sys
import tempfile
import struct
import hmac
from hashlib import sha256
from datetime import date
from test_hgss_save import fixture, finish, HGSSSave, pk4
from save_handler.capture_fixture import CaptureContext, next_seed
from save_handler.preview import route_catalog
from route_data import choose_entries
from save_handler.native_fixture import stage_native_departure, return_native_fixture, trainer_identity

def main(command):
    with tempfile.TemporaryDirectory() as d:
        root=Path(d);source=root/'source.sav'; departure=root/'departure.sav'; recovered=root/'recovered.sav';progress=root/'progress.sav'
        def call(data, box=18, slot=30, course=0, modified=None, code=0):
            for p in (departure,recovered):
                p.unlink(missing_ok=True)
            source.write_bytes(data)
            args=[*command,str(source),str(box),str(slot),str(course),str(departure),str(recovered)]
            if modified is not None:
                progress.write_bytes(modified);args.append(str(progress))
            r=subprocess.run(args,capture_output=True,text=True)
            assert r.returncode==code,(r.returncode,r.stderr)
            assert source.read_bytes()==data
            return r
        raw=bytes(fixture());ref=HGSSSave(raw);sent=stage_native_departure(ref,18,30,0)
        # Read-only native trainer party snapshot: stable body, eggs and
        # invalid party records skipped, no accidental full-save export.
        snapshot=bytearray(raw)
        base=ref.sector*0x40000
        struct.pack_into("<II",snapshot,base+0x98,6,3)
        p1, party1=pk4(8<<13,species=25)
        _, egg=pk4(9<<13,species=1,egg=True)
        _, shaymin=pk4(10<<13,species=492,form=1)
        for i,mon in enumerate((party1,egg,shaymin)):
            offset=base+0xa0+i*236
            snapshot[offset:offset+136]=mon
        finish(snapshot,base,0xf628,ref.counter,0)
        source.write_bytes(snapshot)
        card=bytes.fromhex(subprocess.check_output([*command,str(source),"trainer-snapshot"],text=True))
        assert len(card)==0x180 and source.read_bytes()==snapshot
        assert card[:4]==snapshot[base+0x74:base+0x78]
        assert struct.unpack_from("<HH4HII",card,0x30)==(25,149,84,86,98,0,123|(456<<16),8<<13)
        assert card[0x30+0x18:0x30+0x1e]==p1[0x18:0x1e]
        assert struct.unpack_from("<H",card,0x68)[0]==492
        assert card[0xa0:0xa2]==b"\x00\x00"
        w=ref.walker
        def recover(s):
            return return_native_fixture(s,expected_trainer=trainer_identity(ref),expected_pk4=ref.mon(18,30).raw,
                course=0,original_box=18,original_slot=30,prior_state=w['state'],prior_box=w['original_box'],
                prior_course=w['course'],recovery=True)[0].data
        result=call(raw)
        assert result.stdout.strip()=="25 25 13 13 149 91"
        assert departure.read_bytes()==sent.data
        assert recovered.read_bytes()==recover(sent)
        # Original slot occupied by a different monster during the walk.
        data=bytearray(sent.data); off=sent.sector*0x40000
        _, new=pk4(4<<13,species=4)
        data[off+0xf700+17*0x1000+29*136:off+0xf700+17*0x1000+30*136]=new
        finish(data,off+0xf700,0x12310,sent.counter,1)
        call(raw,modified=data)
        assert recovered.read_bytes()==recover(HGSSSave(data))
        # Do not overwrite another trainer or already-returned save.
        wrong=bytearray(sent.data);wrong[off+0x74]^=1
        finish(wrong,off,0xf628,sent.counter,0)
        call(raw,modified=wrong,code=4)
        call(raw,modified=recover(sent),code=4)
        call(raw,box=1,slot=2,code=3)
        call(raw,box=1,slot=1,code=3)
        call(raw,course=26,code=3)
        corrupt=bytearray(raw);corrupt[0x40000+0xf700+17*0x1000+29*136+8]^=1
        finish(corrupt,0x40000+0xf700,0x12310,3,1)
        call(bytes(corrupt),code=3)
        dup=bytearray(raw);dup[0x40000+0xf700:0x40000+0xf700+136]=ref.mon(18,30).raw
        finish(dup,0x40000+0xf700,0x12310,3,1)
        call(bytes(dup),code=3)
        # A registered empty return leaves the previous companion untouched
        # and transfers only new rewards. A wild join is a fourth caught
        # record, not an outgoing-slot restoration.
        for mode in ("empty","joined","wrong","occupied","invalid","stale"):
            source.write_bytes(raw)
            r=subprocess.run([*command,str(source),"18","30","0",str(departure),str(recovered),
                              mode,str(progress)],capture_output=True,text=True)
            assert r.returncode==(0 if mode in ("empty","joined") else 4),(mode,r.stderr)
            assert source.read_bytes()==raw
            if not r.returncode:
                before=HGSSSave(progress.read_bytes());after=HGSSSave(recovered.read_bytes())
                assert after.mon(18,30).raw==before.mon(18,30).raw
                assert after.walker["state"]==before.walker["state"]
                assert after.walker["steps"]==before.walker["steps"]+500
                assert after.walker["watts"]==before.walker["watts"]+9
        # Exact Trainer House layout, dense/same-trainer replacement, full
        # roster eviction, and native daily flags. All inputs are fictional.
        house, flag_base = 0xe714, 0x10c4
        def card_for(identity, level=None):
            c=bytearray(card)
            struct.pack_into("<I",c,0,identity)
            if level is not None:
                c[0x52]=level
            return bytes(c)
        def flags_general(g):
            return [(g[flag_base+(i>>3)]>>(i&7))&1 for i in range(0xaaa,0xab4)]
        def check_cards(actual, baseline, expected, flags):
            sector=HGSSSave(actual).sector*0x40000
            assert sector==HGSSSave(baseline).sector*0x40000
            a=actual[sector:sector+0xf618]
            b=baseline[sector:sector+0xf618]
            assert a[house:house+384*len(expected)]==b"".join(expected)
            assert a[house+384*len(expected):house+3840]==b[house+384*len(expected):house+3840]
            assert flags_general(a)==flags
            normalized=bytearray(actual)
            normalized[sector+house:sector+house+3840]=b[house:house+3840]
            normalized[sector+flag_base+0xaaa//8:sector+flag_base+0xab3//8+1]=b[flag_base+0xaaa//8:flag_base+0xab3//8+1]
            finish(normalized,sector,0xf628,HGSSSave(actual).counter,0)
            assert normalized==baseline
        cards=root/'cards.bin'
        invalid=bytearray(card_for(1234));invalid[0x18]=255
        raw_house=bytearray(raw)
        for i in range(10):
            raw_house[base+house+i*384:base+house+(i+1)*384]=card_for(900+i)
        for i in (0,4):
            flag=0xaaa+i
            raw_house[base+flag_base+flag//8]|=1<<(flag%8)
        finish(raw_house,base,0xf628,ref.counter,0)
        source.write_bytes(raw_house)
        args=[*command,str(source),"18","30","0",str(departure),str(recovered),
              "500","3","12","2026","12","16","0","-","17","","","0,0,0","-"]
        subprocess.run(args,check=True,capture_output=True)
        baseline=recovered.read_bytes()
        cards.write_bytes(card+bytes(invalid)+card_for(904,30)+card_for(910,42))
        subprocess.run(args+[str(cards)],check=True,capture_output=True)
        check_cards(recovered.read_bytes(),baseline,
                    [card_for(i) for i in [901,902,903,905,906,907,908,909]]+[card_for(904,30),card_for(910,42)],
                    [0]*8+[1,1])
        assert source.read_bytes()==raw_house
        source.write_bytes(raw)
        args=[*command,str(source),"18","30","0",str(departure),str(recovered),"empty",str(progress)]
        subprocess.run(args,check=True,capture_output=True)
        baseline=recovered.read_bytes()
        cards.write_bytes(bytes(invalid)+card_for(999))
        subprocess.run(args+[str(cards)],check=True,capture_output=True)
        check_cards(recovered.read_bytes(),baseline,[card_for(999)],[0]*10)
        assert source.read_bytes()==raw
        # Every stock encounter group, each possible side. Match the same
        # HMAC-derived nature start and RTC seed against the verified Python
        # reference (its independent PKHeX oracle covers all 162 entries).
        catalog=route_catalog()
        key=b"X"*32;day=date(2026,12,13)
        unlocked=bytearray(raw);struct.pack_into("<I",unlocked,0x40000+0xe70c,(1<<27)-1)
        finish(unlocked,0x40000,0xf628,3,0)
        original=HGSSSave(unlocked)
        def rewarded(course, seed, capture_indices, items, gifts, steps=9000, watts=99, uncapped=False, friendship=None, fail=False):
            departed=stage_native_departure(original,18,30,course)
            context=CaptureContext(seed,key,choose_entries(catalog[course][1],seed),day)
            starts=[int.from_bytes(hmac.new(key,b"pwx-capture-nature-v1"+bytes((n,index)),sha256).digest(),"big")%24
                    for n,index in enumerate(capture_indices)]
            starts+= [0]*(3-len(starts))
            rolls="-" if friendship is None else str(sum(hmac.digest(friendship,i.to_bytes(4,"little"),"sha256")[0]&1==0
                          for i in range(steps//128)))
            source.write_bytes(unlocked)
            args=[*command,str(source),"18","30",str(course),str(departure),str(recovered),
                  str(steps),str(watts),str(seed),str(day.year),str(day.month),str(day.day),str(int(uncapped)),rolls,
                  ",".join(map(str,items)),",".join(map(str,gifts)),",".join(map(str,capture_indices)),",".join(map(str,starts)),"-"]
            r=subprocess.run(args,capture_output=True,text=True)
            assert r.returncode==(4 if fail else 0),(course,seed,r.stderr)
            if fail:return
            expected=return_native_fixture(departed,expected_trainer=trainer_identity(original),expected_pk4=original.mon(18,30).raw,
                course=course,original_box=18,original_slot=30,prior_state=original.walker["state"],
                prior_box=original.walker["original_box"],prior_course=original.walker["course"],
                total_steps=steps,watts=watts,items=items,friend_gifts=gifts,captures=capture_indices,capture_context=context,
                uncapped_walking_xp=uncapped,walking_friendship_seed=friendship)[0]
            assert departure.read_bytes()==departed.data
            assert recovered.read_bytes()==expected.data,(course,seed)
        rewarded(0,0,[],[17,17],[149],uncapped=True,friendship=b"F"*32)
        rewarded(0,0,[],[65535],[],fail=True)
        for course in range(27):
            visited=set()
            for seed in range(86400):
                rng=seed;selection=[]
                for _ in range(3):
                    rng=next_seed(rng);selection.append((rng>>16)&1)
                if all((g,slot) in visited for g,slot in enumerate(selection)):continue
                rewarded(course,seed,[0,1,2],[catalog[course][1]["items"][-1]["id"]],[])
                visited.update(enumerate(selection))
                if len(visited)==6:break
            assert len(visited)==6
    print("Native departure, recovery, rewards and all 162 capture variants match Python reference byte for byte.")

if __name__=="__main__": main(sys.argv[1:])
