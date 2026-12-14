#!/usr/bin/env python3
"""Validate/install recognized content from one OpenWalker Extractor ZIP."""
from contextlib import contextmanager
import argparse
import json
from pathlib import Path
import shutil
import zipfile

from asset_archive import unpack_archive
from menu_music import import_music, inspect_audio
from route_data import load_json
from sprite_pack import inspect_manifest, import_pack
from ui_theme import validate_theme, compile_theme

SOUND_NAMES = {
    "move", "confirm", "back", "radar-response", "failure", "found",
    "completion", "success", "score-8", "peer-play", "battle-encounter",
    "hit", "dodge", "critical", "escape", "throw",
}
# Native compare divisors and 16-bit timer arithmetic match the C++ portable
# sound_theme decoder. Validation here only bounds scores, never renders.
COMPARES = (
    0xf4,0xe6,0xd9,0xcd,0xc2,0xb7,0xac,0xa3,0x9a,0x91,0x89,0x81,
    0x7a,0x73,0x6c,0x66,0x61,0x5b,0x56,0x51,0x4d,0x48,0x44,0x40,
    0x3d,0x39,0x36,0x33,0x30,0x2d,0x2b,0x28,0x26,0x24,0x22,0x20,
    0x1e,0x1c,0x1a,0x19,0x17,0x16,
)


def validate_sound(obj):
    if (type(obj) is not dict or set(obj) != {"schema", "format", "scores"}
            or type(obj["schema"]) is not int or obj["schema"] != 1
            or obj["format"] != "native-duration-pitch-pairs"
            or type(obj["scores"]) is not dict or not obj["scores"].keys() <= SOUND_NAMES):
        raise ValueError("invalid sound theme schema")
    for slot, score in obj["scores"].items():
        if (type(score) is not list or not 2 <= len(score) <= 240 or len(score) % 2
                or any(type(b) is not int or not 0 <= b <= 255 for b in score)):
            raise ValueError(f"{slot}: invalid sound score bytes")
        tempo, previous_period, total = 120, 0, 0
        legato_before, terminal = False, False
        for i in range(0, len(score), 2):
            duration, raw = score[i:i+2]
            pitch, legato = raw & 127, bool(raw & 128)
            if pitch in (126, 127):
                terminal = i + 2 == len(score)
                break
            if pitch == 123:
                if not duration or i + 2 >= len(score) or score[i+3] & 127 == 123:
                    break
                tempo, legato_before = duration, legato
                continue
            rest = pitch == 125
            if not rest and pitch >= len(COMPARES):
                break
            compare = 2 if rest else COMPARES[pitch]
            budget = 81920 * duration // tempo
            periods = ((budget - (320 if not rest and not legato else 0)) & 65535) // compare
            if rest:
                previous_period = 0
            elif not legato_before or not previous_period:
                previous_period = compare + 1
            total += periods * (1 if rest else previous_period) + (321 if not rest and not legato else 0)
            if total > 32768 * 8:
                break
            legato_before = legato
        if not terminal:
            raise ValueError(f"{slot}: invalid or excessive sound score")
    return obj


@contextmanager
def bundle_root(source):
    source = Path(source)
    if source.is_dir():
        yield source
    elif source.suffix.lower() == ".zip":
        with unpack_archive(source) as root:
            yield root
    else:
        raise ValueError("choose a ZIP archive or extracted folder")


def inspect(root):
    """Recognize explicit component filenames; unrelated files never install."""
    root = Path(root)
    summary, data = {}, {}
    manifest = root / "manifest.json"
    if manifest.is_file():
        raw = load_json(manifest, limit=1024*1024)
        if not isinstance(raw, dict):
            raise ValueError("invalid pack manifest")
        if "entries" in raw:
            summary["sprites"] = inspect_manifest(manifest)[0]
            data["sprites"] = manifest
        elif "ui" not in raw:
            raise ValueError("unrecognized manifest.json content")
        if raw.get("ui") and not (root/"walker.theme.json").is_file():
            data["icons"] = compile_theme(manifest)
    theme = root / "walker.theme.json"
    if theme.is_file():
        data["icons"] = validate_theme(load_json(theme, limit=65536))
    if "icons" in data:
        summary["interface_icons"] = len(data["icons"]["icons"])
    sound = root / "native-sound-scores.json"
    if sound.is_file():
        data["sounds"] = validate_sound(load_json(sound, limit=16384))
        summary["sound_effects"] = len(data["sounds"]["scores"])
    tracks = [root / folder / ("pokewalker-menu." + ext)
              for folder in ("", "music") for ext in ("wav", "mp3")
              if (root / folder / ("pokewalker-menu." + ext)).is_file()]
    if len(tracks) > 1:
        raise ValueError("ambiguous menu music: include one track")
    if tracks:
        from save_handler.source import read_bytes
        from menu_music import MAX_BYTES
        track = tracks[0]
        summary["menu_music"] = inspect_audio(read_bytes(track, MAX_BYTES), track.suffix)
        data["music"] = track
    if not data:
        raise ValueError("no supported OpenWalker asset components found")
    return summary, data


def validate(source):
    with bundle_root(source) as root:
        return inspect(root)[0]


def install(source, destination):
    """Publish a new local content directory. Never replace another pack/save."""
    destination = Path(destination)
    if destination.exists() or destination.is_symlink():
        raise ValueError("destination pack already exists")
    with bundle_root(source) as root:
        summary, data = inspect(root)
        # Reserve the directory before writing. On any failure remove our
        # newly-created directory, not the source or a pre-existing install.
        if "sprites" in data:
            import_pack(data["sprites"], destination)
        else:
            destination.mkdir(mode=0o700, exist_ok=False)
        try:
            for key, name in (("icons", "walker.theme.json"), ("sounds", "native-sound-scores.json")):
                if key in data:
                    out = destination / name
                    # Referenced sprite paths cannot masquerade as component docs.
                    with out.open("x", encoding="ascii") as f:
                        json.dump(data[key], f, separators=(",", ":"), ensure_ascii=True)
                        f.write("\n")
            if "music" in data:
                import_music(data["music"], destination/"music")
        except Exception:
            shutil.rmtree(destination)
            raise
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    check = sub.add_parser("validate")
    check.add_argument("source", type=Path)
    add = sub.add_parser("import")
    add.add_argument("source", type=Path)
    add.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = validate(args.source) if args.action == "validate" else install(args.source, args.out)
        print(json.dumps(result, indent=2))
        if args.action == "import":
            print(f"Imported assets: {args.out}")
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile) as exc:
        parser.exit(1, f"Asset pack error: {exc}\n")


if __name__ == "__main__":
    main()
