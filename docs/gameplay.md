# Original Pokéwalker research and implementation plan

The goal is a faithful standalone recreation of the walker component first, not an emulator of the original firmware. Keep game-specific content and transport/save adapters separable so other Pokémon generations can be supported later. No save modification or networking in this phase.

## Evidence and source strategy

- [Nintendo accessory operations manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/Pokewalker_Tri) and [HeartGold manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DS_Pokemon_HeartGold): primary references for the interface, controls, walking, watts, radar, dowsing and limits.
- [Pokéwalker firmware reverse-engineering research](https://github.com/lumirth/pw): useful for independently checking behavior and edge cases against observations from the hardware. Do not import firmware or copy its reconstructed source into this MIT-licensed project.
- [Route/encounter research](https://bulbapedia.bulbagarden.net/wiki/User:Nescientist/Pok%C3%A9walker_research): route-specific parameters and observed algorithm details; cross-check with hardware research and document any unresolved behavior.
- [HGSS reverse-engineering project](https://github.com/pret/pokeheartgold): host-game route/transfer behavior reference for a later save-integration phase. No ROM data should be bundled.

## Milestones

1. **Screen and input**: 96×64 framebuffer, two 64×48 Pokémon frames, replaceable route sprite, basic home/menu, abstract Left/Confirm/Right input, desktop and native 3DS frontends. Implemented the original menu order and navigation with original placeholder pictograms; full feature screens and art still pending.
2. **Walking and session**: exact step/watt accounting, daily rollover, wake/sleep semantics, caps, spontaneous events and session persistence. Implemented original counter caps, batch accounting, configurable day boundary, clock provider and seven-day history; local persistence and native 3DS pedometer baseline implemented; exact offline day attribution and events pending; display sleep and held-button wake implemented.
3. **Route data**: implemented all 27 original HGSS courses, ordinary unlock metadata, six encounter records and ten item rules per course, original host session selection and step bonuses. Future progression/save adapter owns unlock state; event mechanics beyond ordinary course rules still pending.
4. **Poké Radar**: implemented ordinary-course selection, grass search, battle choices, chance gates, capture and overflow; remaining visual/audio parity pending.
5. **Dowsing**: implemented the six patches, two attempts, hints, ordered item selection, 3 W fee, three item slots and fourth-item replacement. Pending special event course rewards and exact sounds/art.
6. **Complete autonomous walker game**: original menu flow, status, history, collection, visual timing, sound hooks, native step providers. Keep genuine hardware integration independent of deterministic tests.

Maintain a distinction between behaviors confirmed from primary/reverse-engineering sources and provisional assumptions. Do not represent demo counters or placeholders as finished original gameplay.

## Verified behavior notes (December 2026)

These are behavioral findings for an independent implementation, not source code to copy. Cross-checked the Nintendo booklet (printed pp. 32, 35–38) with the reconstructed firmware at [revision 6dc7bc0](https://github.com/lumirth/pw/tree/6dc7bc09950078fa3fe0dffa4dae34e9549a99da).

| Area | Reference behavior | Implementation status |
| --- | --- | --- |
| Home display | 96×64 logical screen. Large creature 64×48 at x=32, y=0; actual route art is 32×24 at x=0, y=24. Small strolling sprite has horizontal motion, alternating facing where allowed. | Large and small sprite motion, facing and route composition implemented with supplied or fallback art. |
| Main menu | Six pictograms in order: radar, dowsing, connect, trainer, inventory, settings. Moving beyond either end returns to home. From home, Left opens at Settings, Right at Radar, Confirm at Connect. The lower display shows spending cost/current watts. | Implemented order, quick-entry buttons and non-wrapping end behavior; All six menu entries implemented; Connect is a custom three-button submenu: Trainer Exchange or Return Pokémon, with Local Save or Send to Device for returns. Trainer Exchange enters the existing peer adapter boundary. Only an activated walk exposes a return intent; without an adapter the menu never modifies a save or clears a companion. |
| Pedometer | A watt is earned every 20 credited steps. The original daily, hourly, lifetime and watt counters cap at 99,999; 9,999; 9,999,999; and 9,999 respectively. | Original counter caps and step carry tested. |
| Calendar | Daily rollover retains a rolling seven-day step history and restarts today's count; watt remainder and balance are independent of rollover. The original configured rollover hour establishes the activity day. | Implemented injectable local clock, day/hour rollover, seven-day history and backward clock protection. |
| Sleep | Screen blanks while step accounting continues. Wake uses a held center button; platform-specific power policy should not interrupt the core session. | Implemented virtual sleep, hold-to-wake, paused game timing. |
| Dowsing | Six positions; one fixed hidden location per play, two attempts. First failed position is disabled; hint is near if the locations are directly adjacent, otherwise far (not circular). Each eligible item gets a fresh chance draw in the ordered route list; last item is fallback. At most 3 items, offer replacement on fourth. | Playable and tested with first ordinary course and inventory replacement. |
| Radar | One roll shared across three selected route encounter thresholds, taking first eligible success and falling back to group C. Groups A/B/C require 3–4/2–3/1–2 correct grass positions respectively. Four positions, response time gets shorter after succeeding; first-round mistaken choice can be retried, later error or timeout ends search. | Implemented and tested. |
| Battle | Four health units each, attack/evade/catch, response weights depend on previous outcome. Catch needs three successful checks; per-check rates for remaining opponent HP 1–4 are 97%, 79%, 66%, 56%. Defeat prevents capture. Carry three caught creatures; offer replacement on fourth. | Implemented and tested. |

Sources for specific details:
- [Home renderer and movement](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_home.c)
- [Menu entries and charging](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pictogram_menu.c)
- [Original caps and configuration](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/include/save.h), [day/hour rollover](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_rtc.c)
- [Dowsing state machine and hint](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_dowsing.c)
- [Radar chance gates and timing](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pokeradar.c)
- [Battle probability tables](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_battle.c)

**Source discrepancy:** the English HeartGold manual and matching firmware both label Radar as 10 W and Dowsing as 3 W. Some secondary guide pages claim the inverse. Verify directly on physical hardware if possible; record the discrepancy rather than silently adopting secondary guide numbers.

Route data belongs to a content layer: represent species, items, threshold, chance, favorable types and course unlock requirement in data; use an independently tested random provider and avoid embedding HGSS save-format assumptions in gameplay. A route's initial six candidate species and the three received walk-session encounter entries are distinct concepts; investigate the host game selection logic before implementing route selection. The eventual transfer adapter can supply route data. Do not misrepresent placeholder route content or RNG sequence as exact until verified.

Trainer Card uses Left/Right to view today and up to seven preceding days; left at the current card returns to the menu and Confirm exits to the home screen. At 9,999,999 lifetime steps, Confirm opens the milestone panel; a second acknowledgement unlocks the one-time reward flag. The firmware RNG uses a 32-bit linear-congruential sequence (multiplier 1664525, increment 1013904223); preserve deterministic injection for tests as the minigames are developed.

## Dowsing implementation details

- The core exposes a non-owning immutable route item-rule view and a pluggable 32-bit random source. The HGSS data is in a separate content library. All 27 original courses now expose ten ordinary item rules through this interface.
- On admission, charge 3 W and choose one fixed patch from the RNG bit slice modulo 6. Two guesses share that target. A missed patch is disabled, hints use linear adjacency, and a second miss exposes the location before returning home. Four nominal 250 ms LCD updates make a roughly one-second reveal; audio timing is not yet emulated.
- For item selection, use a separate draw for each eligible rule, taking bits 3–10 modulo 100 and comparing strictly below its threshold; the final rule is fallback. Preserving the original modulo mapping (not using an unbiased distribution) preserves its small probability biases. The default RNG employs the recorded 32-bit LCG, with injection available for deterministic tests. Production seed acquisition and total draw cadence are not claimed bit-for-bit identical to original hardware.
- A fourth find opens replacement at the middle slot; move left of the first to discard the new item, right at the last stays there, confirm replaces exactly one slot. Results return home. Items are stored on acknowledgement, not on reveal.
- Sources: [Dowsing behavior and random selection](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_dowsing.c), [overflow picker](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_carry_overflow.c), [quarter-second LCD refresh](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_rtc.c), [course #0 item table research](https://bulbapedia.bulbagarden.net/wiki/User:Nescientist/Pok%C3%A9walker_research), [HGSS item identifier definitions](https://github.com/pret/pokeheartgold/blob/master/include/constants/items.h).
- Regression tests cover fee/insufficient balance, RNG consumption, chance gates and strictly exclusive thresholds, cursor wrap, hidden-target retention, near/far, reveal time, second miss, item cap, cancellation/replacement, actual menu and rendering. SDL startup smoke executes a full search through the queued button interface and stores the result.

The original manual labels the mini-games as Radar 10 W and Dowsing 3 W; this matches the reconstructed firmware. Original sprite assets, exact sound cues, special event gifts, physical link transport, and real save I/O remain intentionally outside this milestone.

## Poké Radar and battle implementation

- The HGSS content pack supplies each of the 27 courses' six original encounter records (species, level, held item, form, sex, four moves, step gate and probability). The three entries for a walk are immutable: one per pair. The host helper uses the original HGSS LCRNG (multiplier 0x41C64E6D, increment 0x6073, high 16 bits), three parity draws, and floor(steps × 75/100) if either walking type matches one of the course's three favored types (e.g., Fire, Bug or Flying in Refreshing Field). In the demo, a time-derived seed selects the session; an eventual save/transfer adapter can supply its own preselected records. No Pokémon save data is read or written.
- Original host evidence: [HGSS overlay 112](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/asm/overlay_112.s), routines ov112_021E8B74 and ov112_021E8C5C and factual course table ov112_021F4138; [LCRandom implementation](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/src/math_util.c).
- Radar costs 10 W once, requires a walking Pokémon and valid session encounters, and uses a single random roll against three priority step/chance rules. The selected group determines 3–4/2–3/1–2 successful grass selections. Four staggered patches, 5 initial delay polls, subsequent delays 16 plus a random 0..15/31/47 polls, response windows 64/48/32/24 polls, and 16 reveal polls. The player can guess before the grass indicator appears; a first-round mistake is retryable, a later mistake or timeout results in escape. Nominal poll cadence 32 Hz, without original sound suspension; physical timing remains provisional. The stepped battle entrance is based on the original device recording.
- Battle begins at four HP each. Left attacks, Right evades, Confirm attempts capture. The five response rows (ordinary/hit-or-counter, dodge/staredown, critical/flee) are 45/35/20, 40/30/30, 50/40/10, 60/30/10, 20/30/50. Prior outcome chooses the next row. An ordinary or critical attack removes 1 or 2 HP, a dodge 0; if the opponent survives, its reply always costs one player HP. Evading may counter for one HP without player damage, stare, or cause escape. Enemy fainting ends the battle. Player defeat loses up to 10 further watts.
- Throwing a ball tests three RNG checks independently, each strictly below 97/79/66/56 for opponent HP 1/2/3/4. A failed check ends the encounter. A caught Pokémon's full encounter metadata enters a separate three-slot capture inventory on acknowledgement. The fourth invokes replacement, with the same left-edge decline behavior as items. Captures and items coexist in the inventory menu.
- Idle battle rolls advance the injected RNG at nominal 32 Hz (bounded after long suspension); button actions draw once, as the original poll does. The original hardware pauses polling during sounds and uses longer multi-stage animations, so exact RNG draw cadence, visual timing, art and sounds are not claimed to match yet. The current display communicates outcomes and three capture checks with original fallback or user-imported artwork.
- Attack, counter, dodge, and capture now include timed sprite motion, impact marks, a ball throw arc, closing cloud, wobble, catch sparkles and opponent departure. These are presentation approximations inspired by the [hardware battle phases](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_battle.c); they use original horizontal pose coordinates within the existing action and shake timers and do not change gameplay, random draws, or save state.
- Deterministic regression tests cover all four search lengths, encounter pairing, type bonuses, selection and fees, hidden grass timing, wrapping, retry/failure, battle response rows, HP changes, flee/defeat, capture thresholds, inventory acknowledgement and overflow, and integrated menu-to-capture flow. The SDL smoke test also drives a full Radar/capture via queued inputs.

## Complete HGSS course catalog

All 27 original courses are now represented as typed, immutable content records (162 encounter records and 270 item rules). These include release-distributed courses such as Yellow Forest, and retain distinct move, sex, form and held-item records even when multiple entries have the same species. Numeric course IDs, the background ID, cumulative-watt threshold, six encounter definitions, ten ordered item rules and three favored types are distinct from the portable engine. No original artwork or executable game data is bundled.

Reference: pinned [HGSS overlay 112](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/asm/overlay_112.s), factual table at ov112_021F4138 through the byte before ov112_021F5578. Each of 27 records describes 192 bytes: two 32-bit metadata values, six 20-byte encounter records, ten six-byte item rules and three favored types followed by one padding byte. Typed records are authored from these numeric game parameters and named using the [course](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/include/constants/pokewalker_courses.h), [species](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/include/constants/species.h) and [item](https://github.com/pret/pokeheartgold/blob/a34ba954dcf5e6fccec60321c23bb566d8b6fba0/include/constants/items.h) identifiers. Human-readable uppercase labels match the demo LCD font. The local regression test fingerprints the canonical 191 non-padding numeric bytes of each typed record against its reference FNV-1a digest, checks all bounds, fallback rules, fixed-per-walk selection and both favorable type positions.

The original host unlock routine ov112_021E95A0 checks courses 0–7 before National Pokédex acquisition, 0–19 afterward, and returns the first eligible locked ordinary course per call based on cumulative watts earned. IDs 20–26 use external unlock conditions; their zero recorded watt threshold is not a free unlock. The HGSS content helper returns a suggested next ordinary unlock without mutating any profile or save. This preserves a separate progression/selection layer for the user's future custom routes and cross-generation support. Special distributions, external unlock flags, and actual save transfers remain outside the current walker component.

For development, the desktop CLI lists all 27 courses and accepts `--course ID --steps COUNT` for an isolated demo walk; by default it retains Refreshing Field's illustrative 367 steps. 3DS continues to boot the default course for now, with the same complete catalog compiled in. All course artwork remains placeholder. Demo session selection now seeds the recorded LCRNG from local RTC seconds since midnight on both platforms.

## Local session checkpoints and native steps

The portable core exports and restores a settled `WalkerCheckpoint`: all walk counters and caps, local-time high-water marks and seven-day history, partial watt progress, RNG state, active-walking flag, three item IDs and three captured session-entry indices. Restoration validates values and collection contiguity before replacing anything. It deliberately starts at Home. A paid mini-game interrupted by closing the application is abandoned; only acknowledged rewards persist, and there is no duplicate fee or reward on reopen.

The standalone HGSS frontend adapter supplies the course ID, RTC seed and walking type IDs that reproduce the same session encounter choices. It also records the optional device step baseline. The versioned local profile (v7 is 57,344 bytes, reads earlier 20,480-byte v6, 816-byte v5, 184-byte v4 and 160-byte v1–v3 records) uses explicit little-endian fields, CRC-32 and a generation counter rather than a compiler-dependent struct dump. Read both slots, select the newest valid generation, and write only the inactive slot; on a truncated or corrupted newest record the other remains usable. If neither existing slot is valid, refuse to overwrite. Desktop writes flush and sync the file; on 3DS flush/close is used. This is recoverable checkpointing, not guaranteed durability under every filesystem/card failure. One process per profile is supported. Format is local app data, not an HGSS save or transfer protocol.

The native 3DS frontend initializes libctru's PTMU service, checks the result of `PTMU_GetTotalStepCount` about once per second, and feeds a portable `StepCounter`. The first read only establishes a baseline, later reads credit the increasing delta, and a decreased device counter rebases without awarding prior steps. Failed reads do not alter the baseline. Steps and baseline are committed together, including periodic checkpoints, minigame input/reward and clean exit. A restored baseline also credits walking during the application's absence. A new 3DS profile starts at zero instead of the illustrative desktop 367 steps.

Sources: [libctru PTMU interface](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/ptmu.h), [implementation](https://github.com/devkitPro/libctru/blob/master/libctru/source/services/ptmu.c), [PTM total-step command](https://www.3dbrew.org/wiki/PTM:GetTotalStepCount). Native compilation does not establish actual device behavior: test first launch, lid sleep, Home Menu suspend, closing/reopening, counter reset and SD-card persistence on real hardware. Total-step samples alone cannot allocate an offline interval across prior calendar days; currently all unobserved steps are credited on resume (prior days roll over normally). The history API requires separate verification of timestamp semantics, output order and buffer size before enabling exact historical attribution; no NAND/system save reads are needed or implemented.

Regression tests round-trip every checkpoint field and verify persisted session/capture metadata, partial watts and day rollover, reject malformed/corrupted records, simulate torn newest-slot writes, recover the older record and reconcile the saved device baseline without duplicating steps. UI/input/route regressions and native cross-build remain in CI.

## Settings, virtual sleep and platform adapters

- Original [settings implementation](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_local_settings.c): initially select Volume; right selects Contrast, left from Volume returns to the same main menu. Confirm opens edit, left/right wrap three volume modes or clamp ten contrast values (0–9), Confirm returns home. Defaults are volume 2 and contrast 4. Changes apply immediately. The palette at contrast 4 is unchanged; lower/higher levels lighten/darken the virtual LCD pixels without controlling system brightness. Original synthesized navigation/confirmation tones preview the current volume through a portable audio output; optional locally extracted [sound themes](sound-theme.md) replace the cues without distributing original scores. The desktop uses SDL audio, 3DS uses optional NDSP, and Android uses AudioTrack. Exact native score audio fidelity still needs physical testing.
- [Power timers](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/include/application/pw_power.h) and [held input](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_player_input.c): display starts interactive for 60 seconds, later input edges renew for 90 seconds. After timeout the LCD is blank, game rendering and interactive minigame timers stop, but the real step/clock providers continue. Hold Confirm for nominal 500 ms (per accessory manual); short presses or directional buttons cannot wake, and waking does not also select the current option. A continuously held center across timeout must first be released. Both desktop and 3DS report held level separately from press events. Virtual screen blanking is implemented, not actual platform power-off.
- `StepSource::pollSteps()` is a separate platform-neutral delta interface: desktop debug injection and 3DS PTMU are independent implementations; the game only receives credited steps. `Controller` supplies logical edges and held center, `AudioOutput` receives cues/volume, and clock/display remain independent. Future Android NDK/JNI frontend can use the [Android hardware step counter](https://developer.android.com/reference/android/hardware/Sensor#TYPE_STEP_COUNTER) while registered with activity recognition permission; Wear OS can use [Health Services passive background monitoring](https://developer.android.com/health-and-fitness/health-services/monitor-background). Android background services, reboot and watch daily resets belong in those adapters, not the walker game. No transport, phone or watch frontend is implemented in this milestone.
- Regression tests cover volume wrap, contrast clamps, audio preview, palette, exact inactivity/hold boundaries, released holds, step/time changes while asleep, screen retention, settings persistence and legacy profile migration. SDL smoke drives held center from actual queued key transitions.

## Host-supplied route and sprite data

The original [reverse-engineered memory map](https://dmitry.gr/?proj=28.+pokewalker&r=05.Projects)
shows the transferred course record, route tile, companion large/small animation,
three selected wild small animations and Group C large animation retained in
the device's EEPROM. Independent [transfer research](https://github.com/Pusty/PokewalkerUtils)
confirmed that the DS sends the asset memory. OpenWalker now follows the same
separation: host catalogs and importable sprite packs produce the selected
session, and the portable walker consumes only the owned selected data.

The 27 original course records are individual canonical JSON files. A generated
demo table remains available as an optional host convenience and for migrating
earlier test profiles; a session-only build does not link it. The C++ core and
local profile codec do not depend on the HGSS content library. The same engine
can play an entirely fictional catalog with unknown species and item IDs, and
renders imported indexed sprite frames in Home and battles/capture screens.
The full validated session document is retained with the version 3 local
checkpoint; its fingerprint prevents accidental mismatches on restart. See
[session format and import examples](session-format.md). No save handler,
transport or real game modification has been added.

## Follower rewards and movement

Behavior evidence: the original firmware reconstruction at
[commit 6dc7bc0](https://github.com/lumirth/pw/tree/6dc7bc09950078fa3fe0dffa4dae34e9549a99da)
(`pw_follower_prompts.c`, `pw_follower_events.c`, `pw_home.c`, `pw_rtc.c`).
The implementation is independent C++ and uses supplied session art or original
placeholders, not firmware code or uploaded message rasters.

- Each held-center wake queues one home-only offer check. Consume one RNG
  draw first: `next()%100 < 40`. No companion: 300 hourly steps permits
  the selected Group C creature to join. With a companion: at least 3600
  seconds since the last accepted reward, then in priority order:
  - free item slot, friendship ≥90, hourly steps ≥500: gift;
  - friendship ≥80, hourly steps ≥250: 50 W;
  - hourly steps ≥200: 20 W;
  - hourly steps ≥100: 10 W;
  - companion elapsed ≥60 minutes, hourly steps ≤50: boredom.
- Any button accepts a live offer; no acceptance means no reward or
  cooldown reset. Forty-eight nominal 32 Hz home updates are approximated
  as 1.5 seconds. Center advances the original sequence lengths (gift/watts
  three pages, boredom one, join two). Rewards settle immediately, and the
  watt/boredom messages consume a further RNG draw for a variant. For the
  original ten-entry item table use index `max(0,9-hourlySteps/500)`;
  custom tables use their own final index and the same tier rule. No forced
  inventory replacement for gifts. Text, bubbles and sounds are placeholders.
- Group C auto-join works with an empty imported session and uses its
  supplied species, selected encounter and large/small sprites without a
  species registry. It sets friendship to 70 and resets hourly steps and
  companion age, not daily/lifetime steps or watts. Generated companion
  identity and accepted rewards persist after the result screen is interrupted.
  Social events are logged in the diary; autojoin clears the old entries before recording the new companion.
- Local checkpoints (v4 and later) retain the generated-companion flag, elapsed social
  seconds (cap 3600), companion elapsed seconds (cap 65535 minutes and 59
  seconds), last accepted civil-clock high-water second and displayed
  seconds. Existing v1–v3 checkpoints retain all previous progress and start
  the new timers from the next observed clock. Clock elapsed time continues
  while asleep or between launches; backwards clock corrections cannot
  duplicate credit. Civil time means DST jumps may affect elapsed time;
  exact original sub-minute boundary behavior is approximated.
- The walking sprite moves from x32 to x96 in large 4-pixel steps, transitions
  to small 32×24 at y24 and oscillates from x32 to x64, mirroring when walking
  right unless fixed-facing. After movement stops it returns from x104 to
  large idle. Large/small motion steps are nominally 250 ms / 1000 ms.
  Positive step deltas approximate motion for 30 seconds, since adapters
  don't provide the original accelerometer batch state. This visual state is
  not persistent and does not alter step credit. When small art is missing,
  the engine downsamples the supplied/fallback large image.
- Portable tests verify gate, reward priority and exact boundaries, cooldown,
  variants, expiry, full inventory fallback, deferred offers, Group C
  identity/art after restart, no double elapsed credit, old record migration
  and deterministic motion with varying tick batching. Native hardware
  validation and original timing/visual comparison remain open.

## Walk diary and lifetime milestone

Behavior reference: [original firmware reconstruction, 6dc7bc0](https://github.com/lumirth/pw/tree/6dc7bc09950078fa3fe0dffa4dae34e9549a99da),
particularly `pw_diary.c`, `pw_rtc.c`, `pw_trainer.c`, `pw_carry_overflow.c`,
`pw_follower_events.c`, and `include/records.h`. Independent C++ logic;
no firmware structures are serialized directly and no original art is bundled.

- The logical diary has 24 slots, with the local writer rotating 0–22;
  slot 23 is reserved. Periodic steps only fill an empty cursor and do not
  move it if occupied. Non-periodic events skip a walk-start marker at the
  cursor and otherwise replace the current record, advancing modulo 23.
  A new local session records a start marker on its first clock/input.
  No invented historical start/hours for an older profile.
- Each entry retains the action, optional civil ordinal-second timestamp,
  original hourly/daily step snapshot, current companion species,
  appearance and friendship, generated identity, encounter index where
  applicable, and item where applicable. Route, trainer and full encounter
  details remain in the immutable session, not a generation-specific
  database. The diary and local checkpoint expose typed records for a
  future host adapter; no communication or original save-writing is done.
- Original event IDs retained: stored Dowsing item 11 (companion present),
  stored capture 13, acknowledged escape 15, settled defeat 16, follower
  events 17–21 and generated companion 23, start 25, periodic steps 27.
  Declined replacements never log; accepted duplicate replacements do.
  Empty-walker autojoin clears entries but preserves the cursor and adds
  a generated-companion entry. No diary for ordinary empty-walker hours
  or Dowsing. Results and diary settle together in the local checkpoint.
- Periodic records capture steps before hour and configured day rollover.
  Unobserved additional hours contain zero **known** hourly steps and
  retain the prior day total until its rollover. Offline cumulative
  platform samples are still credited when observed; historic per-hour
  distribution is not assumed. A large elapsed interval performs at most
  23 diary appends. Backward civil-time correction cannot repeat an hour.
- Elapsed hours also count while empty, stop when lifetime steps reach
  9,999,999 or elapsed hours reach that value, and survive restart. At
  the lifetime cap, Trainer Card Confirm opens the step/hour metrics;
  acknowledging it unlocks a persistent reward flag once and shows a
  reward panel. Later visits omit the reward panel. The actual reward
  item is a host-side operation, not a fabricated worn-device item.
  Trainer clock displays HH:MM:SS. Panels use original placeholder art.
- Profile v5 (816 bytes) contains the preceding profile fields plus
  elapsed hours, reward flag, diary cursor and 24 compact entries; CRC32
  and dual-generation recovery are unchanged. Exact-length v1–v4
  migration keeps prior state, including the v4 companion timers, but
  starts an empty diary and zero elapsed hours when no historical
  records existed. Session membership/companion metadata is validated
  transactionally when reopening.


## Trainer-to-trainer peer encounters

Nintendo's [original operations manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/Pokewalker_Tri)
describes gifts from connecting two Pokéwalkers and a once-per-day limit
for any given peer. The matching original firmware reconstruction
([pinned revision](https://github.com/lumirth/pw/tree/6dc7bc09950078fa3fe0dffa4dae34e9549a99da),
`pw_friend.c`, `pw_pack.c`, `ir.c`, and `records.h`) documents the
gift formula, ten-slot gift inventory and recent trainer history.

- Each walker supplies its own day/hour steps, active companion, trainer
  identity and optional small art and extension records. After successful exchange it
  uses its **own route's ordered items** to award a gift, rather than
  removing an item from the other player. Neither RNG nor payment is used.
- Gift score is capped at 20,000: both daily totals plus ten times both
  hourly totals (preserving the original unsigned 16-bit hourly product
  wrap). Thresholds 20,000 / 10,000 / 5,000 / 2,500 select descending
  pairs in the ordered ten-item table. Higher daily total selects the even
  index; lower or equal selects the odd index. Custom routes shorter than
  ten entries clamp the index to their last item; longer tables use the
  first ten entries. The five tiers display one to five notes.
- Friend items occupy ten independent slots. A full bag awards
  `clamp(score / 200, 1, 99)` watts (subject to the ordinary watt cap),
  with no item diary event. Every successful encounter remembers the
  peer's trainer metadata and optional opaque extensions in the last ten records.
  Item diary actions 1–10 retain a peer snapshot even if the roster rotates.
- Daily deduplication keeps up to 128 distinct peer IDs independently of the
  last ten records, rejecting new encounters when that daily set is full.
  This deliberate bound preserves the documented once-per-day rule even
  after the original ten-history-entry eviction point. Forward activity-day
  rollover clears the daily set, not gifts/history; backwards clock
  correction does not create a new day.
- The five automatic presentation stages use two-frame supplied or
  placeholder artwork. Friend items have their own inventory page.
  Actual native display/audio timing and hardware remain unverified.
- Profile v7 (57,344 bytes) preserves peer identity, gifts, daily deduplication,
  recent trainer records with independently versioned extension lists and diary
  snapshots. All v1–v6 exact-length CRC-checked records migrate; the old
  v6 team payload becomes one tagged extension, and
  pre-v6 profiles have no invented peer identity or history.
  In-flight exchange offers are not persisted, only settled outcomes.
- [Peer exchange contract](peer-exchange.md) describes the transport-neutral
  adapter boundary. Physical networking and importing Trainer House
  records into real game saves are not implemented.


## Final portable core fidelity pass

- Ordinary inventory opens on the first **occupied** logical slot:
  companion (0), captures (1–3), then Dowsing/follower items (6–8).
  Unused distribution slots are not selectable; absent companion and empty
  capture/item slots are skipped. The first slot's left button returns to
  the menu; the last slot's right button stays selected unless there are
  friend gifts, in which case it enters the gift bag. Confirm also enters
  the gift bag when nonempty, or returns home otherwise.
- The friend bag opens directly when there are no ordinary entries; left
  of its first gift returns to the last occupied ordinary slot if any,
  otherwise stays in the gift bag. Right does not wrap, Confirm returns
  home. An entirely empty bag gives the original menu's no-items error
  and any key clears the error before navigation resumes.
- The inventory uses the original two-row grid and a blinking cursor with
  a 32×24 selected-companion/encounter image (supplied frames where
  available, otherwise original placeholder art). Friend bag uses the
  original five-by-two layout and reward detail. The reserved event slots
  are intentionally absent until a host distribution interface exists.
- Both minigames check available Watts before other admission rules.
  A missing companion or invalid route still never consumes Watts or RNG.
- Battery status is a portable runtime input, not a checkpoint or game
  statistic. Only a low reading shows an 8×8 blinking icon, on for one
  second then off for one second, in the original corner for each view.
  Sleeping blanks the LCD. Desktop SDL checks power state and warns when
  discharging at 10% or lower; no-battery/unknown readings are silent.
  Native 3DS samples libctru PTMU_GetBatteryLevel (0–5), treating 0–1
  as low and unavailable/invalid readings as unknown. Thresholds are
  platform mappings, not claims of original hardware voltage equivalence.
- Regression coverage exercises actual menu input, no phantom companion,
  ordinary/friend-only and mixed inventories, occupied-slot traversal,
  errors and battery corner/blink/sleep behavior; the state is platform
  independent. The battery sensor and 3DS sleep/step behavior require
  physical hardware verification.

### Scope and remaining integration

The initial requested ordinary walker game is now implemented as a
portable generation-agnostic core: session content, all 27 HGSS route
tables, steps/Watts/history, autonomous follower events, Dowsing and Radar
minigames, capture/item overflow, trainer card and diary, settings and
idle/wake, and transport-neutral peer exchanges. The frontend owns
input, display, clock, pedometer, battery and audio; the host owns game
save fields, route selection and unlocking, species/content/art and
generation-specific transfer data. See [session format](session-format.md)
and [peer exchange API](peer-exchange.md).

Not yet verified or implemented: physical 3DS installation, long-running
pedometer/sleep testing and battery reading; exact historic hourly
distribution of offline steps; original commercial graphics/audio and
pixel-perfect timing (project uses original placeholders or supplied
art); actual IR/Bluetooth/Wi-Fi transport, native game save import/return,
special event distribution, and Android/Wear OS device frontends.
No real Pokémon save or original firmware data is modified by the
prototype. These are separate phases rather than dependencies of the
portable gameplay core.
