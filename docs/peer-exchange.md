# Peer exchange boundary (v1)

The core does not know whether two walkers are connected by IR, Bluetooth,
Wi-Fi, a cable or an in-process test harness. A device adapter owns discovery,
transport, retry and confirmation; a host/save adapter owns any
game-specific optional records, such as Trainer House information or Secret Bases.

`pwx::PeerPacket` in `core/include/pwx/peer.hpp` is an owned, bounded
logical record. It has no native platform types or borrowed pointers.

| Field | Limits / interpretation |
| --- | --- |
| envelope major | 1; change only for incompatible mandatory fields or framing |
| trainer identity | nonzero 16 bytes; randomly chosen stable app/profile identifier, not a hardware ID or display name |
| trainer and companion nickname | printable ASCII, at most 22 bytes each (nickname may be empty) |
| species namespace | printable ASCII, 1–80 bytes, from the walk session; independent of the recipient's game |
| species, form, gender, shiny, facing | opaque species ID (1–65535), byte form/gender, flags; no generation-specific validation |
| day/hour steps | original 0–99,999 and 0–9,999; hour cannot exceed day |
| extensions | 0–8 optional records, with a combined maximum of 4096 payload bytes; each has a namespaced type (ASCII 1–80 bytes), nonzero uint16 schema version, byte length and opaque bytes |
| optional small art | two 32×24 row-major indexed frames (shades 0–3, transparent 255) |

Zero padding on labels, unused bytes and absent art is validated. The
core retains well-formed optional records exactly, including unrecognized
types and schema versions. It never interprets their contents. Duplicate
type/version pairs and invalid lengths are rejected.

For instance, a future adapter could supply `hgss:trainer-house` schema 1
and `emerald:secret-base` schema 1 together. An HGSS-only host selects
`extensions.find("hgss:trainer-house", 1)` and ignores everything else.
These illustrative type names are not actual save schemas yet. A future
schema 2 can coexist with schema 1 if needed for old clients; advancing an
optional record's schema does not change the envelope major. Within the
established limits, adding optional record types or versions requires no
gameplay or codec update. The host decides whether to import an offered
record (including optional user choice and capacity checks), independently
of the walker's gift settlement.

## Integration sequence

1. Supply a stable random local identity with `setPeerIdentity(id)` when
   a link adapter is installed. It can only be set once per profile (or
   set to the same value again); save the checkpoint before exchanging.
   Existing settled checkpoints retain it. The device adapter owns
   generation; never use a public hardware identifier.
2. Both users choose **Connect → Trainer Exchange**. Each device calls
   `outgoingPeer(optionalExtensions)` while its core is awake in the pending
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
   exporting results. It selects recognized record type/schema pairs and ignores all others.
   Do not reject the ordinary gifts because the host cannot import a base.

## Canonical byte encoding

`encodePeer` and `decodePeer` define a transport-neutral v1 binary
envelope, **not** a raw-memory C++ struct dump. Integers are unsigned,
little endian. A datagram/stream adapter transports exactly the returned
byte count; it owns any external length prefix or fragmentation.

- Four magic bytes ASCII `PWXP`, then u16 envelope major (1).
- Trainer body: 16-byte identity, 22-byte trainer name, 22-byte nickname,
  80-byte species namespace (all labels zero padded), u16 species, u8 form,
  u8 gender, u8 appearance flags (bit 0 shiny, bit 1 fixed facing),
  u32 daily and u32 hourly steps.
- u8 artwork-present (0/1); when present, 1536 frame bytes.
- u8 record count (0–8); then each record in order: u8 type length,
  ASCII type bytes (no terminator), u16 schema version, u16 payload
  length, then exactly that many bytes. An older host can skip each
  unfamiliar record using its length without losing the base data.
- No extra trailing bytes; maximum envelope length
  `kPeerWireLimit` (6473 bytes). Reject malformed/truncated data,
  unsupported major versions, invalid flags and out-of-bounds records.

The envelope was introduced before any device transport was implemented;
earlier prototype C++ structures had no published on-wire format. The
new v7 local profile upgrades existing v6's single tagged team into an
extension with the identical tag, schema 1 and bytes. Upgrading a local
profile is separate from wire interoperability: older executables cannot
read newer checkpoint formats. Keep backups if moving between builds.
Transport-specific framing, authentication,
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
