# Peer exchange boundary (v1)

The core does not know whether two walkers are connected by IR, Bluetooth,
Wi-Fi, a cable or an in-process test harness. A device adapter owns discovery,
transport, retry and confirmation; a host/save adapter owns any
game-specific Trainer House or team information.

`pwx::PeerPacket` in `core/include/pwx/peer.hpp` is an owned, bounded
logical record. It has no native platform types or borrowed pointers.

| Field | Limits / interpretation |
| --- | --- |
| version | 1; unknown versions rejected |
| trainer identity | nonzero 16 bytes; randomly chosen stable app/profile identifier, not a hardware ID or display name |
| trainer and companion nickname | printable ASCII, at most 22 bytes each (nickname may be empty) |
| species namespace | printable ASCII, 1–80 bytes, from the walk session; independent of the recipient's game |
| species, form, gender, shiny, facing | opaque species ID (1–65535), byte form/gender, flags; no generation-specific validation |
| day/hour steps | original 0–99,999 and 0–9,999; hour cannot exceed day |
| team | optional opaque 0–1024-byte data, with printable 1–80-byte format tag identifying the game/format if nonempty |
| optional small art | two 32×24 row-major indexed frames (shades 0–3, transparent 255) |

Zero padding on labels, unused bytes and absent art is validated. A host
can supply format-tagged team data when creating the outbound packet; the
core retains received bytes exactly, and does not parse or fabricate teams.

## Integration sequence

1. Supply a stable random local identity with `setPeerIdentity(id)` when
   a link adapter is installed. It can only be set once per profile (or
   set to the same value again); save the checkpoint before exchanging.
   Existing settled checkpoints retain it. The device adapter owns
   generation; never use a public hardware identifier.
2. Both users choose **Connect**. Each device calls
   `outgoingPeer(optionalTeam)` while its core is awake in the pending
   connection screen. The first successful packet freezes trainer/companion
   and step metadata for that exchange. Subsequent calls reuse it; steps
   keep accruing normally. Hold the returned packet in the adapter and
   retransmit that exact packet if necessary.
3. Exchange the packets. Both sides call `canAcceptPeer(incoming)`
   without mutating their gift history. Reject invalid data, incompatible
   versions, self, empty walker, unset identity/clock, already-met peer,
   absent outgoing offer, and a full daily replay list. The active course
   must have a valid item table. No species catalog lookup is needed.
4. Only after the adapter confirms a successful bidirectional exchange,
   each side calls `completePeer(incoming)` with the agreed incoming
   packet. It rechecks eligibility, grants the appropriate local gift or
   watts, stores the roster/diary and enters the automatic encounter
   presentation. Save the settled checkpoint. Cancellation before this
   step leaves the local reward state unchanged. A new day cancels a
   pending exchange and requires a fresh offer.
5. The host can inspect `peers()` and the local diary when eventually
   exporting results. It interprets supported team-format tags and ignores
   unsupported ones rather than treating all peer records as HGSS teams.

This is a typed core API, **not** a raw-memory wire layout. A future common
codec should encode fields explicitly with fixed integer byte order,
length checks, and versioning. Transport-specific framing, authentication,
privacy consent, timeout/retry policy and distributed settlement are not
implemented. A remote packet is untrusted input; the core validates its
shape and deduplicates stable IDs, but does not assert that a remote
device's reported stats/identity are authentic. The adapter is responsible
for matching acknowledgements to the current live exchange, not replaying
previous-day packets into a new handshake. Local completion is atomic
in memory; it is not a distributed transaction.

The Linux, Windows and 3DS demo frontends intentionally have no actual link
adapter. They show the connection screen without simulating a network
connection or fabricating a gift. `tests/peer_tests.cpp` walks two
independent core instances through the complete bidirectional exchange;
their namespaces and route item tables differ.
