"""Bounded, private extraction of a portable OpenWalker asset archive."""
from contextlib import contextmanager
from pathlib import Path, PurePosixPath
import stat
import tempfile
import zipfile

from route_data import label

MAX_FILES = 20000
MAX_FILE = 2 * 1024 * 1024
MAX_MUSIC = 64 * 1024 * 1024
MAX_ARCHIVE = 128 * 1024 * 1024
COMPONENT_FILES = (
    "manifest.json", "walker.theme.json", "native-sound-scores.json",
    "music/pokewalker-menu.wav", "pokewalker-menu.wav",
    "music/pokewalker-menu.mp3", "pokewalker-menu.mp3",
)


def relative_path(value):
    value = label(value, "asset path", 240)
    parts = value.split("/")
    reserved = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)),
                *(f"LPT{i}" for i in range(1, 10))}
    if (any(c in value for c in '\\:<>|?*"') or any(ord(c) < 32 or ord(c) == 127 for c in value)
            or any(p in ("", ".", "..") or p.rstrip(" .") != p
                   or p.split(".")[0].upper() in reserved for p in parts)):
        raise ValueError(f"expected safe relative asset path: {value}")
    return PurePosixPath(value)


def music_member(path):
    parts = path.parts
    # Allow root or one wrapping directory, and the standard music subfolder.
    return (parts[-1] in ("pokewalker-menu.wav", "pokewalker-menu.mp3")
            and (len(parts) <= 2 or (len(parts) == 3 and parts[-2] == "music")))


def component_root(root):
    """Accept exactly one pack root, optionally inside a single folder."""
    candidates = [root]
    candidates.extend(p for p in root.iterdir() if p.is_dir())
    matches = [p for p in candidates if any((p / name).is_file() for name in COMPONENT_FILES)]
    # A root music folder can also look like a standalone music pack. Treat
    # that one as the root's standard music path, not an extra pack.
    if root in matches and root / "music" in matches:
        music = root / "music"
        if not any((music / name).is_file() for name in COMPONENT_FILES[:3]):
            matches.remove(music)
    if len(matches) != 1:
        raise ValueError("ZIP must contain one recognizable OpenWalker pack at its root or inside one folder")
    return matches[0]


@contextmanager
def unpack_archive(source):
    """Yield the verified member root; no untrusted archive reaches live files."""
    source = Path(source)
    if source.stat().st_size > MAX_ARCHIVE:
        raise ValueError("pack ZIP exceeds compressed size limit")
    with tempfile.TemporaryDirectory(prefix="openwalker-pack-") as tmp:
        root = Path(tmp)
        seen = {}
        total = 0
        with zipfile.ZipFile(source) as archive:
            entries = archive.infolist()
            if len(entries) > MAX_FILES:
                raise ValueError("pack archive has too many members")
            for entry in entries:
                if entry.orig_filename != entry.filename:
                    raise ValueError("invalid archive member name")
                is_dir = entry.is_dir()
                path = relative_path(entry.filename[:-1] if is_dir else entry.filename)
                mode = stat.S_IFMT(entry.external_attr >> 16)
                if mode not in (0, stat.S_IFDIR if is_dir else stat.S_IFREG) or entry.flag_bits & 1:
                    raise ValueError("archive links, special files and encryption are unsupported")
                if entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                    raise ValueError("pack ZIP must use stored or deflate compression")
                # Include implicit directories in the portable path index.
                for n in range(1, len(path.parts) + 1):
                    name = "/".join(path.parts[:n])
                    key = name.casefold()
                    directory = n < len(path.parts) or is_dir
                    explicit = n == len(path.parts)
                    if key in seen:
                        old_name, old_dir, old_explicit = seen[key]
                        if old_name != name or old_dir != directory or (explicit and old_explicit):
                            raise ValueError("duplicate, case-conflicting or overlapping archive path")
                        explicit |= old_explicit
                    seen[key] = name, directory, explicit
                target = root.joinpath(*path.parts)
                if is_dir:
                    if entry.file_size:
                        raise ValueError("archive directory has data")
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                limit = MAX_MUSIC if music_member(path) else MAX_FILE
                if entry.file_size > limit or total + entry.file_size > MAX_ARCHIVE:
                    raise ValueError("pack archive exceeds uncompressed size limit")
                target.parent.mkdir(parents=True, exist_ok=True)
                written = 0
                with archive.open(entry) as inp, target.open("xb") as out:
                    while chunk := inp.read(65536):
                        written += len(chunk)
                        if written > limit or total + written > MAX_ARCHIVE:
                            raise ValueError("pack archive exceeds uncompressed size limit")
                        out.write(chunk)
                if written != entry.file_size:
                    raise ValueError("invalid archive member length")
                total += written
        yield component_root(root)
