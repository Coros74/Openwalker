# Original Pokéwalker research and implementation plan

The goal is a faithful standalone recreation of the walker component first, not an emulator of the original firmware. Keep game-specific content and transport/save adapters separable so other Pokémon generations can be supported later. No save modification or networking in this phase.

## Evidence and source strategy

- [Nintendo accessory operations manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/Pokewalker_Tri) and [HeartGold manual](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DS_Pokemon_HeartGold): primary references for the interface, controls, walking, watts, radar, dowsing and limits.
- [Pokéwalker firmware reverse-engineering research](https://github.com/lumirth/pw): useful for independently checking behavior and edge cases against observations from the hardware. Do not import firmware or copy its reconstructed source into this MIT-licensed project.
- [Route/encounter research](https://bulbapedia.bulbagarden.net/wiki/User:Nescientist/Pok%C3%A9walker_research): route-specific parameters and observed algorithm details; cross-check with hardware research and document any unresolved behavior.
- [HGSS reverse-engineering project](https://github.com/pret/pokeheartgold): host-game route/transfer behavior reference for a later save-integration phase. No ROM data should be bundled.

## Milestones

1. **Screen and input**: 96×64 framebuffer, two 64×48 Pokémon frames, replaceable route sprite, basic home/menu, abstract Left/Confirm/Right input, desktop and native 3DS frontends. First prototype implemented, original art and full menu still pending.
2. **Walking and session**: exact step/watt accounting, daily rollover, wake/sleep semantics, caps, spontaneous events and session persistence. One watt per 20 steps implemented; more detailed original behavior needs research.
3. **Route data**: route tables, step thresholds, type bonuses, weighted encounter groups and item selection; inject data rather than hard-coding HGSS into the core.
4. **Poké Radar**: cost, grass selection/timing, battle actions and outcomes, probability and catch limits. Verify state transitions and RNG behavior.
5. **Dowsing**: cost, six patches, hint and second attempt, item rewards and inventory limits.
6. **Complete autonomous walker game**: original menu flow, status, history, collection, visual timing, sound hooks, native step providers. Keep genuine hardware integration independent of deterministic tests.

Maintain a distinction between behaviors confirmed from primary/reverse-engineering sources and provisional assumptions. Do not represent demo counters or placeholders as finished original gameplay.
