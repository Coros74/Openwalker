"""Build a read-only test session using the host-owned HGSS route and art pack."""
from pathlib import Path

from build_session import build_from_record, within
from route_data import load_json, route

ROUTES = Path(__file__).resolve().parents[2] / "content/hgss/routes"


def route_catalog():
    catalog = {}
    for path in sorted(ROUTES.glob("*.json")):
        info = route(load_json(path))
        identifier = int(info["id"])
        if identifier in catalog or info["catalog"] != "hgss":
            raise ValueError("invalid installed HGSS route catalog")
        catalog[identifier] = path, info
    if set(catalog) != set(range(27)):
        raise ValueError("incomplete installed HGSS route catalog")
    return catalog


def resolve_pack(path, background):
    if path is None:
        return None, None
    manifest = Path(path)
    if manifest.is_dir():
        manifest = manifest / "manifest.json"
    # The extractor's species manifest and route background index are separate.
    index_path = manifest.parent / "route-backgrounds.json"
    if not index_path.exists():
        return manifest, None  # species-only pack; use built-in route placeholder
    index = load_json(index_path)
    if not isinstance(index, dict) or index.get("schema") != 1 or index.get("catalog") != "hgss":
        raise ValueError("invalid extractor route background index")
    backgrounds = index.get("backgrounds")
    if not isinstance(backgrounds, dict):
        raise ValueError("invalid route background mapping")
    if str(background) not in backgrounds:
        return manifest, None  # partial route pack; use built-in route placeholder
    return manifest, within(manifest.parent, backgrounds[str(background)])


def prepare(save, box, slot, course, *, seed, sprite_pack=None):
    """Do not send, remove or return a Pokémon. Produce a sandbox preview."""
    if sprite_pack and Path(sprite_pack).suffix.lower() == ".zip":
        from sprite_pack import source_manifest
        with source_manifest(sprite_pack) as manifest:
            return prepare(save, box, slot, course, seed=seed, sprite_pack=manifest)
    native = save.walker
    if native["native_companion_present"] or native["state"] == 2:
        raise ValueError("native Pokéwalker already has an outgoing companion; return it in HGSS first")
    catalog = route_catalog()
    if course not in native["unlocked_routes"] or course not in catalog:
        raise ValueError("the selected course is not unlocked in this save")
    mon = save.mon(box, slot)
    if mon is None:
        raise ValueError("selected PC box slot is empty")
    if mon.egg:
        raise ValueError("an egg cannot go for a walk")
    route_path, info = catalog[course]
    manifest, background = resolve_pack(sprite_pack, info["background_id"])
    result = build_from_record(route_path, seed, save.trainer["name"],
                               mon.companion(), manifest, background, *mon.types)
    # Unknown host metadata is preserved by the existing session cache.
    # It is NOT a receipt, authentication token, or permission to edit a save.
    result["trainer"].update(save.trainer)
    result["host_preview"] = True
    return result
