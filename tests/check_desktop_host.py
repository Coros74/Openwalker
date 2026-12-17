"""Run the desktop host model against fictional raw HGSS saves."""
from pathlib import Path
import subprocess
import os
import sys
import tempfile
from test_hgss_save import fixture

with tempfile.TemporaryDirectory() as root:
    path = Path(root)
    source = path / "playthrough.sav7"
    source.write_bytes(fixture())
    if sys.argv[1] == "--ui":
        original = source.read_bytes()
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
                   XDG_DATA_HOME=str(path / "xdg"), APPDATA=str(path / "appdata"))
        subprocess.run([sys.argv[2], "--save-manager-smoke", str(source)], check=True, env=env, timeout=12)
        assert original == source.read_bytes(), "Review and cancellation cannot change the game save."
        idle = str(path / "idle")
        for _ in range(2):  # first launch and persisted idle profile
            subprocess.run([sys.argv[2], "--desktop-idle-smoke", idle], check=True, env=env, timeout=12)
        assert not (path / "idle.session.json").exists(), "An unlinked desktop must not persist a demo session."
    else:
        subprocess.run([*sys.argv[1:], str(source), str(path / "data")], check=True)
