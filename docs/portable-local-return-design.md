# Design proposal: return to a moved HGSS save

Status: **not implemented**. This design keeps local and ordinary wireless returns
unchanged until the new transaction has its own cross-platform tests.

A local stroll should not become permanently tied to the physical device holding
the original save. The desired flow is **Connect → Return Pokémon → Send to
another device** on the walker and **Return from Walker** on the save manager.
The destination selects the current matching HGSS save and reviews the return.
No complete save is sent over the network.

## Why enabling the button alone would be wrong

- Android `LocalWalkJournal` holds the private departure binding, seed, session,
  deterministic reward entropy, carry context and snapshots. Its hosted
  counterpart lives in a separate journal. Native 3DS and desktop have their
  own private save-transaction journals.
- `transport/src/stroll_return.cpp` authenticates a return using the original
  host and walker handoff record (activation proof, receiver nonce and session
  identity). The normal return offer carries results, not the native binding
  or authority. Android `WifiHost` and `wifi_host_jni.cpp` reject unknown hosted
  journals; desktop `HostReturn` and `host/hgss/native_return.cpp` require an
  original remote-departure record. A local stroll has no such remote record.
- `validateBinding` in `host/hgss/save_preview.cpp` checks the trainer/game,
  active native outgoing state, exact original PK4, course, original box,
  departure-counter floor and absence of duplicate PC identity. This supports
  normal game progress after departure, but it is not a unique historical walk
  identifier: a recovered unchanged Pokémon departed again on the same
  course/box could meet those checks. Empty-walker successors have still less
  native state available for historical identification.
- The exact SHA-256 of an untouched committed departure image is a narrower
  identity test. It would reject a legitimately played and re-saved file, and
  it would still assume the player did not restore old copies. It alone does
  not supply a return protocol or a recovery receipt.

## Proposed portable authority and lifecycle

Use a separately versioned, bounded portable registration instead of pretending a
local walk is an earlier wireless departure. Design the registration and
publication contract first in the common host/transport layer. Keep detailed
game-specific validation in HGSS; do not write arbitrary bytes into unused save
fields.

1. **Source active**: the walker validates its existing committed local journal
   and freezes the exact return checkpoint and registration. The portable
   claim includes walk ID, original departure-image and session digests,
   game-specific serialized native binding, selected session/route/encounters,
   departure counter, reward seed/options, deterministic capture/friendship
   inputs, any already-reviewed same-save carry, and latest receipt/sequence
   where supported. Never transmit a full save; the binding necessarily
   includes the original outgoing PK4. Canonical encode and validate semantic
   consistency, sizes, IDs and digests before transmission.
2. **Pair and prepare**: use existing mutually confirmed TLS transport via Wi-Fi,
   Bluetooth or native platform adapter; new message version negotiates the
   portable return capability. The destination durably records the immutable
   registration digest and a fresh random receiving nonce. Return proof binds
   the registration, result, and chosen receiving nonce; use an independent
   portable-transaction key/proof, not a fabricated original wireless handoff.
   Reject re-pairing to a different receiver after authority is granted.
   Destination validates the selected current save and stages the existing
   native return against the binding, including capacity, legality and all
   previously carried rewards; show the normal review and closed-game warning.
3. **Authority grant**: source writes an exclusive durable grant for the
   specific destination/nonce and frozen result before issuing authorization.
   From this point it cannot resume walking, start a new local return, move
   its authority to another receiver or perform conflicting recovery. Before
   grant a cancellation is safe; after grant only resume the same transaction.
   Destination persists grant, then backs up and writes using its normal
   verified publication journal. Never authorize a raw received after-image.
4. **Commit and receipt**: destination stores an exact bound receipt only after
   verified native commit; replay resends the same receipt, not additional
   rewards. Source checks the receipt against its frozen ID, sequence,
   destination nonce and result digest before retiring the local journal and
   retiring/updating the active marker. Persist source tombstone before allowing
   another walk. App restart or lost response must recover the same grant and
   exact offer/receipt. A lost-device scenario after grant requires documented
   recovery against the destination authority, not a second local commit.
5. **Save move/registration history**: for a save that has been played since
   departure, validate the active native binding and a portable registration
   that establishes that this is the live authorized walk, including retired
   IDs and predecessor receipts. A future explicit export/import/move flow can
   associate this authority with the moved save and prevent OpenWalker from
   independently recovering/redeparting that registration. It cannot prove
   an arbitrary externally edited, restored or independently copied HGSS save
   is the same historical walk. Fail closed when ownership history is absent
   or inconsistent. Preserve normal same-device return semantics and don't
   claim protection against external save rollback. For legacy local active
   walks lacking migration history, an untouched exact departure-image hash
   can be one conservative migration eligibility rule; refuse changed-image
   migration unless verified registration history is established. Do not
   require exact full-image hash for ordinary local return.

## Scope and progression

Start with **occupied local stroll → explicitly paired remote return**, covering
both original and carried rewards only once the registration contains the
necessary frozen data. Registered-empty follow-on return is a separate case:
verify the prior committed receipt and increasing sequence before any new
rewards, retire the former authority, and keep the successor registered to the
same save. No remote empty return without portable predecessor history.
Existing remote-origin → original host return and supported remote-origin
local target flows remain separate and unchanged; migration between hosts
should be a later covered case, not an implicit fallback for unknown IDs.
Older clients must reject new messages safely and leave the walk intact.

## Required tests before enabling UI

- Pair across independently persisted source and destination; moved untouched
  save accepted, correct subsequently played save with verified authority
  accepted; wrong trainer/course/PK4/box, stale counter, restored/redeparted
  companion, duplicate identity, corrupt or truncated registration and
  mismatched digest rejected.
- Finish native write exactly once, preserve unrelated game changes, stage
  verified independent backups, enforce PC/item capacity, reproduce deterministic
  selected encounters, nature and friendship and previously earned rewards.
- Interrupt/restart both ends at every prepare/grant/publication/receipt boundary,
  including lost receipt, uncertain commit, second device/nonce, stale local
  return/recovery, old walk and replay. No duplicate rewards; no premature
  retirement; no advancement on an uncommitted save.
- Empty registered successors, replayed predecessor receipts and migration
  after a return; legacy local registration without history; older app rejection.
- Exercise entry points and transport end-to-end on Android, 3DS, Windows and
  Linux, including real saved-game copies and both Bluetooth and Wi-Fi
  where available. Keep existing local and wireless integration tests passing.

## Current workaround

On the original device holding the local walker registration, select **Local
Save** when returning and browse to a copy of the current matching HGSS save.
If the save was moved, copy that current save back first (close the game),
return through the normal verified local flow, then move the updated save to
the desired device. Do not restore an older backup solely for the return.
