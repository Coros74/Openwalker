"""Host-only 32x32 RGBA PC-box icon loader, independent of walker sessions."""
from pathlib import Path

from build_session import artwork

SIZE=32
FRAME_BYTES=SIZE*SIZE*4
MAX_TEXT=SIZE*(SIZE*8+1)


def rgba_frame(path):
    """Return 4096 row-major RGBA8 bytes; preserve full color and alpha.

    Canonical .rgba format is 32 rows of 32 eight-digit RRGGBBAA pixels.
    PNG is accepted with optional Pillow, just like the existing importer.
    """
    path=Path(path)
    if path.suffix.lower()==".rgba":
        with path.open(encoding="ascii") as f:
            raw=f.read(MAX_TEXT+1)
        if len(raw)>MAX_TEXT:
            raise ValueError(f"{path}: oversized RGBA text")
        rows=raw.splitlines()
        if len(rows)!=SIZE or any(len(row)!=SIZE*8 or
                any(c not in "0123456789abcdefABCDEF" for c in row) for row in rows):
            raise ValueError(f"{path}: expected 32x32 RRGGBBAA pixels")
        return bytes.fromhex("".join(rows))
    if path.suffix.lower()!=".png":
        raise ValueError(f"{path}: use .rgba or .png box icon")
    try:
        from PIL import Image
    except ImportError as e:
        raise ValueError("PNG import needs Pillow (python -m pip install Pillow)") from e
    with Image.open(path) as image:
        if image.format!="PNG" or image.size!=(SIZE,SIZE):
            raise ValueError(f"{path}: expected 32x32 PNG")
        return image.convert("RGBA").tobytes()


def small_to_box(pixels):
    """Center an existing 32x24 LCD image, preserving transparent pixels."""
    if len(pixels)!=32*24 or any(p not in "0123." for p in pixels):
        raise ValueError("invalid small fallback image")
    out=bytearray(4*32*4)
    for p in pixels:
        if p==".":
            out.extend((0,0,0,0))
        else:
            gray=255-85*int(p)
            out.extend((gray,gray,gray,255))
    out.extend(bytes(4*32*4))
    return bytes(out)


def box_artwork(pokemon,pack):
    """Resolve optional full-color icon frames, then old small walker art.

    Returns a pair of immutable 32x32 RGBA frames, or original placeholder art
    if the pack lacks this species. Egg icons are not part of the current
    selectable-Pokémon manifest (eggs cannot be sent).
    """
    if pack is not None:
        _,entries=pack
        matches=[(sum(k in e for k in ("form","gender","shiny")), e)
                 for e in entries if e["species"]==pokemon["species"] and "box" in e
                 and all(k not in e or e[k]==pokemon.get(k) for k in ("form","gender","shiny"))]
        if matches:
            best=max(score for score,_ in matches)
            chosen=[e for score,e in matches if score==best]
            if len(chosen)!=1:
                raise ValueError(f"ambiguous box sprite for species {pokemon['species']}")
            return tuple(rgba_frame(f) for f in chosen[0]["box"])
        # Supply defaults for absent selectors in a generic host record.
        mon={"form":0,"gender":2,"shiny":False,**pokemon}
        small=artwork(mon,pack,False).get("small")
        if small:
            return tuple(small_to_box(s) for s in small)
    from generate_placeholder_pack import ORIGINAL
    return tuple(small_to_box("".join((ORIGINAL/f"small-{i}.txt").read_text(encoding="ascii").splitlines()))
                 for i in range(2))
