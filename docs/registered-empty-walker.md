# Registered empty walker (1.0 implementation notes)

An unregistered walker is not the same as a registered walker without a
companion. The former has no trainer or route and must not generate rewards.
The latter retains its last trainer and selected course, can earn Watts, Dowse,
and attract the selected Group C Pokémon after the normal walk/wake checks.
A joined Pokémon is distinct from the three Radar catches. A return with no
joined Pokémon must still be able to credit Watts and items.

## State and safety invariants

- Following an ordinary departure, keep the exact host binding, selected
  encounters and art. Following a **verified committed return**, start a fresh
  empty interval; never reuse the old transfer ID or carry already credited
  steps, Watts, captures or items into it. Calendar history, settings and step
  baseline are device state, not rewards. Keep the original trainer identity
  in the host registration, not just the display name.
- The core's `startEmptyWalk` is a pure transformation. Use it only after
  independently authenticating and durably verifying the preceding return,
  or for staging a private successor that cannot become playable until its
  predecessor commits. It retains the last route and selected encounter art,
  removes the old transfer, and clears settled rewards.
- Use a durable, unique registration interval identity, independent of the
  already-completed outgoing walk. On wireless paths, host and walker must
  authenticate the successor using the original paired session secret and
  committed predecessor receipt; a fresh TLS pairing alone does not prove
  ownership of a registered walker. Use a distinct, versioned MAC domain,
  fresh interval identity and explicit predecessor/sequence binding. Store
  prior interval receipts. An old or changed duplicate must not award rewards
  again; an exact retry must receive the existing receipt.
- An empty return contains a boolean joined flag, independent of its three
  capture indexes. The host computes the joining encounter as Group C using
  the retained host-selected seed and companion type context, and derives
  fresh native capture nature/IV seeds per interval. Do not trust peer-supplied
  species records, trainer identity or arbitrary Pokémon.
- `stageHgssEmptyReturn` checks trainer identity, save counter, route unlock
  and lack of a native outgoing companion, stages bag/PC/Watts/steps changes
  together, and never restores or modifies the previously returned Pokémon.
  The private `HgssEmptyReturnRecipe` supports the same journal replay,
  backup, conditional inactive-sector publication and receipt API as the
  existing native transaction; a registration-specific guard is mandatory.
- Retain the old profile and frozen result until receipt and the exact next
  profile are durable. For interruption or failure, either the old frozen
  operation is recoverable or the committed successor resumes, never both
  playable. An initial unregistered device must not synthesize a registration
  from a trainer's name or an arbitrary imported session.
- Receiving a new Pokémon must not silently drop outstanding empty rewards.
  Require return first when there are unsettled rewards or a wild companion.
  A deliberate explicit reset can later be supported as a separate action
  that forfeits pending rewards with confirmation.

## Integration order

1. Portable content/checkpoint and HGSS staging primitives (foundation).
2. Versioned, host-bound empty result/receipt messages and journal successor
   state, with rejection of forged registrations, altered retries and replay.
3. Native local and wireless, and Android local/SAF and wireless integration.
   The original occupied transfer contract remains compatible. Track the
   actual proof/commit state so a crash after the host commit but before the
   next walker profile cannot re-award rewards or strand the predecessor.
4. Expose Return Walk Results even before Group C joins; preserve Receive
   Pokémon and Save Manager access when no pending rewards would be lost.
   Use shared menu behavior, real imported route and joining artwork, and
   keep no-sleep selection respected without changing spontaneous event logic.
5. Tests: no-join/with-join/four captures, repeated empty intervals, same-name
   wrong trainer, active outgoing save rejection, full PC/bag, stale and
   altered receipts, interrupted publication/restart, original companion
   unchanged, all existing occupied-transfer regressions, on-device return
   and reopen on both host directions. Verify all four CI platforms before
   merging; physical hardware testing remains required.

The foundation alone is not a usable feature or a release.
