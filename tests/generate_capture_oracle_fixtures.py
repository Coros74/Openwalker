"""Generate all 162 stock encounter PK4 records for an independent oracle."""
import argparse
from datetime import date
from pathlib import Path
import sys
import subprocess
import tempfile
import struct

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from test_hgss_save import fixture, finish
from save_handler.hgss import HGSSSave
from save_handler.capture_fixture import CaptureContext, make_captures, next_seed
from save_handler.preview import route_catalog
from route_data import choose_entries


def generate(out,native_cli=None):
    out=Path(out)
    out.mkdir()
    save=HGSSSave(fixture())
    original=save.mon(18,30).raw
    catalog=route_catalog()
    for course in range(27):
        slots=set()
        for seed in range(86400):
            state=seed
            selection=[]
            for _ in range(3):
                state=next_seed(state)
                selection.append((state>>16)&1)
            if all((group,slot) in slots for group,slot in enumerate(selection)):
                continue
            context=CaptureContext(seed,b"X"*32,choose_entries(catalog[course][1],seed),date(2026,12,13))
            captured=make_captures(save,course,[0,1,2],context,original)
            for g,slot in enumerate(selection):
                if (g,slot) not in slots:
                    (out/f"{course:02d}-{g}-{slot}.pk4").write_bytes(captured[g])
                    slots.add((g,slot))
            if len(slots)==6:break
        if len(slots)!=6:raise ValueError("did not exercise every stock route slot")
    if native_cli:
        # Verify actual native empty-interval generation across every course,
        # including a Group C join alongside all three Radar slots. This
        # supplements the 162 independently researched ordinary records.
        with tempfile.TemporaryDirectory() as root:
            root=Path(root)
            source=root/"fixture.sav";departure=root/"departure.sav"
            returned=root/"empty-return.sav";prior=root/"prior.sav"
            unlocked=bytearray(fixture())
            struct.pack_into("<I",unlocked,0x40000+0xe70c,(1<<27)-1)
            finish(unlocked,0x40000,0xf628,3,0)
            source.write_bytes(unlocked)
            for course in range(27):
                subprocess.run([str(Path(native_cli).resolve()),str(source),"18","30",str(course),
                                str(departure),str(returned),"empty-oracle",str(prior)],check=True)
                before,after=HGSSSave.read(prior),HGSSSave.read(returned)
                new=[]
                for box in range(1,19):
                    for slot in range(1,31):
                        old,now=before.mon(box,slot),after.mon(box,slot)
                        if old:
                            if not now or old.raw!=now.raw:raise ValueError("empty return touched original Pokemon")
                        elif now:new.append(now.raw)
                if len(new)!=4:raise ValueError("empty return did not generate all four records")
                for n,raw in enumerate(new):(out/f"empty-{course:02d}-{n}.pk4").write_bytes(raw)
    print("Generated",len(list(out.glob("*.pk4"))),"fictional native encounter records")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out",type=Path)
    parser.add_argument("--native-cli",type=Path)
    args=parser.parse_args()
    generate(args.out,args.native_cli)
