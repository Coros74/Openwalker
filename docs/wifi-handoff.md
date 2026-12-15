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
