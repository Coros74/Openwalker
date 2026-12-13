"""Copy-only host CLI, separate walker directory, recovery and real desktop export."""
import json
import hmac
import hashlib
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
from save_handler.hgss import HGSSSave, SECTOR, STORAGE_START, BOX_STRIDE, PK4_SIZE
from save_handler.source import authenticate, CopySaveSource
from save_handler.transfer import WalkTransfer
from save_handler.reward_fixture import BAG
from test_save_transfer import LoseReceipt


class Workflow(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)
        self.host=self.root/"host"
        self.host.mkdir()
        self.source=self.host/"source.sav"
        self.source.write_bytes(fixture())
        self.original=self.source.read_bytes()
        self.departed=self.host/"departed.sav"
        self.returned=self.host/"returned.sav"
        self.journal=self.host/"journal.json"
        self.activation=self.root/"activation.json"
        self.result=self.root/"result.json"
        self.receipt=self.root/"receipt.json"
        self.walker=self.root/"walker"

    def cli(self,*args,ok=True):
        run=subprocess.run([sys.executable,str(ROOT/"tools/hgss_transfer.py"),*map(str,args)],
                           capture_output=True,text=True,timeout=30)
        self.assertEqual(run.returncode==0,ok,run.stdout+run.stderr)
        return run

    def send(self,*options):
        self.cli("send",self.source,"--journal",self.journal,"--out",self.departed,
                 "--activation",self.activation,"--box",18,"--slot",30,"--course",22,"--seed",0,*options)
        a=json.loads(self.activation.read_text())
        self.assertEqual(set(a),{"schema","kind","session","pair_key"})
        self.assertNotIn("original_pk4",a["session"])
        self.assertEqual(set(a["session"]["trainer"]),{"name"})
        self.assertFalse(HGSSSave.read(self.departed).mon(18,30))
        self.assertEqual(self.source.read_bytes(),self.original)
        return a

    def return_args(self,source=None):
        return ("return",source or self.departed,"--journal",self.journal,"--out",self.returned,
                "--result",self.result,"--receipt",self.receipt)

    def recovery_args(self,source=None):
        return ("recover",source or self.departed,"--journal",self.journal,"--out",self.returned,
                "--receipt",self.receipt)

    def test_recover_without_remote_and_reject_old_return(self):
        a=self.send()
        raw=HGSSSave.read(self.departed)
        changed=bytearray(raw.data)
        base=raw.sector*SECTOR
        struct.pack_into("<I",changed,base+0x78,8765)
        finish(changed,base,0xF628,raw.counter+1,0)
        finish(changed,base+STORAGE_START,0x12310,raw.counter+1,1)
        current=self.host/"current.sav"
        current.write_bytes(changed)
        self.cli(*self.recovery_args(current),ok=False)
        self.assertFalse(self.returned.exists())
        tx=WalkTransfer(self.journal)
        src=CopySaveSource(current,self.returned)
        tx.stage_recovery(src)
        with self.assertRaises(OSError):tx.deliver_return(LoseReceipt(src))
        self.cli(*self.recovery_args(current),"--forfeit-rewards")
        self.cli(*self.recovery_args(current),"--forfeit-rewards")
        restored=HGSSSave.read(self.returned)
        self.assertEqual(restored.mon(18,30).raw,HGSSSave(self.original).mon(18,30).raw)
        self.assertEqual(restored.walker["unlocked_routes"],raw.walker["unlocked_routes"])
        self.assertEqual(restored.walker["watts"],raw.walker["watts"])
        self.assertEqual(restored.walker["steps"],raw.walker["steps"])
        self.assertEqual(struct.unpack_from("<I",restored.general,0x78)[0],8765)
        self.assertEqual(current.read_bytes(),changed)
        b=a["session"]["transfer"]
        p={"schema":1,"kind":"walk_result","walk_id":b["walk_id"],"departure_sha256":b["departure_sha256"],
           "total_steps":40,"watts":2,"items":[],"captures":[],"friend_gifts":[]}
        self.result.write_text(json.dumps(authenticate(p,bytes.fromhex(a["pair_key"]))))
        self.cli(*self.return_args(current),ok=False)
        self.assertEqual(self.source.read_bytes(),self.original)

    def test_recover_full_pc_and_wrong_trainer_no_commit(self):
        self.send()
        raw=HGSSSave.read(self.departed)
        changed=bytearray(raw.data)
        base=raw.sector*SECTOR
        changed[base+0x74]^=1
        finish(changed,base,0xF628,raw.counter,0)
        wrong=self.host/"wrong.sav";wrong.write_bytes(changed)
        self.cli(*self.recovery_args(wrong),"--forfeit-rewards",ok=False)
        self.assertFalse(self.returned.exists())
        changed=bytearray(raw.data)
        _,other=pk4(0xabcd1234,species=16)
        for box in range(18):
            for slot in range(30):
                off=base+STORAGE_START+box*BOX_STRIDE+slot*PK4_SIZE
                changed[off:off+PK4_SIZE]=other
        finish(changed,base+STORAGE_START,0x12310,raw.counter,1)
        wrong.write_bytes(changed)
        self.cli(*self.recovery_args(wrong),"--forfeit-rewards",ok=False)
        self.assertFalse(self.returned.exists())
        self.assertEqual(WalkTransfer(self.journal).status()["phase"],"walking")

    def test_resume_departure_after_lost_receipt(self):
        src=CopySaveSource(self.source,self.departed)
        tx=WalkTransfer(self.journal)
        tx.begin(src,18,30,22,seed=0)
        with self.assertRaises(OSError):tx.deliver_departure(LoseReceipt(src))
        self.assertFalse(self.activation.exists())
        args=("resume-send",self.source,"--out",self.departed,"--journal",self.journal,
              "--activation",self.activation)
        self.cli(*args)
        old=self.activation.read_bytes()
        self.cli(*args)
        self.assertEqual(self.activation.read_bytes(),old)
        self.assertEqual(self.source.read_bytes(),self.original)

    def test_pre_walk_enhancements_preferences_and_immutable_return(self):
        default=json.loads(self.cli("enhancements","--json").stdout)
        self.assertEqual(default["policy"],{"schema":1,"enabled":[]})
        self.assertFalse(default["options"][0]["enabled"])
        prefs=self.host/"enhancements.json"
        self.cli("enhancements","--save-preferences",prefs,ok=False)
        self.cli("enhancements","--enhancement","uncapped-walking-xp","--save-preferences",prefs)
        summary=json.loads(self.cli("enhancements","--preferences",prefs,"--json").stdout)
        self.assertTrue(summary["options"][0]["enabled"])
        a=self.send("--enhancement-preferences",prefs)
        tx=WalkTransfer(self.journal)
        self.assertEqual(tx.status()["enhancements"]["enabled"],["uncapped-walking-xp"])
        # Preferences changed during this walk do not affect its signed policy.
        self.cli("enhancements","--authentic","--save-preferences",prefs)
        self.assertEqual(json.loads(prefs.read_text())["enabled"],[])
        self.assertEqual(tx.status()["enhancements"]["enabled"],["uncapped-walking-xp"])
        b=a["session"]["transfer"]
        payload={"schema":1,"kind":"walk_result","walk_id":b["walk_id"],"departure_sha256":b["departure_sha256"],
                 "total_steps":12000,"watts":600,"items":[],"captures":[],"friend_gifts":[]}
        key=bytes.fromhex(a["pair_key"])
        self.result.write_text(json.dumps(authenticate({**payload,"enhancements":{"schema":1,"enabled":[]}},key)))
        self.cli(*self.return_args(),ok=False)
        self.assertFalse(self.returned.exists())
        self.result.write_text(json.dumps(authenticate(payload,key)))
        self.cli(*self.return_args())
        self.assertEqual(HGSSSave.read(self.returned).mon(18,30).inspect()["experience"],27625)
        self.assertEqual(self.source.read_bytes(),self.original)

    def test_no_sleep_is_independent_and_bound_to_session(self):
        options=json.loads(self.cli("enhancements","--json").stdout)
        no_sleep=next(entry for entry in options["options"] if entry["id"]=="no-sleep")
        self.assertFalse(no_sleep["enabled"])
        a=self.send("--enhancement","no-sleep")
        locked=json.loads(self.journal.read_text())
        self.assertEqual(WalkTransfer(self.journal).status()["enhancements"]["enabled"],["no-sleep"])
        self.assertEqual(a["session"]["walk_rules"],{"schema":1,"no_sleep":True})
        for other in (None,{"schema":1,"no_sleep":1},{"schema":1,"no_sleep":False}):
            changed=json.loads(json.dumps(locked))
            if other is None: del changed["session"]["walk_rules"]
            else: changed["session"]["walk_rules"]=other
            self.journal.write_text(json.dumps(changed),encoding="ascii")
            with self.assertRaisesRegex(ValueError,"differs from the locked policy"):
                WalkTransfer(self.journal).activation()
        self.journal.write_text(json.dumps(locked),encoding="ascii")
        b=a["session"]["transfer"]
        payload={"schema":1,"kind":"walk_result","walk_id":b["walk_id"],"departure_sha256":b["departure_sha256"],
                 "total_steps":12000,"watts":0,"items":[],"captures":[],"friend_gifts":[]}
        self.result.write_text(json.dumps(authenticate(payload,bytes.fromhex(a["pair_key"]))))
        self.cli(*self.return_args())
        self.assertEqual(HGSSSave.read(self.returned).mon(18,30).inspect()["experience"],17576)
        self.assertEqual(self.source.read_bytes(),self.original)

    def test_walking_friendship_cli_is_independent_restart_safe_and_host_derived(self):
        options=json.loads(self.cli("enhancements","--json").stdout)
        option=next(entry for entry in options["options"] if entry["id"]=="walking-friendship")
        self.assertFalse(option["enabled"])
        a=self.send("--enhancement","walking-friendship","--enhancement","uncapped-walking-xp")
        tx=WalkTransfer(self.journal)
        self.assertEqual(tx.status()["enhancements"]["enabled"],["uncapped-walking-xp","walking-friendship"])
        self.assertNotIn("walk_rules",a["session"]) # no runtime protocol change
        b=a["session"]["transfer"]
        key=bytes.fromhex(a["pair_key"])
        seed=hmac.new(key,b"OpenWalker/HGSS/walking-friendship/v1\0"+
                      bytes.fromhex(b["walk_id"])+bytes.fromhex(b["departure_sha256"]),hashlib.sha256).digest()
        successes=sum(hmac.new(seed,n.to_bytes(4,"little"),hashlib.sha256).digest()[0]%2==0 for n in range(39))
        payload={"schema":1,"kind":"walk_result","walk_id":b["walk_id"],"departure_sha256":b["departure_sha256"],
                 "total_steps":5000,"watts":10,"items":[],"captures":[],"friend_gifts":[]}
        self.result.write_text(json.dumps(authenticate({**payload,"friendship":255},key)))
        self.cli(*self.return_args(),ok=False)
        self.assertFalse(self.returned.exists())
        self.result.write_text(json.dumps(authenticate(payload,key)))
        envelope=json.loads(self.result.read_text())
        adapter=CopySaveSource(self.departed,self.returned)
        tx.stage_return(adapter,envelope)
        staged=json.loads(self.journal.read_text())["return_after"]
        # Lost receipt after publishing: reload transaction, retry same result, no new rolls.
        with self.assertRaises(OSError):tx.deliver_return(LoseReceipt(adapter))
        self.cli(*self.return_args())
        self.assertEqual(json.loads(self.journal.read_text())["return_after"],staged)
        self.cli(*self.return_args())
        out=HGSSSave.read(self.returned).mon(18,30)
        self.assertEqual(out.inspect()["experience"],20625)
        self.assertEqual(out.inspect()["friendship"],101+successes)
        self.assertEqual(self.source.read_bytes(),self.original)

    def test_walking_friendship_recovery_forfeits_enhanced_rewards(self):
        self.send("--enhancement","walking-friendship")
        self.cli(*self.recovery_args(),"--forfeit-rewards")
        self.assertEqual(HGSSSave.read(self.returned).mon(18,30).raw,HGSSSave(self.original).mon(18,30).raw)

    def test_actual_desktop_receive_export_and_return(self):
        app=os.environ.get("OPENWALKER_SMOKE_EXE")
        fixture_exe=os.environ.get("OPENWALKER_TRANSFER_SMOKE")
        if not app or not fixture_exe:self.skipTest("native desktop and C++ fixture executable required")
        self.send()
        self.cli("receive",self.activation,"--walker-dir",self.walker,"--app",app)
        self.cli("receive",self.activation,"--walker-dir",self.walker,"--app",app)
        # Use actual native profile serializer and settled game checkpoint.
        subprocess.run([fixture_exe,"--save-captures",str(self.walker/"walker")],check=True,timeout=30)
        self.cli("export","--walker-dir",self.walker,"--app",app,"--out",self.result)
        signed=json.loads(self.result.read_text())
        self.assertEqual(signed["payload"]["total_steps"],12000)
        self.assertEqual(signed["payload"]["captures"],[0,1,2])
        self.assertEqual(signed["payload"]["watts"],600)
        self.cli("export","--walker-dir",self.walker,"--app",app,"--out",self.result)
        self.assertEqual(json.loads(self.result.read_text()),signed)
        # No resume of a sealed profile (even if the result was not yet delivered).
        self.cli("receive",self.activation,"--walker-dir",self.walker,"--app",app,ok=False)
        self.cli(*self.return_args())
        self.cli(*self.return_args())
        out=HGSSSave.read(self.returned)
        self.assertEqual(out.mon(18,30).inspect()["experience"],17576)
        self.assertEqual(out.walker["watts"],642)
        self.assertEqual(struct.unpack_from("<4H",out.general,BAG),(236,1,83,1))
        self.assertEqual([out.mon(18,n).species for n in (1,2,3)], [25,25,25])
        self.cli("ack",self.receipt,"--walker-dir",self.walker)
        self.assertTrue((self.walker/"walker.ack.json").is_file())
        self.assertEqual(self.source.read_bytes(),self.original)
        self.assertFalse(any(p.suffix==".sav" for p in self.walker.iterdir()))


if __name__=="__main__":
    unittest.main()
