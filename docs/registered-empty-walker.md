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

## Wire and retained-profile foundation

The original OWR1 return frame remains byte-for-byte compatible. OWR2
uses the same 112-byte frame size, root walk ID, role and TLS purpose, but
has a positive 32-bit interval sequence, a separate joined flag, and packs
the three two-bit capture indices. The MAC binds the original root document
and departure hash plus the previous committed receipt proof. Each interval
has a distinct deterministic domain-separated native transaction ID derived
from the root ID and sequence, not the reward contents. Altered retries
therefore cannot allocate new transactions.

`ReturnFileHistory` stores exact offer/receipt pairs in a separate private
directory, checks all contiguous proofs using the original role/record and
rejects detached records. Host code must call it only after explicit approval
for offers and verified native/SAF publication for receipts. Walker code
stores the frozen offer before transmission and the verified exact receipt
before activating a successor. Transfer recovery retries the same pair.
The per-registration history is bounded at 8192 intervals; no silent
deletion or reuse at that limit.

`retainEmptySuccessor` uses a separate private profile base for each
interval and retains exactly the derived route package plus a fresh reward
checkpoint. It preserves the saved hardware counter baseline and existing
settings, including No Sleep in the retained empty content. It is idempotent
on restart and will never reset an already-advanced successor. The adapter
must explicitly enable `setRegisteredEmpty` and provide return/receive
capabilities after verifying registration ownership; arbitrary route-only
packages do not become eligible for live returns.

The 3DS host receives OWR2 using the same graphical wireless workflow, with
guarded native save publication and a separate per-root return history.
Existing occupied OWR1 sends remain accepted; replay of an old committed
OWR1 transaction can populate the history from its exact verified receipt.
This is still a development branch: the platform walker successor selection
and Android/local adapters must be integrated before the feature is usable.

For replacement with a new Pokémon, preserve an empty registration if a
new departure/receive is cancelled. Keep prior records archived and select
only one durable active/registered profile. Do not expose a frozen interval
as playable or silently drop outstanding new steps, Watts, a joined Pokémon,
or inventory when switching.
