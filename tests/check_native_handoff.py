"""Exercise encrypted handoff with a generated HGSS save, never personal data."""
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
        example = Path(__file__).resolve().parents[1] / "examples" / "custom-session.json"
        subprocess.run([sys.argv[1], str(example), str(path)], check=True)
        assert path.read_bytes() == raw
        print("Independent fixture unchanged after real native save and TLS handoff.")
