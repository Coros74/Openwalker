# Desktop Save Manager integration

Windows and Linux share one application. The desktop host is a capability
of that application, not a second distribution. The existing SDL walker
still supports explicitly simulated steps; a real step source can be added
independently.

The C++ desktop adapter is enabled when the native HGSS save handler and
secure transport are built. It currently provides:

- Read-only selection of a raw HeartGold or SoulSilver `.sav` or numbered
  `.savN` file, its PC Box Pokémon, and a route unlocked in that save.
- A separately approved, exact-source departure preparation with verified
  backup and durable private journal. The authenticated departure cannot
  mutate the save before the other device confirms and the host approves.
- Authenticated return review against the locally chosen file, even if the
  player moved it. Existing journal and receipt checks handle restart and
  retry without adding the same rewards again.
- Local IPv4 adapter enumeration. The settings view can offer a choice
  when more than one adapter exists; merely enumerating sends no packets.

The UI owns the file dialog, PC Box/course view, discovery and pairing
screens, and the warning to close the emulator before authorizing any
write. It keeps one host transaction in use at a time (including a
process lock protecting the writable app data). Discovery/listening only
runs while the corresponding transfer is open. The host keeps the
original save and private journal; it sends only the portable walk
session and receives only authenticated stroll results.

The foundation is exercised on a disposable generated HGSS save over a
real loopback TLS connection. It covers read-only browsing, rejecting
eggs/locked routes, stale preview rejection, draft restart, paired
departure, moved-save review and a verified exact return receipt.

This is an integration milestone, not a public build exposing the new
desktop menus yet.
