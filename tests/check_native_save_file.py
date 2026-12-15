"""Run native file/backup/transaction checks using a disposable generated HGSS save."""
from pathlib import Path
import subprocess
import sys
import tempfile
from test_hgss_save import fixture

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        path = Path(root) / "TwiLight-fixture.sav"
        raw = bytes(fixture())
        path.write_bytes(raw)
        subprocess.run([sys.argv[1], str(path)], check=True)
        assert path.read_bytes() == raw
        print("Independent synthetic HGSS file unchanged after native backup, interruption and recovery checks.")
