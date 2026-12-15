"""Round-trip a disposable TWiLight test copy using the native local adapter."""
from pathlib import Path
import subprocess
import sys
import tempfile
from test_hgss_save import fixture

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        original = Path(root) / "original.sav"
        raw = bytes(fixture())
        original.write_bytes(raw)
        subprocess.run([sys.argv[1], root, str(original)], check=True)
        assert original.read_bytes() == raw
        print("Native local departure, persisted walk and return completed; original unchanged.")
