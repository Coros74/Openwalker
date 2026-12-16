"""Mock NDSP + framebuffers and verify exact intro, loop, and progress cleanup."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    wave = directory / "picker.wav"
    def chunk(name, data):
        return name + struct.pack("<I", len(data)) + data
    fmt = chunk(b"fmt ", struct.pack("<HHIIHH", 1, 1, 44100, 88200, 2, 16))
    data = chunk(b"data", struct.pack("<300h", *range(300)))
    smpl = chunk(b"smpl", struct.pack("<15I",0,0,0,0,0,0,0,1,0,0,0,3,299,0,0))
    payload = b"WAVE" + fmt + data + smpl
    wave.write_bytes(b"RIFF" + struct.pack("<I", len(payload)) + payload)
    exe = directory / "music-ui"
    subprocess.run([
        *shlex.split(os.environ.get("CXX", "c++")),
        "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-Itests/3ds_picker_music", "-Iplatforms/3ds",
        "tests/3ds_picker_music/music_tests.cpp", "platforms/3ds/asset_music.cpp",
        "-o", str(exe),
    ], cwd=root, check=True)
    subprocess.run([str(exe), str(wave)], check=True)
print("Native transfer UI and fully buffered picker music passed.")
