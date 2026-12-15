# Local Wi-Fi discovery and transfer plan (V1)

Wi-Fi is the first shared transport for Windows, Linux, Android and 3DS.
Other platform transports (Bluetooth, IR, etc.) can use the same session
and result messages; the gameplay core and game save adapter never open
network sockets.

## User interaction

1. On the receiving device, choose Receive, then Wi-Fi. A walker receiving a
   new walk must be idle; a host receiving results must have the corresponding
   outgoing walk. The receiver opens a connection listener and advertises a
   short device alias on the local network while this screen is open.
2. On the sender, choose Send, then Wi-Fi. Listen for advertisements and show
   compatible receivers by name. Repeated beacons refresh the entry; receivers
   that stop advertising disappear after five seconds. Two devices can have
   identical names, so the UI also shows enough endpoint/pairing information
   to distinguish them. Advertise only on the chosen local Wi-Fi network.
3. The sender chooses a receiver. Discovery is not trust: both devices must
   explicitly confirm a connection using a secure pairing handshake before
   transmitting personal trainer or Pokémon information. A discovered device
   is never automatically connected or sent a walk.
4. Stop discovery on cancel, timeout, pause or when a connection is selected.
   No background beacons, Internet service, router configuration or full-save
   transfer is required on an ordinary shared LAN. Guest/AP isolation and
   firewall rules can prevent discovery; a future manual fallback is useful.

The host retains the save. It sends only the validated bounded walk session,
retains the recovery information, and writes the game save only after the
required confirmations and verified backup. A return is previewed on the
host, which displays the full reward journal; the walker waits until it
receives an authenticated durable commit receipt before clearing its session.
Retries must use the same walk ID and cannot duplicate rewards. Separate
receive purposes also support trainer exchange without confusing it with a
walk departure or return.

## Implemented discovery envelope (stage one)

The separate `pwx_lan_discovery` library provides a bounded portable codec,
receiver list, nonblocking IPv4 UDP sockets on POSIX/Winsock, and shared
ReceiveAdvertiser/SendBrowser lifecycle helpers. The codec
and receiver list are independent of OS APIs. The low-level socket adapter
accepts a broadcast address supplied by the caller. A platform adapter should
use the selected interface's directed IPv4 broadcast address when available;
the default destination is 255.255.255.255.

UDP destination port 45872, one beacon per second while actively receiving.
Wire format (not a native struct dump):

| Field | Length |
| --- | --- |
| ASCII magic OWLD | 4 |
| discovery version 1 | 1 |
| purpose: 1 walk, 2 return, 3 trainer exchange | 1 |
| receiver's listening stream port, network byte order | 2 |
| fresh opaque nonzero random receive-screen ID | 16 |
| display name length | 1 |
| printable ASCII device alias (no control chars) | 1–32 |

Maximum 57 bytes. Invalid, unknown-version, trailing or truncated packets are
discarded. The address is taken from the actual UDP source, not the payload.
The sender filters by purpose, retains at most 32 live candidates, refreshes
identical ID+source entries and expires each after five seconds with a platform
monotonic clock. The ID and offered endpoint are immutable for one receive
screen; the same ID on two observed addresses can represent separate network
paths. User selection pins the chosen endpoint. No save data, stable trainer
identity or session secret is broadcast. Advertisements are untrusted and can
be spoofed or dropped; they grant no authorization.

Tests exercise malformed wire data, two different receivers with the same
label, purpose filtering, stale expiry, bounded storage, cancellation and
real UDP loopback. Run:

    cmake -S . -B build -DPWX_BUILD_DESKTOP=OFF
    cmake --build build --target pwx_discovery_tests
    ctest --test-dir build -R pwx_discovery --output-on-failure

This first implementation is **discovery infrastructure only**. The actual
receiver listener/pairing, encrypted and authenticated stream,
departure/return transaction messages, Android network permissions and
platform menus, 3DS socket setup and cross-device hardware tests are not yet
wired. No functional Send/Receive menu claims to be ready until those are
completed. Transport code must never write game saves directly.
