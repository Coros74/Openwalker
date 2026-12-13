"""Generated fixtures only: transactional ownership, receipts and replay safety."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from test_hgss_save import fixture, finish, pk4
from save_handler.hgss import HGSSSave, BOX_STRIDE, PK4_SIZE, SECTOR, STORAGE_START, decrypt_pk4
from save_handler.native_fixture import OUTGOING, MODIFIED_BOXES, trainer_identity
from save_handler.source import CopySaveSource, authenticate, sha, verified
from save_handler.transfer import WalkTransfer
from save_handler.reward_fixture import BAG, POCKETS, item_metadata, LIFETIME_STEPS, CUMULATIVE_WATTS


class LoseReceipt:
    """Simulate a committed save whose acknowledgement was interrupted."""
    def __init__(self,adapter): self.adapter=adapter
    def read(self): return self.adapter.read()
    def commit(self,mutation,key):
        self.adapter.commit(mutation,key)
        raise OSError("simulated lost receipt")


class WrongReceipt:
    def __init__(self,adapter): self.adapter=adapter
    def read(self): return self.adapter.read()
    def commit(self,mutation,key):
        payload=mutation.receipt_payload()
        payload["walk_id"]="0"*32
        return authenticate(payload,key)


class TransferTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw=bytes(fixture())

    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root=Path(self.tmp.name)
        self.input=self.root/"source.sav"
        self.departed=self.root/"departed.sav"
        self.returned=self.root/"returned.sav"
        self.journal=self.root/"test.pwx-journal.json"
        self.input.write_bytes(self.raw)
        self.tx=WalkTransfer(self.journal)
        self.source=CopySaveSource(self.input,self.departed)
        self.walk=self.tx.begin(self.source,18,30,22,seed=0)
        self.original=HGSSSave(self.raw).mon(18,30).raw

    def activate(self):
        self.tx.deliver_departure(self.source)
        # Simulate restart: only the durable host journal survives.
        self.tx=WalkTransfer(self.journal)
        return self.tx.activation()

    def result(self,activation):
        binding=activation["session"]["transfer"]
        payload={"schema":1,"kind":"walk_result",
                "walk_id":binding["walk_id"],"departure_sha256":binding["departure_sha256"],
                "total_steps":0,"watts":0,"items":[],"captures":[],"friend_gifts":[]}
        # CI exercises actual C++ serialization of the activated session.
        executable=os.environ.get("OPENWALKER_TRANSFER_SMOKE")
        if executable:
            incoming=self.root/"activated.json"
            incoming.write_text(json.dumps(activation["session"]),encoding="ascii")
            run=subprocess.run([executable,"--emit-zero",str(incoming)],capture_output=True,text=True,check=True)
            self.assertEqual(json.loads(run.stdout),payload)
        return payload

    def _simulate_legacy_journal(self):
        # Exact old schema shape: the original implementation lacked the
        # policy envelope entirely and used uncapped XP for every walk.
        legacy=json.loads(self.journal.read_text())
        legacy["schema"]=1
        del legacy["enhancement_rules"]
        self.journal.write_text(json.dumps(legacy),encoding="ascii")
        self.tx=WalkTransfer(self.journal)

    def test_legacy_resume_and_return_preserves_uncapped_rule(self):
        self._simulate_legacy_journal()
        self.assertEqual(self.tx.status()["enhancements"]["enabled"],["uncapped-walking-xp"])
        with self.assertRaises(OSError): self.tx.deliver_departure(LoseReceipt(self.source))
        activation=self.activate()
        payload=self.result(activation)
        payload["total_steps"]=12000
        ret=CopySaveSource(self.departed,self.returned)
        self.tx.stage_return(ret,authenticate(payload,activation["key"]))
        self.tx.deliver_return(ret)
        self.assertEqual(HGSSSave.read(self.returned).mon(18,30).inspect()["experience"],27625)

    def test_legacy_recovery_preserves_original_record(self):
        self._simulate_legacy_journal()
        self.activate()
        ret=CopySaveSource(self.departed,self.returned)
        self.tx.stage_recovery(ret)
        self.tx.deliver_return(ret)
        self.assertEqual(HGSSSave.read(self.returned).mon(18,30).raw,self.original)
        self.assertEqual(self.tx.status()["enhancements"]["enabled"],["uncapped-walking-xp"])

    def test_host_policy_is_departure_bound_and_authenticated(self):
        original=json.loads(self.journal.read_text())
        self.assertEqual(original["schema"],2)
        self.assertEqual(self.tx.status()["enhancements"]["enabled"],[])
        for kind in ("missing","tampered","wrong_walk","unknown","downgrade"):
            changed=json.loads(json.dumps(original))
            if kind=="missing":del changed["enhancement_rules"]
            elif kind=="tampered":changed["enhancement_rules"]["payload"]["policy"]["enabled"]=["uncapped-walking-xp"]
            elif kind=="downgrade":changed["schema"]=1
            else:
                p=changed["enhancement_rules"]["payload"]
                if kind=="wrong_walk":p["walk_id"]="0"*32
                else:p["policy"]["enabled"]=["unrecognized"]
                changed["enhancement_rules"]=authenticate(p,bytes.fromhex(changed["key"]))
            self.journal.write_text(json.dumps(changed),encoding="ascii")
            with self.assertRaises(ValueError):self.tx.deliver_departure(self.source)
            self.assertFalse(self.departed.exists())
        self.journal.write_text(json.dumps(original),encoding="ascii")
        self.activate()

    def test_copy_roundtrip_lost_receipts_and_replay(self):
        self.assertFalse(self.departed.exists())
        with self.assertRaises(ValueError): self.tx.activation()
        with self.assertRaisesRegex(ValueError,"unexpected departure receipt"):
            self.tx.deliver_departure(WrongReceipt(self.source))
        with self.assertRaises(OSError): self.tx.deliver_departure(LoseReceipt(self.source))
        self.assertEqual(self.input.read_bytes(),self.raw)
        sent=HGSSSave.read(self.departed)
        self.assertEqual(sent.general[OUTGOING:OUTGOING+PK4_SIZE],self.original)
        self.assertIsNone(sent.mon(18,30))
        self.assertEqual(sent.walker["original_box"],17)
        self.assertEqual(sent.walker["course"],22)
        self.assertEqual(sent.walker["state"],2)
        self.assertTrue(struct.unpack_from("<I",sent.storage,MODIFIED_BOXES)[0]&(1<<17))
        self.assertEqual((sent.sector,sent.counter),(0,4))
        # Previous entire active sector remains a recovery copy.
        self.assertEqual(sent.data[SECTOR:],self.raw[SECTOR:])
        with self.assertRaises(ValueError): WalkTransfer(self.journal).activation()
        activation=self.activate()
        key=activation["key"]
        receipt=self.tx.deliver_departure(self.source)
        self.assertEqual(verified(receipt,key)["after_sha256"],sha(sent.data))
        self.assertNotIn("key",activation["session"])
        self.assertNotIn("host_preview",activation["session"])
        payload=self.result(activation)
        envelope=authenticate(payload,key)
        ret=CopySaveSource(self.departed,self.returned)
        self.assertEqual(self.tx.stage_return(ret,envelope),(18,30))
        self.assertEqual(self.tx.stage_return(ret,envelope),(18,30))
        with self.assertRaises(OSError): self.tx.deliver_return(LoseReceipt(ret))
        returning=WalkTransfer(self.journal)
        receipt=returning.deliver_return(ret)
        self.assertEqual(returning.deliver_return(ret),receipt)
        with self.assertRaises(ValueError): returning.stage_return(ret,envelope)
        with self.assertRaises(ValueError): returning.activation()
        received=HGSSSave.read(self.returned)
        self.assertEqual(received.mon(18,30).raw,self.original)
        self.assertFalse(received.walker["native_companion_present"])
        self.assertEqual(received.walker["state"],0)
        self.assertEqual(received.data[:SECTOR],sent.data[:SECTOR])
        self.assertEqual(self.input.read_bytes(),self.raw)
        self.assertEqual(self.departed.read_bytes(),sent.data)

    def test_reject_changed_source_and_conflicting_destination(self):
        self.input.write_bytes(self.raw[:-1]+bytes([self.raw[-1]^1]))
        with self.assertRaisesRegex(ValueError,"source save changed"):
            self.tx.deliver_departure(self.source)
        self.assertFalse(self.departed.exists())
        self.input.write_bytes(self.raw)
        self.departed.write_bytes(b"unrelated")
        with self.assertRaisesRegex(ValueError,"different contents"):
            self.tx.deliver_departure(self.source)
        self.assertEqual(self.departed.read_bytes(),b"unrelated")
        with self.assertRaises(ValueError): CopySaveSource(self.input,self.input)

    def test_wrong_trainer_and_reward_result_fail_without_consumption(self):
        activation=self.activate()
        key=activation["key"]
        payload=self.result(activation)
        signed=authenticate(payload,key)
        output=CopySaveSource(self.departed,self.returned)
        with self.assertRaisesRegex(ValueError,"authentication"):
            self.tx.stage_return(output,authenticate(payload,b"x"*32))
        with self.assertRaisesRegex(ValueError,"another walk"):
            self.tx.stage_return(output,authenticate({**payload,"walk_id":"f"*32},key))
        with self.assertRaisesRegex(ValueError,"capture index"):
            self.tx.stage_return(output,authenticate({**payload,"captures":[3]},key))
        sent=HGSSSave.read(self.departed)
        changed=bytearray(sent.data)
        changed[sent.sector*SECTOR+0x74]^=1
        finish(changed,sent.sector*SECTOR,0xF628,sent.counter,0)
        wrong=self.root/"wrong.sav";wrong.write_bytes(changed)
        with self.assertRaisesRegex(ValueError,"wrong trainer"):
            self.tx.stage_return(CopySaveSource(wrong,self.returned),signed)
        changed=bytearray(sent.data)
        changed[sent.sector*SECTOR+OUTGOING+10]^=1
        finish(changed,sent.sector*SECTOR,0xF628,sent.counter,0)
        wrong.write_bytes(changed)
        with self.assertRaisesRegex(ValueError,"outgoing Pokémon differs"):
            self.tx.stage_return(CopySaveSource(wrong,self.returned),signed)
        changed=bytearray(sent.data)
        # A coherent outgoing image with an older counter must be rejected.
        # Invalidate the other sector so the native reader still selects it.
        base=sent.sector*SECTOR
        finish(changed,base,0xF628,1,0)
        finish(changed,base+STORAGE_START,0x12310,1,1)
        changed[(1-sent.sector)*SECTOR+10]^=1
        wrong.write_bytes(changed)
        with self.assertRaisesRegex(ValueError,"counter predates"):
            self.tx.stage_return(CopySaveSource(wrong,self.returned),signed)
        self.assertFalse(self.returned.exists())
        self.assertEqual(self.tx.activation()["session"],activation["session"])

    def test_return_uses_current_save_and_never_overwrites_filled_slot(self):
        activation=self.activate()
        sent=HGSSSave.read(self.departed)
        changed=bytearray(sent.data)
        base=sent.sector*SECTOR
        # Continue game: trainer money changes and former slot filled by a
        # different valid record. Outgoing data remains byte-identical.
        struct.pack_into("<I",changed,base+0x78,9876)
        _,other=pk4(0xabc123, species=16)
        off=base+STORAGE_START+17*BOX_STRIDE+29*PK4_SIZE
        changed[off:off+PK4_SIZE]=other
        finish(changed,base,0xF628,sent.counter,0)
        finish(changed,base+STORAGE_START,0x12310,sent.counter,1)
        current=self.root/"current.sav";current.write_bytes(changed)
        source=CopySaveSource(current,self.returned)
        payload=self.result(activation)
        result=authenticate(payload,activation["key"])
        pos=self.tx.stage_return(source,result)
        self.assertNotEqual(pos,(18,30))
        self.tx.deliver_return(source)
        ret=HGSSSave.read(self.returned)
        self.assertEqual(ret.mon(18,30).raw,other)
        self.assertEqual(ret.mon(*pos).raw,self.original)
        self.assertEqual(struct.unpack_from("<I",ret.general,0x78)[0],9876)
        self.assertEqual(current.read_bytes(),changed)

    def test_earned_result_commits_once_and_keeps_current_save_changes(self):
        activation=self.activate()
        key=activation["key"]
        payload={**self.result(activation),"total_steps":8000,"watts":400,"items":[236],
                 "friend_gifts":[83]}
        executable=os.environ.get("OPENWALKER_TRANSFER_SMOKE")
        if executable:
            run=subprocess.run([executable,"--emit-reward",str(self.root/"activated.json")],
                               capture_output=True,text=True,check=True)
            self.assertEqual(json.loads(run.stdout),payload)
        sent=HGSSSave.read(self.departed)
        current=bytearray(sent.data)
        base=sent.sector*SECTOR
        struct.pack_into("<I",current,base+0x78,9999)  # continued game
        struct.pack_into("<II",current,base+LIFETIME_STEPS,123500,45)
        struct.pack_into("<HH",current,base+BAG,236,2)
        finish(current,base,0xF628,sent.counter,0)
        path=self.root/"current.sav";path.write_bytes(current)
        source=CopySaveSource(path,self.returned)
        result=authenticate(payload,key)
        pos=self.tx.stage_return(source,result)
        self.assertEqual(pos,(18,30))
        self.assertEqual(self.tx.stage_return(source,result),pos)
        with self.assertRaises(OSError):self.tx.deliver_return(LoseReceipt(source))
        tx=WalkTransfer(self.journal)
        receipt=tx.deliver_return(source)
        self.assertEqual(tx.deliver_return(source),receipt)
        with self.assertRaises(ValueError):tx.stage_return(source,result)
        out=HGSSSave.read(self.returned)
        self.assertEqual((out.walker["steps"],out.walker["watts"]),(131500,445))
        self.assertEqual(out.walker["unlocked_routes"],[0,1,2,22])
        self.assertEqual(struct.unpack_from("<I",out.general,0x78)[0],9999)
        self.assertEqual(struct.unpack_from("<4H",out.general,BAG),(236,3,83,1))
        mon=out.mon(*pos)
        self.assertEqual(mon.inspect()["experience"],17576)
        self.assertEqual(mon.level,26)
        self.assertEqual(mon.inspect()["friendship"],97)
        expected=bytearray(decrypt_pk4(self.original))
        struct.pack_into("<I",expected,0x10,17576)
        expected[0x14]=97
        dec=mon.data
        self.assertEqual(dec[:6]+dec[8:],expected[:6]+expected[8:])
        self.assertEqual(out.data[:SECTOR],current[:SECTOR])
        self.assertEqual(path.read_bytes(),current)
        self.assertEqual(self.input.read_bytes(),self.raw)
        self.assertFalse(out.walker["native_companion_present"])

    def test_full_bag_and_capture_results_leave_entire_walk_active(self):
        activation=self.activate()
        key=activation["key"]
        sent=HGSSSave.read(self.departed)
        base=sent.sector*SECTOR
        current=bytearray(sent.data)
        # Fill the general item pocket with distinct native IDs, none 236.
        all_items=[i for i,(p,_) in item_metadata().items() if p=="items" and i!=236]
        self.assertGreaterEqual(len(all_items),165)
        for n,item in enumerate(all_items[:165]):
            struct.pack_into("<HH",current,base+BAG+n*4,item,1)
        finish(current,base,0xF628,sent.counter,0)
        path=self.root/"full-bag.sav";path.write_bytes(current)
        source=CopySaveSource(path,self.returned)
        payload={**self.result(activation),"total_steps":8000,"watts":400,
                 "items":[149,236],"friend_gifts":[150],"captures":[1]}
        from hashlib import sha256
        prior_journal=sha256(self.journal.read_bytes()).digest()
        with self.assertRaisesRegex(ValueError,"not enough bag capacity"):
            self.tx.stage_return(source,authenticate(payload,key))
        self.assertFalse(self.returned.exists())
        self.assertEqual(path.read_bytes(),current)
        self.assertEqual(sha256(self.journal.read_bytes()).digest(),prior_journal)
        self.assertEqual(self.tx.activation()["session"],activation["session"])
        # Player frees one slot and saves again, then retries the *same*
        # signed result against that current save (not an older backup).
        freed=bytearray(current)
        struct.pack_into("<HH",freed,base+BAG+164*4,0,0)
        finish(freed,base,0xF628,sent.counter+1,0)
        finish(freed,base+STORAGE_START,0x12310,sent.counter+1,1)
        path.write_bytes(freed)
        self.tx.stage_return(source,authenticate(payload,key))
        self.tx.deliver_return(source)
        out=HGSSSave.read(self.returned)
        berries=BAG+POCKETS["berries"][0]
        self.assertEqual(struct.unpack_from("<4H",out.general,berries),(149,1,150,1))
        self.assertEqual(out.walker["watts"],442)
        self.assertEqual(out.mon(18,1).species,activation["session"]["encounters"][1]["species"])

    def test_captures_and_rewards_return_once_across_multiple_boxes(self):
        activation=self.activate()
        key=activation["key"]
        payload={**self.result(activation),"total_steps":12000,"watts":600,
                 "items":[236],"friend_gifts":[83],"captures":[0,1,2]}
        executable=os.environ.get("OPENWALKER_TRANSFER_SMOKE")
        if executable:
            run=subprocess.run([executable,"--emit-captures",str(self.root/"activated.json")],
                               capture_output=True,text=True,check=True)
            self.assertEqual(json.loads(run.stdout),payload)
        sent=HGSSSave.read(self.departed)
        base=sent.sector*SECTOR
        current=bytearray(sent.data)
        # Fill box 18 except the original slot; catches must spill into box 1.
        _,other=pk4(0x125ab3,species=16)
        for i in range(29):
            off=base+STORAGE_START+17*BOX_STRIDE+i*PK4_SIZE
            current[off:off+PK4_SIZE]=other
        finish(current,base+STORAGE_START,0x12310,sent.counter,1)
        path=self.root/"current.sav";path.write_bytes(current)
        source=CopySaveSource(path,self.returned)
        envelope=authenticate(payload,key)
        self.assertEqual(self.tx.stage_return(source,envelope),(18,30))
        journal=json.loads(self.journal.read_text())
        self.assertEqual(journal["capture_slots"],[[1,1],[1,3],[1,4]])
        self.assertEqual(self.tx.stage_return(source,envelope),(18,30))
        with self.assertRaises(OSError):self.tx.deliver_return(LoseReceipt(source))
        tx=WalkTransfer(self.journal)
        receipt=tx.deliver_return(source)
        self.assertEqual(tx.deliver_return(source),receipt)
        with self.assertRaises(ValueError):tx.stage_return(source,envelope)
        out=HGSSSave.read(self.returned)
        self.assertEqual(out.mon(18,30).inspect()["experience"],17576)
        self.assertEqual(out.walker["steps"],135456)
        self.assertEqual(out.walker["watts"],642)
        self.assertEqual(struct.unpack_from("<4H",out.general,BAG),(236,1,83,1))
        for g,pos in enumerate(journal["capture_slots"]):
            mon=out.mon(*pos)
            e=activation["session"]["encounters"][g]
            self.assertEqual((mon.species,mon.level,mon.companion()["moves"],mon.companion()["held_item"]),
                             (e["species"],e["level"],e["moves"],e["held_item"]))
            self.assertEqual(mon.inspect()["tid"],123)
            self.assertFalse(mon.companion()["shiny"])
            self.assertEqual(struct.unpack_from("<H",mon.data,0x46)[0],233)
            self.assertEqual(struct.unpack_from("<H",mon.data,0x80)[0],3002)
        self.assertEqual(len({out.mon(*p).raw for p in journal["capture_slots"]}),3)
        # Yellow Forest Pikachu was registered, male/female both seen.
        self.assertTrue(out.general[0x12B8+4+3]&1)
        self.assertTrue(out.general[0x12B8+4+0x40+3]&1)
        self.assertFalse(out.general[0x12B8+4+0x80+3]&1)
        self.assertTrue(out.general[0x12B8+4+0xC0+3]&1)
        self.assertTrue(out.general[0x12B8+0x144+25]&2)
        self.assertEqual(struct.unpack_from("<I",out.storage,MODIFIED_BOXES)[0]&((1<<17)|1),(1<<17)|1)
        self.assertEqual(path.read_bytes(),current)
        self.assertEqual(self.input.read_bytes(),self.raw)

    def test_capture_invalid_seed_and_language_fail_without_consumption(self):
        for tag,seed,lang in (("non-native-seed",0xFFFFFFFF,2),("language",0,3)):
            with self.subTest(tag=tag):
                raw=bytearray(self.raw)
                raw[SECTOR+0x7D]=lang
                finish(raw,SECTOR,0xF628,3,0)
                original=self.root/f"{tag}.sav";original.write_bytes(raw)
                sent=self.root/f"{tag}-sent.sav"
                output=self.root/f"{tag}-out.sav"
                journal=self.root/f"{tag}.pwx-journal.json"
                tx=WalkTransfer(journal)
                src=CopySaveSource(original,sent)
                tx.begin(src,18,30,22,seed=seed)
                tx.deliver_departure(src)
                a=tx.activation()
                payload={**self.result(a),"total_steps":12000,"watts":600,"captures":[0]}
                prior=journal.read_bytes()
                with self.assertRaisesRegex(ValueError,"entire walk remains active"):
                    tx.stage_return(CopySaveSource(sent,output),authenticate(payload,a["key"]))
                self.assertEqual(journal.read_bytes(),prior)
                self.assertFalse(output.exists())
                self.assertEqual(original.read_bytes(),raw)

    def test_full_box_capacity_blocks_without_creating_return(self):
        activation=self.activate()
        sent=HGSSSave.read(self.departed)
        changed=bytearray(sent.data)
        base=sent.sector*SECTOR
        _,other=pk4(0xabc123,species=16)
        for b in range(18):
            for s in range(30):
                if (b,s)==(17,29):continue
                off=base+STORAGE_START+b*BOX_STRIDE+s*PK4_SIZE
                changed[off:off+PK4_SIZE]=other
        finish(changed,base+STORAGE_START,0x12310,sent.counter,1)
        current=self.root/"full.sav";current.write_bytes(changed)
        envelope=authenticate({**self.result(activation),"captures":[0]},activation["key"])
        with self.assertRaisesRegex(ValueError,"PC box capacity"):
            self.tx.stage_return(CopySaveSource(current,self.returned),envelope)
        self.assertFalse(self.returned.exists())
        self.assertEqual(self.tx.activation()["session"],activation["session"])


if __name__=="__main__":
    unittest.main()
