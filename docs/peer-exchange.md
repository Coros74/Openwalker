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
HGSS Trainer House schema 1 is implemented; the Emerald example is reserved for future work. A future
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
## Authenticated exchange and exact recovery

The connection adapter first authenticates a `TrainerExchange`-purpose
TLS channel, including the existing six-digit code comparison, before
`PeerExchange` can exchange any bytes. Each side sends only its stable
random app identity initially. The local journal then freezes its offer
for that peer and activity day before the packet is transmitted.

The pair is identified by SHA-256 over both canonical packets (sorted by
identity, not by radio sender/receiver roles). Both sides independently
review the other trainer and approve. Each approval must durably store
the exact pair before sending a `Ready` frame. Only after both Ready
frames does the adapter settle the reward. A `Committed` frame explicitly
confirms the local checkpoint was written and the matching receipt
persisted. The shared byte channel is bounded and rejects wrong purpose,
identity, digest, frame order, size or duplicate control messages.

`PeerFileJournal` stores a sealed installation identity and append-only
per-peer/day offer, consent and committed receipt files. A local profile
scope prevents an old unfinished encounter from being applied to a
different walk. `WalkerPeerExchange` connects the real core to that
journal: restore the exact frozen own snapshot, check daily eligibility,
use `completePeer` only once and verify the checkpoint before returning a
receipt. If the checkpoint was written but a receipt was lost, a same-day
retry reuses the exact frozen packets even if steps have changed or the
two participants swap connection roles. A completed previous encounter
can replay a receipt but cannot grant another gift or Watts. A new day
allows a fresh encounter. An interrupted connection can leave one side
committed while the other needs recovery; there is no distributed rollback
or claim of an atomic simultaneous write.

The secure stream protocol and journal are device agnostic. HGSS-specific
Trainer House extraction and save import are separate integration steps. The current tests drive
the actual core over a TLS loopback, with both independent consent, a
failed receipt following a real checkpoint, role-reversed retry, future
opaque extension retention and no duplicate gift. Choose **Connect → Trainer Exchange** while walking with a Pokémon.
One player chooses **Wait for trainer** and the other **Find trainer**.
Both choose the same transport (Wi-Fi across platforms, Bluetooth between
Android devices, or local wireless between 3DS devices), compare six
digits, review the trainer and confirm. The waiting trainer’s display
name is discoverable only on that explicit screen; BLE advertises up
to eight printable characters and a short random suffix, not IDs,
party details, steps, or a save. The original encounter animation
plays after the verified reward returns to the walker.

An English HGSS departure can snapshot up to six valid party members
(not eggs) from the verified source sector into the optional
`hgss:trainer-house` schema 1 record. It contains the game’s 384-byte
Trainer House profile and party format, not a save image. The canonical
session preserves it through retained empty walks, and the authenticated
trainer exchange keeps it as opaque bytes. At this stage the receiver
stores the record in the walker checkpoint; writing it to HGSS on a
return is a separate step. Existing old sessions may lack a party
snapshot; their trainer encounters and gifts are still usable.


## Returning Trainer House cards

An English HGSS departure may attach a compact stock party snapshot with
up to six able-to-battle, non-Egg Pokémon. During an encounter this typed
record travels alongside the normal trainer preview and gift. On a
return, only recognized HGSS v1 cards from the current interval are
included (at most ten, oldest first). The successor keeps the daily
deduplication list, not the already-returned cards.

The optional return supplement is `HGT1`, a one-byte nonzero count, then
that many stock 384-byte cards. `OWR3` uses the same fixed 112-byte prefix
with packed captures and interval number, then a two-byte big-endian
supplement length and 1–4096 bytes. The MAC and exact receipt include the
length and supplement. Unextended OWR1/OWR2 messages and existing
journals stay byte-identical. Both devices need OWR3 support when a
return carries cards; an older receiver cannot acknowledge a partial
return. Unknown supplements are not interpreted as native save data.

The save adapter validates native fields and ignores unsafe incoming
cards, leaving ordinary rewards available. Accepted cards are staged
with the verified save transaction and its backup, including replay
recovery. Existing trainers are moved to the end when refreshed; a
full roster evicts the oldest slot and shifts the native daily battle
flags, matching stock HGSS. No native save changes during an encounter
or merely reviewing a return. Layout and shifting behavior were checked
against the pret/pokeheartgold Trainer House structs and overlay 112.
