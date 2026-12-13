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
from save_handler.hgss import HGSSSave, BOX_STRIDE, PK4_SIZE, SECTOR, STORAGE_START
from save_handler.native_fixture import OUTGOING, MODIFIED_BOXES, trainer_identity
from save_handler.source import CopySaveSource, authenticate, sha, verified
from save_handler.transfer import WalkTransfer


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
        with self.assertRaisesRegex(ValueError,"reward write-back not implemented"):
            self.tx.stage_return(output,authenticate({**payload,"total_steps":40,"watts":2},key))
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

    def test_full_box_capacity_blocks_without_creating_return(self):
        activation=self.activate()
        sent=HGSSSave.read(self.departed)
        changed=bytearray(sent.data)
        base=sent.sector*SECTOR
        _,other=pk4(0xabc123,species=16)
        for b in range(18):
            for s in range(30):
                off=base+STORAGE_START+b*BOX_STRIDE+s*PK4_SIZE
                changed[off:off+PK4_SIZE]=other
        finish(changed,base+STORAGE_START,0x12310,sent.counter,1)
        current=self.root/"full.sav";current.write_bytes(changed)
        envelope=authenticate(self.result(activation),activation["key"])
        with self.assertRaisesRegex(ValueError,"PC box capacity"):
            self.tx.stage_return(CopySaveSource(current,self.returned),envelope)
        self.assertFalse(self.returned.exists())
        self.assertEqual(self.tx.activation()["session"],activation["session"])


if __name__=="__main__":
    unittest.main()
