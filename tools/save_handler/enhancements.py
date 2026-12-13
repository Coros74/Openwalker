"""Versioned, host-side enhancement choices.

The registry is independent of a save format or transport. New walks opt in
per feature; the host snapshots a validated policy at departure. Preference
files are only suggestions for future walks, never authorities for returns.
"""
from dataclasses import dataclass
import json
from pathlib import Path

from .source import canonical, durable_file, read_bytes

SCHEMA = 1
UNCAPPED_WALKING_XP = "uncapped-walking-xp"
NO_SLEEP = "no-sleep"
WALKING_FRIENDSHIP = "walking-friendship"
PREFERENCE_LIMIT = 16 * 1024


@dataclass(frozen=True)
class Enhancement:
    id: str
    title: str
    description: str
    games: tuple[str, ...]


REGISTRY = (
    Enhancement(UNCAPPED_WALKING_XP, "Uncapped walking XP",
                "Earn one XP per step, allowing multiple levels in a single walk (up to level 100). Does not trigger move learning or evolution.",
                ("hgss",)),
    Enhancement(WALKING_FRIENDSHIP, "Walking friendship",
                "Apply the HGSS 50% friendship chance per 128 real steps when returning (up to 255), instead of the single stroll bonus.",
                ("hgss",)),
    Enhancement(NO_SLEEP, "No Sleep",
                "Keep the simulated walker LCD active without holding the wake button. Does not change device screen locking.",
                ("hgss",)),
)


def available(game="hgss"):
    """Machine-readable metadata for the CLI and future graphical picker."""
    return tuple(option for option in REGISTRY if game in option.games)


def policy(enabled=(), *, game="hgss"):
    ids = list(enabled)
    known = {option.id for option in available(game)}
    if any(type(i) is not str or i not in known for i in ids):
        raise ValueError("unknown or unsupported enhancement")
    if len(set(ids)) != len(ids):
        raise ValueError("duplicate enhancement")
    return {"schema": SCHEMA, "enabled": sorted(ids)}


def validate_policy(value, *, game="hgss"):
    if (type(value) is not dict or set(value) != {"schema", "enabled"} or
            type(value["schema"]) is not int or value["schema"] != SCHEMA or
            type(value["enabled"]) is not list):
        raise ValueError("invalid enhancement policy")
    result = policy(value["enabled"], game=game)
    if result != value:
        raise ValueError("enhancement policy must be canonical")
    return result


def legacy_policy():
    """Schema-1 journals predate preferences and always used uncapped XP."""
    return policy((UNCAPPED_WALKING_XP,))


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate enhancement preference key")
        result[key] = value
    return result


def load_preferences(path, *, game="hgss"):
    path = Path(path)
    if path.is_symlink():
        raise ValueError("enhancement preferences must not be a symlink")
    return validate_policy(json.loads(read_bytes(path, PREFERENCE_LIMIT), object_pairs_hook=_unique), game=game)


def save_preferences(path, value, *, game="hgss"):
    """Only explicit preference actions write this independent file."""
    path = Path(path)
    validated = validate_policy(value, game=game)
    exists = path.exists()
    if exists or path.is_symlink():
        # Never silently replace an arbitrary save, journal or unrelated file.
        load_preferences(path, game=game)
    durable_file(path, canonical(validated) + b"\n", replace=exists)
