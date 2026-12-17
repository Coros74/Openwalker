"""Run the desktop host model against fictional raw HGSS saves."""
from pathlib import Path
import subprocess
import sys
import tempfile
from test_hgss_save import fixture

with tempfile.TemporaryDirectory() as root:
    path = Path(root)
    source = path / "playthrough.sav7"
    source.write_bytes(fixture())
    subprocess.run([*sys.argv[1:], str(source), str(path / "data")], check=True)
