"""Check the generated template and safe pack import through the host APIs."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from generate_placeholder_pack import generate, background, cpp_include
from sprite_pack import import_pack, validate
from ui_theme import slot_specs
from build_session import artwork, parse_pack
from box_art import box_artwork, rgba_frame, small_to_box
from save_handler.preview import prepare
from save_handler.hgss import HGSSSave
from test_hgss_save import fixture


class SpritePackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.save=HGSSSave(fixture())

    def test_placeholder_all_species_and_route_lookup(self):
        self.assertEqual((ROOT/"core/src/default_sprite_pixels.inc").read_text(),cpp_include())
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            pack=generate(root/"original")
            info=validate(pack)
            self.assertEqual(info,{"species_namespace":"national","entries":493,
                             "species":493,"assets":2966+len(slot_specs()),"backgrounds":8,"box_entries":493,"ui_icons":len(slot_specs())})
            self.assertEqual({d.name for d in pack.iterdir() if d.is_dir()},
                             {"large","small","box","ui","routes"})
            self.assertTrue((pack/"large/000-0.png").is_file() and
                            (pack/"small/492-1.png").is_file())
            data=parse_pack(pack)
            self.assertTrue(data[1][24]["large"][0].samefile(pack/"large/024-0.txt"))
            for i in (1,25,201,493):
                art=artwork({"species":i,"gender":1,"form":7,"shiny":True},data,True)
                self.assertEqual(len(art["large"][0]),64*48)
                self.assertEqual(len(art["small"][1]),32*24)
                self.assertNotEqual(art["large"][0],art["large"][1])
                icon=box_artwork({"species":i,"gender":1,"form":7,"shiny":True},data)
                self.assertEqual(tuple(map(len,icon)),(4096,4096))
                self.assertNotEqual(icon[0],icon[1])
            archive=root/"pack.zip"
            with zipfile.ZipFile(archive,"w",zipfile.ZIP_DEFLATED) as z:
                for path in pack.rglob("*"):
                    if path.is_file():
                        z.write(path,path.relative_to(root).as_posix())
            self.assertEqual(validate(archive),info)
            installed=root/"installed"
            self.assertEqual(import_pack(archive,installed),info)
            self.assertEqual(validate(installed/"manifest.json"),info)
            self.assertFalse((installed/"large/000-0.png").exists())
            session=prepare(self.save,18,30,22,seed=0,sprite_pack=installed)
            self.assertEqual(len(session["route"]["art"]),768)
            self.assertEqual(len(session["companion"]["art"]["large"][1]),3072)
            self.assertTrue(all(len(e["art"]["small"][0])==768 for e in session["encounters"]))
            self.assertNotIn("ui",session)
            self.assertNotIn("box",session["companion"]["art"])
            self.assertTrue(all("box" not in e["art"] for e in session["encounters"]))
            self.assertEqual(box_artwork({"species":25},parse_pack(installed)),box_artwork({"species":25},data))
            self.assertEqual(validate(pack),info)
            with self.assertRaisesRegex(ValueError,"already exists"):
                import_pack(pack,installed)

    def test_partial_species_only_pack_and_override(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)
            for name,shade in [("normal","1"),("female","3")]:
                (p/f"{name}.txt").write_text((shade*64+"\n")*48,encoding="ascii")
            manifest={"schema":1,"species_namespace":"national","entries":[
                {"species":25,"large":["normal.txt","normal.txt"]},
                {"species":25,"gender":1,"large":["female.txt","female.txt"]}]}
            (p/"manifest.json").write_text(json.dumps(manifest))
            self.assertEqual(validate(p)["backgrounds"],0)
            preview=prepare(self.save,18,30,22,seed=0,sprite_pack=p)
            self.assertEqual(preview["route"]["art"],"".join(background(2)))
            self.assertEqual(preview["companion"]["art"]["large"][0],"3"*3072)
            manifest["entries"].append(manifest["entries"][-1])
            (p/"manifest.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError,"duplicate"):
                validate(p)

    def test_box_color_form_selector_and_old_pack_fallback(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)
            small="."*32+"\n"
            (p/"small.txt").write_text(small*24)
            a={"species":201,"small":["small.txt","small.txt"]}
            manifest={"schema":1,"species_namespace":"national","entries":[a]}
            (p/"manifest.json").write_text(json.dumps(manifest))
            self.assertEqual(validate(p)["box_entries"],0)
            self.assertEqual(box_artwork({"species":201},parse_pack(p)),(bytes(4096),bytes(4096)))
            for name,color in [("red","ff0000ff"),("blue","0000ffff")]:
                (p/(name+".rgba")).write_text((color*32+"\n")*32)
            a["box"]=["red.rgba","red.rgba"]
            manifest["entries"].append({"species":201,"form":2,"box":["blue.rgba","red.rgba"]})
            (p/"manifest.json").write_text(json.dumps(manifest))
            self.assertEqual(validate(p)["box_entries"],2)
            self.assertEqual(box_artwork({"species":201,"form":2},parse_pack(p))[0][:4],bytes((0,0,255,255)))
            self.assertEqual(box_artwork({"species":201,"form":3},parse_pack(p))[0][:4],bytes((255,0,0,255)))
            self.assertEqual(small_to_box("3"*768)[4*32*4:4*32*4+4],bytes((0,0,0,255)))
            self.assertEqual(len(box_artwork({"species":500},None)[0]),4096)
            (p/"blue.rgba").write_text("not a sprite")
            with self.assertRaisesRegex(ValueError,"32x32"):
                validate(p)

    def test_reject_unsafe_archive_paths_and_invalid_pixels(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            for path in ("../escape.txt","/absolute.txt","C:/file.txt","folder/CON.txt"):
                archive=root/"bad.zip"
                with zipfile.ZipFile(archive,"w") as z:
                    z.writestr(path,"unsafe")
                with self.assertRaises(ValueError): validate(archive)
            self.assertFalse((root.parent/"escape.txt").exists())
            archive=root/"link.zip"
            with zipfile.ZipFile(archive,"w") as z:
                info=zipfile.ZipInfo("link")
                info.create_system=3
                info.external_attr=0o120777<<16
                z.writestr(info,"/etc/passwd")
            with self.assertRaises(ValueError): validate(archive)
            pack=generate(root/"corrupt")
            (pack/"large/000-0.txt").write_text("wrong size")
            with self.assertRaises(ValueError):
                import_pack(pack,root/"invalid")
            self.assertFalse((root/"invalid").exists())


if __name__=="__main__":
    unittest.main()
