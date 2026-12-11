"""Host content tests (standard Python library; no network or ROM assets)."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from route_data import route, load_json, choose_entries
from build_session import build, raster, parse_pack

class ContentTests(unittest.TestCase):
    def test_all_routes(self):
        files=sorted((ROOT/"content/hgss/routes").glob("*.json"))
        self.assertEqual(len(files),27)
        for i,path in enumerate(files):
            item=route(load_json(path))
            self.assertEqual(item["id"],str(i))
            self.assertEqual(len(item["encounters"]),6)
            self.assertEqual(len(item["items"]),10)
            a=choose_entries(item,12345)
            b=choose_entries(item,12345,item["favored_types"][0])
            self.assertEqual([e["species"] for e in a],[e["species"] for e in b])
            self.assertEqual([e["minimum_steps"]*75//100 for e in a],[e["minimum_steps"] for e in b])

    def test_custom_example(self):
        ex=ROOT/"examples"
        result=build(ex/"custom-route.json",0,"ISAAC",ex/"companion.json",
              ex/"sprite-pack/manifest.json",ex/"route-sprite.txt")
        self.assertEqual(result,load_json(ex/"custom-session.json"))
        self.assertEqual(result["encounters"][2]["species"],50005)
        self.assertEqual(len(result["encounters"][2]["art"]["large"][0]),3072)
        self.assertEqual(len(result["companion"]["art"]["small"][1]),768)
        empty=build(ex/"custom-route.json",0,"ISAAC",None,ex/"sprite-pack/manifest.json")
        self.assertIsNone(empty["companion"])
        self.assertIn("large",empty["encounters"][2]["art"])
        # Missing pack remains exactly the same gameplay records.
        without=build(ex/"custom-route.json",0,"ISAAC")
        self.assertEqual(without["encounters"][2]["species"],50005)
        self.assertNotIn("art",without["encounters"][2])

    def test_validation(self):
        with tempfile.TemporaryDirectory() as t:
            path=Path(t)
            (path/"wrong.txt").write_text("123\n")
            with self.assertRaises(ValueError): raster(path/"wrong.txt",32,24)
            (path/"manifest.json").write_text(json.dumps({"schema":1,"species_namespace":"test","entries":[
                {"species":1,"small":["../missing.txt","../missing.txt"]}]}))
            with self.assertRaises(ValueError): parse_pack(path/"manifest.json")
            (path/"duplicate.json").write_text('{"x":1,"x":2}')
            with self.assertRaises(ValueError): load_json(path/"duplicate.json")
        r=load_json(ROOT/"examples/custom-route.json")
        r["encounters"][5]["chance"]=99
        with self.assertRaises(ValueError): route(r)

if __name__=="__main__": unittest.main()
