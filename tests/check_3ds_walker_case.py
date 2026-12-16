"""Exercise the native case compositor and device-local preference."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="openwalker-case-") as tmp:
    executable = Path(tmp) / "case-tests"
    subprocess.run([
        *shlex.split(os.environ.get("CXX", "c++")),
        "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-Icore/include", "-Iplatforms/3ds",
        "tests/3ds_walker_case_tests.cpp", "core/src/framebuffer.cpp",
        "-o", str(executable),
    ], cwd=ROOT, check=True)
    subprocess.run([str(executable), str(Path(tmp) / "walker-case.cfg")], check=True)
    print("Native case palettes, LCD preservation, and preference recovery passed.")
