"""Validate touch scrolling, keyboard focus, capabilities and drawing bounds."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="openwalker-home-menu-") as tmp:
    executable = Path(tmp) / "home-menu-tests"
    subprocess.run([
        *shlex.split(os.environ.get("CXX", "c++")),
        "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-Iplatforms/3ds", "tests/3ds_walker_home_menu_tests.cpp",
        "-o", str(executable),
    ], cwd=ROOT, check=True)
    subprocess.run([str(executable)], check=True)
    print("Native home menu touch, scroll, capability and rendering tests passed.")
