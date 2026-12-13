"""Generate all 162 stock encounter PK4 records for an independent oracle."""
import argparse
from datetime import date
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from test_hgss_save import fixture
from save_handler.hgss import HGSSSave
from save_handler.capture_fixture import CaptureContext, make_captures, next_seed
from save_handler.preview import route_catalog
from route_data import choose_entries


def generate(out):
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
    print("Generated",len(list(out.glob("*.pk4"))),"fictional native encounter records")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out",type=Path)
    generate(parser.parse_args().out)
