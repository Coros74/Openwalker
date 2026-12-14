#!/usr/bin/env python3
"""Inspect an HGSS save and create a read-only OpenWalker preview session."""
import argparse
import json
from pathlib import Path
import secrets

from save_handler.hgss import HGSSSave
from save_handler.preview import prepare, route_catalog


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    inspect = sub.add_parser("inspect", help="list trainer, PC boxes, and unlocked courses")
    inspect.add_argument("save", type=Path)
    inspect.add_argument("--json", action="store_true", help="report structured data")
    preview = sub.add_parser("preview", help="export test session without editing the save")
    preview.add_argument("save", type=Path)
    preview.add_argument("--box", type=int, required=True, help="PC box number (1-18)")
    preview.add_argument("--slot", type=int, required=True, help="slot number (1-30)")
    preview.add_argument("--course", type=int, required=True, help="unlocked course ID (0-26)")
    preview.add_argument("--sprite-pack", type=Path, help="extractor pack ZIP, directory or manifest.json")
    preview.add_argument("--seed", type=int, default=None)
    preview.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    try:
        save = HGSSSave.read(args.save)
        if args.action == "inspect":
            result = save.inspect()
            catalog = route_catalog()
            result["courses"] = [{"id": i, "name": catalog[i][1]["name"]}
                                 for i in save.walker["unlocked_routes"]]
            if args.json:
                print(json.dumps(result, indent=2))
            else:
                t, w = result["trainer"], result["walker"]
                print(f'{t["game"]}: {t["name"]} (TID {t["tid"]:05d})')
                print(f'Native save sector {save.sector}, counter {save.counter}. '
                      f'Watts {w["watts"]}, steps {w["steps"]}.')
                if w["native_companion_present"] or w["state"] == 2:
                    print("Native Pokéwalker companion present; preview blocked.")
                print("\nUnlocked courses:")
                for c in result["courses"]:
                    print(f'  {c["id"]:2}: {c["name"]}')
                print("\nPC Pokémon (box:slot, name, level):")
                for p in result["pokemon"]:
                    print(f'  {p["box"]:2}:{p["slot"]:02}  {p["name"]:12} '
                          f'Lv {p["level"]:3}'+ ("  [EGG]" if p["egg"] else ""))
                for error in result["invalid_slots"]:
                    print(f'  {error["box"]}:{error["slot"]}  INVALID: {error["error"]}')
                print("\nRead-only. Source save not changed.")
        else:
            seed = args.seed if args.seed is not None else secrets.randbits(32)
            session = prepare(save, args.box, args.slot, args.course, seed=seed,
                              sprite_pack=args.sprite_pack)
            encoded = json.dumps(session, separators=(",", ":"), ensure_ascii=True) + "\n"
            if len(encoded) > 128 * 1024:
                raise ValueError("session exceeds 128 KiB")
            # Exclusive creation prevents overwriting a save, sprite or profile.
            with args.out.open("x", encoding="ascii", newline="\n") as f:
                f.write(encoded)
            print(f'Preview session: {session["companion"]["name"]} on {session["route"]["name"]}')
            print(f"Wrote {args.out}; original save unchanged. This is not a real transfer.")
    except (ValueError, OSError) as e:
        parser.exit(1, f"HGSS save error: {e}\n")


if __name__ == "__main__":
    main()
