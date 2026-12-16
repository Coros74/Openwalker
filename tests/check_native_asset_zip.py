#!/usr/bin/env python3
"""Exercise the native ZIP import and SD slot store against generated packs."""
import json
import subprocess
import sys
import struct
import zlib
import tempfile
import warnings
import zipfile
from pathlib import Path

cli = Path(sys.argv[1]).resolve()
icon = subprocess.check_output([str(cli), "template"])
sound = json.dumps({"schema": 1, "format": "native-duration-pitch-pairs", "scores": {"move": [8, 0, 0, 127]}})
names = ("walker.theme.json", "native-sound-scores.json")

with tempfile.TemporaryDirectory() as temp:
    directory = Path(temp)
    base = directory / "assets"
    archive = directory / "pack.zip"

    def install(items, succeed=True, compression=zipfile.ZIP_DEFLATED):
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            with zipfile.ZipFile(archive, "w", compression=compression) as z:
                for name, data in items:
                    z.writestr(name, data)
        p = subprocess.run([str(cli), "install", str(base), str(archive)], capture_output=True, text=True)
        assert (p.returncode == 0) == succeed, (items[0][0], p.returncode, p.stderr)
        assert p.stdout or p.stderr
        return p.stdout.strip()

    def inspect():
        return subprocess.check_output([str(cli), "inspect", str(base)], text=True).strip()

    assert inspect().startswith("0 0 ")
    assert install([("Extracted/" + names[0], icon), ("Extracted/manifest.json", '{"ui":{}}'),
                    ("Extracted/music/pokewalker-menu.wav", "ignored")]) == "1 0 1 1"
    assert inspect().startswith("1 0 ")
    assert install([(names[1], sound)], compression=zipfile.ZIP_STORED) == "0 1 0 0"
    checkpoint = inspect()
    assert checkpoint.startswith("1 1 ")
    for items in [
        [("../" + names[0], icon)],
        [(names[0], icon), ("asset/../x", "bad")],
        [(names[0], icon), ("asset\\x", "bad")],
        [(names[0], icon), ("asset//x", "bad")],
        [(names[0], icon), ("aUX.png", "bad")],
        [(names[0], icon), (names[0], icon)],
        [(names[0], icon), (names[0].upper(), icon)],
        [(names[0], icon), ("nested/file", b""), ("NESTED/other", b"")],
        [(names[0], icon), ("nested/file", b""), ("nested", b"")],
        [(names[0], icon), ("other/" + names[1], sound)],
        [(names[0], "")],
        [(names[0], icon), (names[1], "invalid JSON")],
        [(names[0], b" " * 65537)],
        [(names[0], icon), ("big", b" " * (2 * 1024 * 1024 + 1))],
        [("manifest.json", "{}")],
    ]:
        install(items, False)
        assert inspect() == checkpoint
    symlink = zipfile.ZipInfo("link")
    symlink.create_system = 3
    symlink.external_attr = 0o120777 << 16
    install([(names[0], icon), (symlink, "/elsewhere")], False)
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as z:
        z.writestr(names[0], icon)
    blob = bytearray(archive.read_bytes())
    start = 30 + int.from_bytes(blob[26:28], "little") + int.from_bytes(blob[28:30], "little")
    blob[start] ^= 32
    archive.write_bytes(blob)
    p = subprocess.run([str(cli), "install", str(base), str(archive)], capture_output=True, text=True)
    assert p.returncode == 1 and "corrupt" in p.stderr
    assert inspect() == checkpoint
    # Third successful write targets slot 1, preserving prior slot 0.
    assert install([(names[1], sound + "\n")]) == "0 1 0 0"
    (directory / "assets.1").write_bytes(b"OWA1\xff")
    assert inspect() == checkpoint

    def png(w, h, color):
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress((b"\0" + bytes(color) * w) * h)) + chunk(b"IEND", b""))

    def art():
        return subprocess.check_output([str(cli), "art", str(base)], text=True).strip()

    manifest = {"schema": 1, "species_namespace": "national", "entries": [
        {"species": 1, "large": ["base.png", "base.png"], "small": ["small.txt", "small.txt"]},
        {"species": 1, "form": 1, "large": ["different.png", "base.png"]},
    ]}
    routes = {"schema": 1, "catalog": "hgss", "backgrounds": {"1": "route.png"}}
    files = [("manifest.json", json.dumps(manifest)), ("base.png", png(64,48,(255,255,255,255))),
             ("small.txt", ("1"*32+"\n")*24), ("different.png", png(64,48,(0,0,0,255)))]
    assert art() == "-1 -1 -1 -1"
    install(files)
    assert art() == "3 0 1 -1"  # exact form wins; small independently inherits wildcard
    install([("custom/route-backgrounds.json", json.dumps(routes)),
             ("custom/route.png", png(32,24,(0,0,0,0)))])
    assert art() == "3 0 1 255"  # partial import preserves sprites; transparency retained
    assert inspect() == checkpoint
    install(files[:-1] + [("different.png", png(32,24,(0,0,0,255)))], False)
    install(files[:-1] + [("different.png", b"not a PNG")], False)
    manifest["entries"].append(manifest["entries"][1])
    install([("manifest.json", json.dumps(manifest))] + files[1:], False)
    manifest["entries"].pop()
    manifest["entries"][1]["large"] = ["../different.png", "base.png"]
    install([("manifest.json", json.dumps(manifest))] + files[1:], False)
    assert art() == "3 0 1 255"
    def box():
        return subprocess.check_output([str(cli), "box", str(base)], text=True).strip()

    # Preserve existing monochrome art and route backgrounds when installing
    # a box-only pack; resolve the exact form and both imported color frames.
    assert box() == "-1 -1"
    boxes = {"schema": 1, "species_namespace": "national", "entries": [
        {"species": 1, "box": ["red.png", "red.png"]},
        {"species": 1, "form": 1, "box": ["green.rgba", "transparent.png"]}
    ]}
    color_files = [
        ("manifest.json", json.dumps(boxes)),
        ("red.png", png(32,32,(255,0,0,255))),
        ("green.rgba", ("00ff00ff"*32+"\n")*32),
        ("transparent.png", png(32,32,(0,0,255,0)))
    ]
    assert install(color_files) == "0 0 0 0"
    assert box() == f"{0x8000 | (31<<5)} 0"
    assert art() == "3 0 1 255" and inspect() == checkpoint
    # OWA3 reload retains all assets, including exact color/opacity.
    install([(names[0], icon)])
    assert box() == f"{0x8000 | (31<<5)} 0"
    for name, invalid in [("green.rgba", "zz"*4096), ("red.png", png(32,24,(255,0,0,255)))]:
        install([(n, invalid if n==name else d) for n,d in color_files], False)
        assert box() == f"{0x8000 | (31<<5)} 0"
    boxes["entries"].append(boxes["entries"][1])
    install([("manifest.json",json.dumps(boxes))]+color_files[1:], False)
    boxes["entries"].pop()
    assert box() == f"{0x8000 | (31<<5)} 0"
    # Legacy OWA2 slot can still be reopened before a new color pack is imported.
    legacy = directory / "legacy"
    legacy_fields=struct.pack("<4sIIIII",b"OWA2",1,len(icon),0,0,0)
    legacy.with_suffix(".1").write_bytes(legacy_fields+struct.pack("<I",zlib.crc32(icon,zlib.crc32(legacy_fields)))+icon)
    assert subprocess.check_output([str(cli),"inspect",str(legacy)],text=True).startswith("1 0 ")
    assert subprocess.check_output([str(cli),"box",str(legacy)],text=True).strip()=="-1 -1"
    def wav(loop_end):
        def chunk(name, data):
            return name + struct.pack("<I", len(data)) + data + bytes(len(data) % 2)
        payload = (b"WAVE" + chunk(b"fmt ", struct.pack("<HHIIHH", 1, 2, 44100, 176400, 4, 16)) +
                   chunk(b"data", bytes(3200)) +
                   chunk(b"smpl", struct.pack("<15I", 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 100, loop_end, 0, 0)))
        return b"RIFF" + struct.pack("<I", len(payload)) + payload

    music_path = Path(str(base) + ".picker.wav")
    for member, data, valid in [
        ("wrapped/music/pokewalker-menu.wav", wav(699), True),
        ("pokewalker-menu.wav", wav(900), False),
        ("music/pokewalker-menu.mp3", bytes(4096), False),
    ]:
        with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr(member, data)
        p = subprocess.run([str(cli), "install-music", str(base), str(archive)], capture_output=True, text=True)
        assert (p.returncode == 0) == valid, p.stderr
        if valid:
            assert p.stdout.strip() == "2 44100 100 700"
        assert music_path.read_bytes() == wav(699)
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr(names[0], icon)
        z.writestr(names[1], sound)
        z.writestr("music/pokewalker-menu.wav", wav(799))
    result = subprocess.check_output([str(cli), "install-music", str(base), str(archive)], text=True)
    assert result.strip() == "2 44100 100 800"
    assert inspect() == checkpoint
    assert art() == "3 0 1 255"
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as z:
        z.writestr("pokewalker-menu.wav", wav(699))
    blob = bytearray(archive.read_bytes())
    payload_start = 30 + int.from_bytes(blob[26:28], "little") + int.from_bytes(blob[28:30], "little")
    blob[payload_start + 100] ^= 17
    archive.write_bytes(blob)
    result = subprocess.run([str(cli), "install-music", str(base), str(archive)], capture_output=True, text=True)
    assert result.returncode != 0
    assert music_path.read_bytes() == wav(799)
    assert not music_path.with_suffix(".wav.tmp").exists()
print("Native ZIP categories, indexed text and PNG lookup, path/CRC validation, atomic fallback and restart persistence passed.")
