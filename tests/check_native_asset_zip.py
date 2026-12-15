#!/usr/bin/env python3
"""Exercise the native ZIP import and SD slot store against generated packs."""
import json
import subprocess
import sys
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
    assert install([("Extracted/" + names[0], icon), ("Extracted/manifest.json", "{}"),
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
print("Native ZIP categories, path/CRC validation, atomic fallback and restart persistence passed.")
