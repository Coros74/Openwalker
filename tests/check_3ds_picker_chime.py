"""Check the native PCM against the Android PickerChime reference formula."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "check"
    subprocess.run([
        *shlex.split(os.getenv("CXX", "c++")),
        "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-Iplatforms/3ds", "-x", "c++", "-", "-o", str(binary),
    ], input=r"""
#include "picker_chime.hpp"
#include <array>
#include <cassert>
using namespace pwx::platform;
int main() {
    static_assert(kPickerChimeRate == 44100 && kPickerChimeFrames == 11466);
    static_assert(pickerChimeGain(0) == 0.f);
    static_assert(pickerChimeGain(1) == .4f && pickerChimeGain(2) == .8f);
    std::array<std::int16_t, kPickerChimeFrames> pcm{};
    synthesizePickerChime(pcm.data());
    assert(pcm.front() == 0 && pcm.back() == 0);
    std::uint32_t hash=2166136261u;
    for(const auto sample:pcm) {
        const auto bits=static_cast<std::uint16_t>(sample);
        hash=(hash^(bits&255u))*16777619u;
        hash=(hash^(bits>>8))*16777619u;
    }
    // FNV-1a of little-endian samples from the Android waveform formula.
    assert(hash == 0xa12b9f1fu);
}
""", text=True, cwd=root, check=True)
    subprocess.run([str(binary)], check=True)
print("Native picker chime matches the Android synthesized PCM reference.")
