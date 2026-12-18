"""Round-trip a disposable TWiLight test copy using the native local adapter."""
from pathlib import Path
import subprocess
import sys
import tempfile
from test_hgss_save import fixture, finish

if __name__ == "__main__":
    for extension in (".sav", ".SaV10", ".sav12"):
        with tempfile.TemporaryDirectory() as root:
            original = Path(root) / "original.sav"
            raw = bytes(fixture())
            original.write_bytes(raw)
            other = Path(root) / "other.sav"
            other_raw = bytearray(raw)
            other_raw[0x40000 + 0x74] ^= 1
            finish(other_raw, 0x40000, 0xF628, 3, 0)
            other.write_bytes(other_raw)
            subprocess.run([sys.argv[1], root, str(original), extension, str(other)], check=True)
            assert original.read_bytes() == raw
            backups = list((Path(root) / "backup").glob("*/original.sav"))
            assert len(backups) == 9
            assert any(backup.read_bytes() == raw for backup in backups)
            assert all(backup.with_name("verified.txt").is_file() for backup in backups)
            print(f"Native local {extension} departure, registered empty rewards, wild join and replacement completed; source fixture unchanged.")
