"""Synthetic bundles exercise ZIP entry, partial components, and host readers."""
from pathlib import Path
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
from asset_pack import install, validate, validate_sound
from asset_archive import unpack_archive
from sprite_pack import validate as validate_sprites
from save_handler.preview import prepare
from save_handler.hgss import HGSSSave
from test_hgss_save import fixture
from test_menu_music import sample_wav


class BundleTests(unittest.TestCase):
    def make(self, root, *, wrapped=False, sound=True, music=True, theme=True, sprites=True, bad_sound=False):
        source = root/"input.zip"
        prefix = "OpenWalker sprites/" if wrapped else ""
        with zipfile.ZipFile(source, "w", zipfile.ZIP_DEFLATED) as z:
            def add(name, data):
                z.writestr(prefix+name, data if isinstance(data, (str,bytes)) else json.dumps(data))
            if sprites:
                add("manifest.json", {"schema":1,"species_namespace":"national","entries":[
                    {"species":1,"large":["large/a.txt","large/b.txt"],"small":["small/a.txt","small/b.txt"]},
                    {"species":81,"large":["large/a.txt","large/b.txt"],"small":["small/a.txt","small/b.txt"]}]})
                for kind, w, h in (("large",64,48),("small",32,24)):
                    add(kind+"/a.txt", ("1"*w+"\n")*h)
                    add(kind+"/b.txt", ("2"*w+"\n")*h)
                add("route-backgrounds.json", {"schema":1,"catalog":"hgss","backgrounds":{"1":"routes/background-1.txt"}})
                add("routes/background-1.txt",("0"*32+"\n")*24)
            if theme:
                add("walker.theme.json", {"schema":1,"icons":{}})
            if sound:
                add("native-sound-scores.json", {"schema":1,"format":"native-duration-pitch-pairs",
                                                "scores":{"move":[6,99,0,127] if bad_sound else [120,123,6,2,0,127]}})
            if music:
                add("music/pokewalker-menu.wav", sample_wav())
            add("extraction-info.json", {"note":"safe unrelated metadata"})
            add("foreign.sav", b"do not install")
        return source

    def test_full_zip_root_and_wrapper(self):
        for wrapped in (False,True):
            with tempfile.TemporaryDirectory() as tmp:
                root=Path(tmp)
                source=self.make(root,wrapped=wrapped)
                summary=validate(source)
                self.assertEqual(summary["sprites"]["species"],2)
                self.assertEqual(summary["sound_effects"],1)
                self.assertEqual(summary["menu_music"]["loop"],[4,24])
                self.assertEqual(validate_sprites(source),summary["sprites"])
                out=root/"installed"
                self.assertEqual(install(source,out),summary)
                self.assertEqual((out/"music/track.wav").read_bytes(),sample_wav())
                self.assertTrue((out/"walker.theme.json").is_file())
                self.assertTrue((out/"native-sound-scores.json").is_file())
                self.assertFalse((out/"foreign.sav").exists())
                self.assertFalse((out/"extraction-info.json").exists())
                save=HGSSSave(fixture())
                self.assertEqual(prepare(save,18,30,22,seed=7,sprite_pack=source),
                                 prepare(save,18,30,22,seed=7,sprite_pack=out))
                before=(out/"walker.theme.json").read_bytes()
                with self.assertRaises(ValueError):
                    install(source,out)
                self.assertEqual((out/"walker.theme.json").read_bytes(),before)

    def test_partial_sound_and_music_archives(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            source=self.make(root, sprites=False, theme=False, music=False)
            out=root/"sound"
            result=install(source,out)
            self.assertEqual(result,{"sound_effects":1})
            self.assertEqual({p.name for p in out.iterdir()},{"native-sound-scores.json"})
            with zipfile.ZipFile(source,"w") as z:
                z.writestr("pokewalker-menu.wav",sample_wav())
            self.assertEqual(set(validate(source)),{"menu_music"})
            result=subprocess.run([sys.executable,str(ROOT/"tools/asset_pack.py"),"import",str(source),
                                   "--out",str(root/"music")],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertTrue((root/"music/music/track.wav").is_file())

    def test_bad_component_leaves_nothing_installed(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            source=self.make(root,bad_sound=True)
            with self.assertRaisesRegex(ValueError,"invalid or excessive"):
                install(source,root/"bad")
            self.assertFalse((root/"bad").exists())
            for score in ([0,123,6,2,0,127],[6,99,0,127],[6,2],[6,2,0,127,0,127],
                          [120,123]+[60,2]*8+[0,127]):
                with self.assertRaises(ValueError):
                    validate_sound({"schema":1,"format":"native-duration-pitch-pairs","scores":{"move":score}})

    def test_archive_conflicts_and_lengths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            for files in (
                {"pack/manifest.json":"{}","PACK/extra.txt":"x"},
                {"walker.theme.json":"{}","other/native-sound-scores.json":"{}"},
                {"walker.theme.json":"{}","../out":"x"},
                {"walker.theme.json":"{}","bad.txt":b"x"*(2*1024*1024+1)},
                {"walker.theme.json":"{}","dir":"file","dir/child":"x"},
                {"walker.theme.json":"{}","dir/CON.txt":"x"},
                {"walker.theme.json":"{}","directory./x":"x"},
            ):
                archive=root/"bad.zip"
                with zipfile.ZipFile(archive,"w",zipfile.ZIP_DEFLATED) as z:
                    for name,data in files.items():z.writestr(name,data)
                with self.assertRaises(ValueError):
                    with unpack_archive(archive): pass

    def test_music_larger_than_sprite_member_limit(self):
        # 1.2m mono 16-bit samples produce a normal 2.4MB PCM WAV, not a tiny
        # fixture. It must not be subject to the 2MB per-frame safety cap.
        import wave
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            track=root/"track.wav"
            with wave.open(str(track),"wb") as f:
                f.setparams((1,2,8000,0,"NONE","not compressed"))
                f.writeframes(b"\x00\x00"*1200000)
            source=root/"music.zip"
            with zipfile.ZipFile(source,"w",zipfile.ZIP_DEFLATED) as z:
                z.write(track,"music/pokewalker-menu.wav")
            self.assertEqual(validate(source)["menu_music"]["sample_frames"],1200000)


if __name__=="__main__":
    unittest.main()
