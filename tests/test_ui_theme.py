import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from ui_theme import compile_theme,validate_theme,write_author_assets,slot_specs


class UiThemeTests(unittest.TestCase):
    def test_author_template_and_bad_asset(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            paths=write_author_assets(root)
            self.assertEqual(len(paths),len(slot_specs()))
            (root/"manifest.json").write_text(json.dumps({"schema":1,"ui":paths}))
            template=(ROOT/"examples/ui-theme.json").read_bytes()
            self.assertLessEqual(len(template),64*1024)
            expected=json.loads(template)
            self.assertEqual(compile_theme(root),expected)
            (root/paths["menu.radar"]).write_text("bad pixels")
            with self.assertRaises(ValueError):compile_theme(root)
            with self.assertRaises(ValueError):validate_theme({"schema":1,"icons":{"unknown":"0"}})

    def test_actual_desktop_snapshot(self):
        exe=os.environ.get("OPENWALKER_SMOKE_EXE")
        if not exe:self.skipTest("desktop executable required")
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            custom=root/"theme.json"
            custom.write_text(json.dumps({"schema":1,"icons":{"home.clock":"3"*180}}))
            env={**os.environ,"SDL_VIDEODRIVER":"dummy","SDL_AUDIODRIVER":"dummy"}
            for name,args in (("default",[]),("custom",["--theme",str(custom)])):
                subprocess.run([exe,*args,"--snapshot",str(root/(name+".bmp"))],env=env,check=True,timeout=30)
            self.assertNotEqual((root/"default.bmp").read_bytes(),(root/"custom.bmp").read_bytes())
            actual=subprocess.run([exe,"--dump-theme"],capture_output=True,check=True,text=True)
            self.assertEqual(json.loads(actual.stdout),json.loads((ROOT/"examples/ui-theme.json").read_text()))

    def test_actual_desktop_sound_theme(self):
        exe=os.environ.get("OPENWALKER_SMOKE_EXE")
        if not exe:self.skipTest("desktop executable required")
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/"native-sound-scores.json"
            names="confirm back move radar-response failure found completion success score-8 peer-play battle-encounter hit dodge critical escape throw".split()
            path.write_text(json.dumps({"schema":1,"format":"native-duration-pitch-pairs",
                                       "scores":{name:[120,123,6,2,0,127] for name in names}}))
            env={**os.environ,"SDL_VIDEODRIVER":"dummy","SDL_AUDIODRIVER":"dummy"}
            good=subprocess.run([exe,"--smoke-test","--sound-theme",str(path)],env=env,
                                check=True,capture_output=True,text=True,timeout=30)
            self.assertNotIn("Sound theme ignored",good.stderr)
            path.write_text("{}")
            bad=subprocess.run([exe,"--smoke-test","--sound-theme",str(path)],env=env,
                               check=True,capture_output=True,text=True,timeout=30)
            self.assertIn("Sound theme ignored",bad.stderr)


if __name__=="__main__":unittest.main()
