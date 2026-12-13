# Optional walk enhancements

New walks default to the original reward rule, with no optional
enhancements enabled. The host shows the list before a Pokémon is sent.
Each named option can be enabled independently; the registry supports
adding options without rebuilding the walker gameplay or transport.

The current copy-only desktop reference CLI exposes the same registry and
selection API that a future graphical Pokémon/route picker can use:

```sh
python3 tools/hgss_transfer.py enhancements
python3 tools/hgss_transfer.py enhancements --json
```

| Option | Default | Effect |
|---|---|---|
| Uncapped walking XP | Off | Continue earning experience past the next level, up to level 100. |

The original HGSS return grants one XP per step but stops exactly at the
next level's threshold, not one point before the following level. It does
not award XP at level 100. This was verified against the
[original transfer routine](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/asm/overlay_112.s#L17794-L17842)
and [native XP threshold calculation](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokemon.c#L1880-L1886).
Both modes preserve the original species, moves and all unrelated PK4
fields. The official [SoulSilver instruction booklet](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DS_Pokemon_SoulSilver#page=18)
also confirms that a stroll does not trigger evolution or new move learning.
If supported in the future, those would be independent enhancements,
ideally reading the user's actual game's data to honor modified ROMs.
Other fidelity gaps in this experimental app are not automatically
addressed by selecting Authentic.

## Selection and preferences

Add `--enhancement uncapped-walking-xp` to the existing `send` command to
opt in. Repeat the option for future features. Use no options (or explicit
`--authentic`) for the default. The complete copy-only command is documented
in [HGSS workflow](hgss-copy-workflow.md).

To explicitly remember a preference for future walks:

```sh
python3 tools/hgss_transfer.py enhancements --enhancement uncapped-walking-xp --save-preferences preferences.json
python3 tools/hgss_transfer.py enhancements --preferences preferences.json
```

Pass `--enhancement-preferences preferences.json` to `send` to use that
saved selection; use `--authentic` instead for an authentic walk. Reset
the saved selection using `enhancements --authentic --save-preferences
preferences.json`. Preferences are separate, small local JSON documents
and are only saved on explicit request. A graphical picker should load
explicitly saved preferences, list all applicable options as checkboxes,
offer a clear Authentic preset, and show the selected rules on confirmation.

## Immutable walk rules

The host journals use schema 2 for new walks and a versioned policy
`{"schema":1,"enabled":[...]}`. The host signs the policy alongside the walk ID
and departure image digest before committing departure. The existing
walker activation/result/receipt schema is unchanged: XP is computed only
by the game-specific save handler and the walker sends the same existing
step count, never a proposed XP amount or an enhancement choice.
The host validates the locked policy on every journal load and ignores
subsequent preference edits. Wrong or unknown rules fail closed. Recovery
still returns the original Pokémon without granting walk rewards.

Existing schema-1 journals are explicitly interpreted using their previous
uncapped XP behavior, including interrupted departures and recoveries.
Do not open new schema-2 host journals with old host software. These checks
protect against a mismatched or modified result, accidental journal edits
and preference changes; the private journal remains trusted host-owned
data, not a defense against an owner intentionally altering their own
entire save and journal. Store it with the host backup, never on the walker.
