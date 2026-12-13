"""Generated audio samples only, no copyrighted song."""
import json
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest
import wave

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from menu_music import import_music, load_music, configure, inspect_audio


def riff(tag,payload):
    return tag+struct.pack("<I",len(payload))+payload+(b"\0" if len(payload)&1 else b"")


def sample_wav(loop=True):
    fmt=struct.pack("<HHIIHH",1,1,8000,16000,2,16)
    samples=struct.pack("<32h",*range(32))
    smpl=struct.pack("<15I",0,0,125000,60,0,0,0,1,0,0,0,4,23,0,0)
    payload=b"WAVE"+riff(b"fmt ",fmt)+riff(b"data",samples)+(riff(b"smpl",smpl) if loop else b"")
    return riff(b"RIFF",payload)


def fake_mp3():
    # Structural frame fixture (not a real recording or a decoder test).
    # MPEG1 layer III, 128 kbps, 44100 Hz, stereo, 417 bytes/frame.
    frame=bytes.fromhex("fffb9000")+bytes(413)
    return b"ID3\x03\0\0\0\0\0\0"+frame*3+b"TAG"+bytes(125)


class MusicTests(unittest.TestCase):
    def test_import_wav_preserves_bytes_loop_and_separate_settings(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t)
            src=root/"music.wav";src.write_bytes(sample_wav())
            dst=root/"private"
            m=import_music(src,dst)
            self.assertEqual(m["media"]["loop"],[4,24])
            self.assertEqual((dst/"track.wav").read_bytes(),src.read_bytes())
            self.assertEqual(configure(dst,volume=25,enabled=False)["volume"],25)
            self.assertFalse(load_music(dst)["enabled"])
            self.assertEqual(load_music(dst)["media"],m["media"])
            with self.assertRaises(OSError):import_music(src,dst)
            self.assertEqual(src.read_bytes(),sample_wav())
            with self.assertRaises(ValueError):configure(dst,volume=101)

    def test_import_mp3_and_reject_invalid_tracks(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t)
            src=root/"custom.mp3";src.write_bytes(fake_mp3())
            dst=root/"private"
            m=import_music(src,dst,enabled=False)
            self.assertEqual(m["media"]["sample_rate"],44100)
            self.assertEqual(m["media"]["sample_frames"],3456)
            self.assertIsNone(m["media"]["loop"])
            self.assertEqual((dst/"track.mp3").read_bytes(),fake_mp3())
            for data,suffix in ((b"fake",".mp3"),(fake_mp3()[:-129],".mp3"),(sample_wav()[:-1],".wav"),(b"other",".ogg")):
                with self.assertRaises(ValueError):inspect_audio(data,suffix)
            (dst/"track.mp3").write_bytes(b"tampered")
            with self.assertRaises(ValueError):load_music(dst)

    def test_real_encoded_mp3_if_ffmpeg_present(self):
        encoder=shutil.which("ffmpeg")
        if not encoder:self.skipTest("optional MP3 encoder not installed")
        with tempfile.TemporaryDirectory() as t:
            root=Path(t); src=root/"original-tone.mp3"
            made=subprocess.run([encoder,"-hide_banner","-loglevel","error","-f","lavfi","-i",
                "sine=frequency=660:duration=1.1","-c:a","libmp3lame","-q:a","4",str(src)],capture_output=True)
            if made.returncode:self.skipTest("optional libmp3lame encoder unavailable")
            result=import_music(src,root/"local")
            self.assertEqual(result["media"]["format"],"mp3")
            self.assertEqual(result["media"]["sample_rate"],44100)
            self.assertEqual((root/"local"/"track.mp3").read_bytes(),src.read_bytes())

    def test_cli_and_wav_without_loop(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t)
            src=root/"song.wav"
            with wave.open(str(src),"wb") as f:
                f.setparams((2,2,44100,0,"NONE","not compressed"))
                f.writeframes(bytes(128))
            cmd=[sys.executable,str(ROOT/"tools/menu_music.py")]
            dst=root/"imported"
            r=subprocess.run(cmd+["import",str(src),"--out",str(dst)],check=True,capture_output=True,text=True)
            self.assertIsNone(json.loads(r.stdout)["media"]["loop"])
            r=subprocess.run(cmd+["settings",str(dst),"--disable","--volume","42"],check=True,capture_output=True,text=True)
            self.assertEqual((json.loads(r.stdout)["enabled"],json.loads(r.stdout)["volume"]),(False,42))


if __name__=="__main__":
    unittest.main()
