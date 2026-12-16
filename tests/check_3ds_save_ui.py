"""Run the real native save preview menu using host stand-ins for libctru."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOCK = ROOT / "tests" / "3ds_save_ui"


def main():
    with tempfile.TemporaryDirectory(prefix="openwalker-save-ui-") as work:
        tmp = Path(work)
        executable = tmp / "test-save-ui"
        subprocess.run([
            *shlex.split(os.environ.get("CXX", "c++")),
            "-std=c++17", "-Wall", "-Wextra", "-Werror",
            f"-I{MOCK}", "-Ihost/include", "-Icore/include", "-Iplatforms/3ds",
            "platforms/3ds/save_manager.cpp", str(MOCK / "save_ui_tests.cpp"),
            "-o", str(executable),
        ], cwd=ROOT, check=True)
        sdcard = tmp / "sdmc:"
        sdcard.mkdir()
        files = {"00-Trial.SAV3": b"synthetic input"}
        for slot in range(10):
            if slot == 3:
                continue
            files[f"{slot+1:02}-Other.sav{slot or ''}"] = b"other slot"
        files.update({"98-Invalid.sav0": b"no", "99-Invalid.sav10": b"no"})
        for name, data in files.items():
            (sdcard / name).write_bytes(data)
        result = subprocess.run([str(executable)], cwd=tmp, check=True,
                                text=True, capture_output=True)
        output = result.stdout
        for required in ("> [S3] 00-Trial.SAV3", "SoulSilver / Isaac"):
            assert required in output, f"Missing UI text: {required!r}"
        for slot in range(10):
            expected = ("00-Trial.SAV3" if slot == 3
                        else f"{slot+1:02}-Other.sav{slot or ''}")
            assert f"[S{slot}] {expected}" in output, f"Missing save slot: {slot}"
        assert "98-Invalid.sav0" not in output and "99-Invalid.sav10" not in output
        assert {f.name: f.read_bytes() for f in sdcard.iterdir()} == files
        config = sdcard / "3ds" / "OpenWalker"
        config.mkdir(parents=True)
        saves = sdcard / "saves"
        saves.mkdir()
        (saves / "00-Trial.SAV3").write_bytes(b"nested save")
        preference = config / "last-save-directory.cfg"

        def picker(mode):
            subprocess.run([str(executable), mode], cwd=tmp, check=True,
                           text=True, capture_output=True)

        picker("select")
        assert preference.read_bytes() == b"sdmc:/saves\n"
        picker("browse")
        assert preference.read_bytes() == b"sdmc:/saves\n"
        picker("restore")  # fresh process, using the remote-source picker
        (saves / "00-Trial.SAV3").unlink()
        saves.rmdir()
        picker("fallback")
        preference.write_bytes(b"sdmc:/3ds/../\n")
        picker("fallback")
        print("Native picker: folder retention across launches, cancellation and missing-folder fallback passed.")
        print("Native read-only UI: save slots, selected Pokémon, route review, and drawing bounds passed.")


if __name__ == "__main__":
    main()
