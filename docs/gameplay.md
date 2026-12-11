# Original Pokéwalker research and implementation plan

The goal is a faithful standalone recreation of the walker component first, not an emulator of the original firmware. Keep game-specific content and transport/save adapters separable so other Pokémon generations can be supported later. No save modification or networking in this phase.

## Evidence and source strategy

- [Nintendo accessory operations manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/Pokewalker_Tri) and [HeartGold manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DS_Pokemon_HeartGold): primary references for the interface, controls, walking, watts, radar, dowsing and limits.
- [Pokéwalker firmware reverse-engineering research](https://github.com/lumirth/pw): useful for independently checking behavior and edge cases against observations from the hardware. Do not import firmware or copy its reconstructed source into this MIT-licensed project.
- [Route/encounter research](https://bulbapedia.bulbagarden.net/wiki/User:Nescientist/Pok%C3%A9walker_research): route-specific parameters and observed algorithm details; cross-check with hardware research and document any unresolved behavior.
- [HGSS reverse-engineering project](https://github.com/pret/pokeheartgold): host-game route/transfer behavior reference for a later save-integration phase. No ROM data should be bundled.

## Milestones

1. **Screen and input**: 96×64 framebuffer, two 64×48 Pokémon frames, replaceable route sprite, basic home/menu, abstract Left/Confirm/Right input, desktop and native 3DS frontends. Implemented the original menu order and navigation with original placeholder pictograms; full feature screens and art still pending.
2. **Walking and session**: exact step/watt accounting, daily rollover, wake/sleep semantics, caps, spontaneous events and session persistence. Implemented original counter caps, batch accounting, configurable day boundary, clock provider and seven-day history; persistence, pedometer and sleep/events pending.
3. **Route data**: route tables, step thresholds, type bonuses, weighted encounter groups and item selection; inject data rather than hard-coding HGSS into the core.
4. **Poké Radar**: cost, grass selection/timing, battle actions and outcomes, probability and catch limits. Verify state transitions and RNG behavior.
5. **Dowsing**: implemented the six patches, two attempts, hints, ordered item selection, 3 W fee, three item slots and fourth-item replacement. Pending special event course rewards and exact sounds/art.
6. **Complete autonomous walker game**: original menu flow, status, history, collection, visual timing, sound hooks, native step providers. Keep genuine hardware integration independent of deterministic tests.

Maintain a distinction between behaviors confirmed from primary/reverse-engineering sources and provisional assumptions. Do not represent demo counters or placeholders as finished original gameplay.

## Verified behavior notes (December 2026)

These are behavioral findings for an independent implementation, not source code to copy. Cross-checked the Nintendo booklet (printed pp. 32, 35–38) with the reconstructed firmware at [revision 6dc7bc0](https://github.com/lumirth/pw/tree/6dc7bc09950078fa3fe0dffa4dae34e9549a99da).

| Area | Reference behavior | Implementation status |
| --- | --- | --- |
| Home display | 96×64 logical screen. Large creature 64×48 at x=32, y=0; actual route art is 32×24 at x=0, y=24. Small strolling sprite has horizontal motion, alternating facing where allowed. | Large sprite and true 32×24 route composition work with placeholder art; small sprite movement pending. |
| Main menu | Six pictograms in order: radar, dowsing, connect, trainer, inventory, settings. Moving beyond either end returns to home. From home, Left opens at Settings, Right at Radar, Confirm at Connect. The lower display shows spending cost/current watts. | Implemented order, quick-entry buttons and non-wrapping end behavior; game screens still in progress. |
| Pedometer | A watt is earned every 20 credited steps. The original daily, hourly, lifetime and watt counters cap at 99,999; 9,999; 9,999,999; and 9,999 respectively. | Original counter caps and step carry tested. |
| Calendar | Daily rollover retains a rolling seven-day step history and restarts today's count; watt remainder and balance are independent of rollover. The original configured rollover hour establishes the activity day. | Implemented injectable local clock, day/hour rollover, seven-day history and backward clock protection. |
| Sleep | Screen blanks while step accounting continues. Wake uses a held button; platform-specific input/display power policy should not interrupt the core session. | Pending. |
| Dowsing | Six positions; one fixed hidden location per play, two attempts. First failed position is disabled; hint is near if the locations are directly adjacent, otherwise far (not circular). Each eligible item gets a fresh chance draw in the ordered route list; last item is fallback. At most 3 items, offer replacement on fourth. | Playable and tested with first ordinary course and inventory replacement. |
| Radar | One roll shared across three selected route encounter thresholds, taking first eligible success and falling back to group C. Groups A/B/C require 3–4/2–3/1–2 correct grass positions respectively. Four positions, response time gets shorter after succeeding; first-round mistaken choice can be retried, later error or timeout ends search. | Pending. |
| Battle | Four health units each, attack/evade/catch, response weights depend on previous outcome. Catch needs three successful checks; per-check rates for remaining opponent HP 1–4 are 97%, 79%, 66%, 56%. Defeat prevents capture. Carry three caught creatures; offer replacement on fourth. | Pending. |

Sources for specific details:
- [Home renderer and movement](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_home.c)
- [Menu entries and charging](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pictogram_menu.c)
- [Original caps and configuration](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/include/save.h), [day/hour rollover](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_rtc.c)
- [Dowsing state machine and hint](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_dowsing.c)
- [Radar chance gates and timing](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pokeradar.c)
- [Battle probability tables](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_battle.c)

**Source discrepancy:** the English HeartGold manual and matching firmware both label Radar as 10 W and Dowsing as 3 W. Some secondary guide pages claim the inverse. Verify directly on physical hardware if possible; record the discrepancy rather than silently adopting secondary guide numbers.

Route data belongs to a content layer: represent species, items, threshold, chance, favorable types and course unlock requirement in data; use an independently tested random provider and avoid embedding HGSS save-format assumptions in gameplay. A route's initial six candidate species and the three received walk-session encounter entries are distinct concepts; investigate the host game selection logic before implementing route selection. The eventual transfer adapter can supply route data. Do not misrepresent placeholder route content or RNG sequence as exact until verified.

Trainer Card uses Left/Right to view today and up to seven preceding days; left at the current card returns to the menu and Confirm exits to the home screen. The special total-step-cap reward is not implemented yet. The firmware RNG uses a 32-bit linear-congruential sequence (multiplier 1664525, increment 1013904223); preserve deterministic injection for tests as the minigames are developed.

## Dowsing implementation details

- The core exposes a non-owning immutable route item-rule view and a pluggable 32-bit random source. The HGSS data is in a separate content library. The first included course, Refreshing Field, has all ten ordinary item rules; the other course tables will use the same interface.
- On admission, charge 3 W and choose one fixed patch from the RNG bit slice modulo 6. Two guesses share that target. A missed patch is disabled, hints use linear adjacency, and a second miss exposes the location before returning home. Four nominal 250 ms LCD updates make a roughly one-second reveal; audio timing is not yet emulated.
- For item selection, use a separate draw for each eligible rule, taking bits 3–10 modulo 100 and comparing strictly below its threshold; the final rule is fallback. Preserving the original modulo mapping (not using an unbiased distribution) preserves its small probability biases. The default RNG employs the recorded 32-bit LCG, with injection available for deterministic tests. Production seed acquisition and total draw cadence are not claimed bit-for-bit identical to original hardware.
- A fourth find opens replacement at the middle slot; move left of the first to discard the new item, right at the last stays there, confirm replaces exactly one slot. Results return home. Items are stored on acknowledgement, not on reveal.
- Sources: [Dowsing behavior and random selection](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_dowsing.c), [overflow picker](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_carry_overflow.c), [quarter-second LCD refresh](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_rtc.c), [course #0 item table research](https://bulbapedia.bulbagarden.net/wiki/User:Nescientist/Pok%C3%A9walker_research), [HGSS item identifier definitions](https://github.com/pret/pokeheartgold/blob/master/include/constants/items.h).
- Regression tests cover fee/insufficient balance, RNG consumption, chance gates and strictly exclusive thresholds, cursor wrap, hidden-target retention, near/far, reveal time, second miss, item cap, cancellation/replacement, actual menu and rendering. SDL startup smoke executes a full search through the queued button interface and stores the result.

The original manual labels the mini-games as Radar 10 W and Dowsing 3 W; this matches the reconstructed firmware. Original sprite assets, exact sound cues, special event gifts, connection, and real save I/O remain intentionally outside this milestone.
