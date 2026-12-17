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

## Native 3DS lifecycle

The native walker now chooses a new private profile by committed return
interval after each return, for both local saves and remote hosts. An
authenticated wireless receipt is retained before successor preparation.
Startup can reconstruct a missing successor after receipt publication;
it verifies the preceding frozen checkpoint against the exact signed
offer before resetting reward counters. The old OWR1 frozen return files
are imported only when they authenticate and match that saved checkpoint.
An older already-retired installation cannot infer a registration and
continues to start unlinked until the next genuine stroll.

For native local transfers, the original transaction ID remains the
root registration. The first return keeps its old transaction identity;
later scoped transactions have distinct interval IDs and a guard matching
the saved checkpoint/binding. Startup advances only through verified
committed receipts. An interrupted publication freezes inputs/steps
until recovery. A clean registered walker can suspend its old control
marker/remote handoff chain while attempting to receive or start a new
companion. Cancellation retains the original registration; once the new
departure is committed/activated, archive the old clean registration.
A pending replacement and a frozen return are not playable states.

The 3DS adapter sets the core's registered-empty capability only when
the registration is proven by its local transaction or remote chain.
The walker can return Watts and items before a companion joins and can
return a wild companion separately from all three Radar catches. Pending
rewards or a joined companion prevent switching to another walk. The
graphical journal identifies empty rewards and the wild companion.

Native mock and generated-save regression tests cover OWR1 migration,
a second and third interval, interrupted wireless receipt/successor,
local interruption before commit receipt, joining Group C, clean
replacement and original save preservation. Android's local and remote
registration adapters are still outstanding. Actual 3DS testing is
pending; do not publish this branch as a release.

## Android wireless walker

Android retains the authenticated OWR2 history and a separate app-private
profile per interval, using the same portable successor helper as the 3DS.
The return controller reads the actual saved checkpoint, not a Java UI
estimate; the offer is immutable before sending. Interrupted receipts
reconstruct a registered successor on restart. App/foreground pedometer
lifecycle recognizes Registered/RegisteredFrozen states, stops tracking
when a transfer starts, and reopens the current successor after its
verified receipt without clearing data or reusing an earlier profile.
The Save Manager remains accessible from a registered walker, but new
walker replacement is allowed only if its empty interval has no rewards.
A clean registration is moved to a fallback chain during a new receive;
cancellation preserves it, while a new durable activated profile archives
it. An older frozen OWR1 offer is migrated only after authentication.

The actual Android JNI/TLS loopback regression now completes occupied
return, an empty rewards-only interval, a Group C companion join/return,
and interrupted exact replay, checking active/registered JNI state and
receipt-driven profile replacement. The ordinary Android host JNI
regression still passes. The new pure JNI stageEmptyReturn primitive
exposes the same guarded HGSS empty-return staging (including a fourth
species summary slot) for the pending Android SAF host/local journal.
Android host and local full transactional integration still remain.
