"""Round-trip a disposable TWiLight test copy using the native local adapter."""
from pathlib import Path
import subprocess
import sys
import tempfile
from test_hgss_save import fixture

if __name__ == "__main__":
    for extension in (".sav", ".SaV10", ".sav12"):
        with tempfile.TemporaryDirectory() as root:
            original = Path(root) / "original.sav"
            raw = bytes(fixture())
            original.write_bytes(raw)
            subprocess.run([sys.argv[1], root, str(original), extension], check=True)
            assert original.read_bytes() == raw
            backups = list((Path(root) / "backup").glob("*/original.sav"))
            assert len(backups) == 6
            assert any(backup.read_bytes() == raw for backup in backups)
            assert all(backup.with_name("verified.txt").is_file() for backup in backups)
            print(f"Native local {extension} departure, registered empty rewards, wild join and replacement completed; source fixture unchanged.")
