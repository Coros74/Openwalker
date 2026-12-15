# Departure handoff (protocol v1 foundation)

This is an internal protocol milestone, **not an enabled transfer screen**.
The existing Wi-Fi diagnostic still exchanges only its synthetic messages,
and the 3DS SD browser remains read-only. The walker gameplay core has no
socket, save-file, TLS, or cryptographic dependency.

## Transport

`pwx_stroll_handoff` is an optional adapter over the existing mutually
confirmed TLS 1.3 `SecureLink`. Hosts and walkers must compare and approve
the full channel-binding code on both devices before the adapter can send
anything. A Walk-purpose channel is required, with host as Sender and walker
as Receiver. Return, trainer-exchange and diagnostic purposes cannot use
these frames. Discovery and direct-IP endpoints use the same TLS pairing.

Frames start with ASCII OWD1, version 1, one message-kind byte, and a
big-endian 32-bit payload length. The payload begins with 32 lowercase
hex walk-ID bytes and 64 lowercase hex native departure-image SHA-256 bytes,
then five fixed 32-byte values: document SHA-256, activation commitment,
cancellation commitment, receiver nonce, and decision proof. Only Offer
contains an appended existing WalkSession JSON document (at most 128 KiB);
all controls have exact fixed length. The frame never includes a raw game
save, native journal, or PK4 resume data. The codec validates the session
with its existing importer and matches its embedded transfer binding, and
hashes the exact bytes including artwork. Invalid sizes, extra/truncated
bytes, purpose/direction mismatch, and stalled partial frames fail closed.
Frames stream in bounded chunks through TLS, not socket-sized assumptions.

## Two-phase departure

1. Host selects and stages the native transaction; the game is closed and
   the host's verified backup and private save journal are prepared.
   Host creates a versioned offer from the selected session, with the same
   walk ID and SHA-256 as the staged native departure image. Two independent
   PSA CSPRNG secrets are held only in its private handoff record (activation
   and cancellation); the Offer has only their SHA-256 commitments.
2. The receiver validates the offer, obtains local consent, and durably
   retains the prepared document plus a fresh random receiver nonce. It
   sends Prepared only **after** the private record is confirmed durable.
   A prepared document must never be loaded as gameplay or produce rewards.
3. Host durably records the exact receiver nonce. The host user explicitly
   approves committing. Host persists commit intent before invoking the
   existing idempotent native publication callback. Native publication must
   verify exact walk ID, staged-image SHA, native journal identity, and
   exact verified commit/receipt. A pending/error result does not activate.
   Commit can be retried after disconnect or a process restart.
4. Only after the native commit and the host committed record are durable,
   host sends Activate with the secret and the exact receiver nonce. The
   receiver verifies its stored offer, commitment and nonce, persists
   WalkerActive, then sends Activated. Host persists its final receipt.
   Both sides can replay the same phase without generating a new walk or
   reapplying the native commit. Host must send Offer and receive the same
   Prepared nonce on **each** new paired connection before sending a
   decision; a different device with a new nonce cannot obtain activation.
5. Host can cancel before intent, durably recording the cancellation,
   then sending Abort with the *separate* cancellation proof. Receiver
   persists a cancelled tombstone before acknowledging Aborted. If the
   Prepared receipt was lost, host can retry the offer to the same walker
   and finish cancellation. Cancellation proof cannot authorize activation.
   A prepared receiver cannot unilaterally discard the reservation: host
   could already have published while the network was disconnected. After
   commit intent, finish the same transaction, do not cancel or start over.

The proof is continuity with the already paired host and receiver, not
remote attestation of a game save. An approved host is trusted to enforce
its local verified native save transaction. TLS protects data in flight;
the host's two independent secrets and receiver nonce remain private until
the respective encrypted protocol messages require them. No keys or
documents should be logged or advertised.

## Persistence boundary and tests

The state machine takes a narrow `HandoffPersist` callback. Each transition
is gated on it; uncertain failures freeze the instance so the platform must
reload actual durable state. The versioned record codec includes a SHA-256
checksum covering the phase, secrets and exact offer so torn/corrupt
private records fail validation. This checksum is not authentication
against malicious local file edits. The platform must implement exclusive,
app-private durable record persistence and serialize operations; it must
retain cancelled/completed IDs as replay tombstones. The active walker
profile must be bound to the one active walk ID and restore prior progress
instead of reinitializing gameplay after a duplicate activation. Actual
platform record storage and UI orchestration are the next milestone.

Synthetic tests use the exact codec and simulated durable storage with
failure-before and uncertainty-after persistence, create fresh real TCP/TLS
loopback pairs, transfer a multi-chunk session, interrupt native commitment,
lose/replay receipts, reject wrong receiver tokens, distinguish cancellation
from activation, reject oversized/wrong-direction/partial frames, and check
restart recovery. A separate independent generated HGSS fixture test stages
the real native departure, prepares the real file journal and publishes a
disposable copy, interrupts after exact image flush before the native
receipt, reconnects, resumes publication, then activates the selected
Pokémon. The original fixture stays unchanged. Neither test performs real
user-save writes or tests physical 3DS/Android storage; native device link
probes compile and link the new adapter without opening a network interface.

### File-backed private handoff storage

`HandoffFileStore` implements the persistence callback for a caller-selected
role-specific directory; use Android app-private files and a dedicated
OpenWalker directory on native 3DS SD. The parent directory must exist.
Unlike the portable game, this is a filesystem adapter. The platform must
serialize writers and exclusive recovery; concurrent OS processes or
external modification of these private files are outside the contract.

Each generation is an exclusive `gNNNN.dat` file with a role, sequence
number, preceding sealed-generation digest, bounded OWJ1 record and SHA-256
envelope checksum. A separate exclusive completion marker binds the exact
generation and chain. Files are flushed, reopened and compared byte for
byte before success; POSIX also flushes directory metadata. Windows uses
`_commit` and native 3DS uses file flush via libctru. There is no
rename-over-existing, hard link, or truncation of prior generation files.
A subsequent load reflushes the most recent verified sealed generation.

A stale writer must reload if the chain changes. Even a valid encoded
record cannot regress a phase, skip commit intent, replace a pending or
active walker, change the offer/nonce, or reuse an older walk ID. Completed
cancellations can begin a distinct new ID; their old records remain
readable tombstones for idempotent cancellation acknowledgement. A host
whose departure is complete and a walker with an active walk remain locked
until a future verified return/recovery retirement operation; this adapter
does not clear them or reset an existing gameplay profile. The role log is
bounded to 1024 generations and fails closed at capacity; a later archival
policy must retain replay tombstones rather than delete them.

A missing or prefix-torn final marker is **NeedsRecovery**, with no usable
prior state exposed. After exclusive startup, recovery seals the *same*
valid candidate with another exclusive marker. Only a torn record with no
commit marker can be explicitly skipped, preserving its bytes and a
chain-bound skip marker. A damaged committed record, corrupt non-prefix
marker, gap, wrong role or nonmonotonic transition is an error; it never
silently exposes an earlier phase. A bounded four attempts per marker
type avoid overwriting uncertain markers. This protects application-level
interruption and detectable corruption, not arbitrary loss of the SD
card or externally deleting/rolling back multiple private files. Never
delete the journal to reset a walk.

Native fixture tests now use actual independent file-backed host and
receiver handoff journals across new instances and fresh TLS connections,
in addition to the actual local native HGSS publication journal. They cover
a torn active receipt (restore active rather than prepared), stale writers,
wrong role, damaged committed generations, cancellation tombstones and
attempting to start over an active receiver. The native platform link
probes include this portable adapter, but physical application storage and
profile activation are not wired to UI yet. The synthetic test still uses a
test-local native session builder and exact native commit callback; these
must become a reusable host adapter before enabling real transfer.

### Native HGSS departure adapter

The optional host-only `pwx_hgss_handoff` library now exposes
`prepareNativeDeparture` and `commitNativeDeparture`. The host provides
the exact reviewed raw HGSS image and selected PC slot/course, its local
source and journal/backup paths, and host-derived seconds-since-midnight
encounter seed and enhancement choices. Preparation requires a fresh
byte-identical source, a valid native departure and unlocked course, and
an English HGSS trainer. It stages the image, derives the actual selected
companion and encounter group metadata, creates a random 128-bit walk ID
with PSA, and computes the SHA-256 of the staged native image. The portable
session JSON contains the selected companion, route/item/encounter data,
optional borrowed two-frame large/small LCD artwork per creature and route
art, and transfer binding. Absent art uses neutral placeholders; invalid
pairs fail before backup and no copyrighted art is bundled. The source
save and native PK4 bytes never enter the session.

The native journal records the private encounter seed, enhancement choices
and exact document SHA alongside the existing saved before/after images
and recipe; original binding and source identity can be restored from
verified local journal data rather than asking a peer. Preparation creates
a verified independent backup and a unique journal without writing the
source. The native builder returns both the portable document and a
**private local context hash** over journal path, selected local source
path, walk ID, native image hash, session hash, slot, course, seed and
enhancement choices. Pass that hash to `StrollHandoff::startHost`; it is
stored in a checksummed OWJ2 host record, not in any network message.
Unbound OWJ1 records remain readable for protocol tests; they cannot
authorize the native remote commit.

After pairing, receiver preparation and explicit host confirmation,
`commitNativeDeparture` reloads the actual private HostCommitIntent,
requires the exact ID and image hash, resolves the source from the local
journal (never from a peer), and calls the native publisher. The publisher
runs a mandatory guard on its own revalidated journal recipe, snapshots
and independent backup before any source mutation or already-committed
receipt replay. The guard matches the private context hash, exact document
and native after-image hashes, native stage, trainer, companion,
route/item data, selected encounter metadata and no-sleep option. A valid
remote departure journal cannot be published through the generic local
publisher without this guard. This protects against substituting a
byte-identical save at a different path, wrong journal/recipe, wrong
walk ID/hash, stale preview, or changed snapshot/backup. It still assumes
trusted local host code, app-private storage and a closed game.

The independent synthetic HGSS TLS/in-place integration test now uses
this reusable adapter, real file journals and synthetic art. It rejects
unbound or alternate-source journals and corrupt backup/image, interrupts
the native commit before receipt, loses a completed callback result,
reconnects, revalidates the already-committed receipt and activates exactly
the selected native creature. The original fixture remains unchanged.
The optional cross-platform link probe references the host-only library
without accessing application data. The actual 3DS/Android device screens,
asset-pack lookup and persistent gameplay activation are not yet wired.
