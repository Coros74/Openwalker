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
| discovery version 2 | 1 |
| purpose: 1 walk, 2 return, 3 trainer exchange, 4 diagnostic | 1 |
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

## Direct IP and TCP infrastructure (stage two)

Discovery is optional. Receive obtains the selected Wi-Fi IPv4 address and
binds the TCP listener specifically to it, normally on port 45873. It can
choose an available alternate port if necessary and display the actual endpoint
(for example, `192.168.1.22:45873`). The receiver advertises that *same*
listening port in its UDP beacon. On the sender, Enter IP address accepts
dotted decimal or dotted decimal plus port; a bare IP uses 45873. No DNS,
ambiguous octal, wildcard or multicast. The platform adapter rejects the
selected subnet's directed broadcast address and validates the selected
Wi-Fi route. Direct IP does not open the discovery socket at all. Mesh
routers that suppress broadcasts may allow unicast; guest network isolation
that blocks unicast prevents either method.

The screen establishes the expected purpose:
- Save manager **Receive from walker**: return results.
- Empty walker **Receive from game**: new walk.
- Trainer exchange: trainer peer packet.
Both parties must confirm the same purpose in the authenticated handshake;
a direct IP is not a bypass of the role check or user confirmation.

`LanTcpListener` binds only a concrete local IPv4 address, exposes the actual
bound address/port, accepts one TCP peer and closes the listener to avoid
unexpected additional connections. `LanTcp` performs nonblocking connection,
validates the connected peer endpoint and has an explicit deadline/cancel.
It transfers at most 16 KiB per nonblocking call and reports partial
progress, would-block, EOF and failure distinctly. No background network
thread, save handler or session handling is inside the socket class.

The 3DS compile includes a scoped `ThreeDSWifi` adapter for libctru's SOC
socket initialization and selected address, mask and broadcast lookup.
It does not change Wi-Fi profiles. Its sockets and SOC lifetime must be
closed when the connection screen ends; the ordinary walker loop must
not initialize them. See devkitPro's
[libctru SOC API](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/soc.h)
and [nonblocking SO_ERROR limitation](https://github.com/devkitPro/libctru/issues/412);
physical testing is still required. The Android NDK also cross-compiles the
shared transport; the actual Wi-Fi selector, network permission and UI have
not been connected. No network permission has been added to the Android or
CIA packages yet.

**The raw TCP stream is not an authenticated transfer channel.** It exists as
the socket I/O below an audited TLS implementation. It is not exposed in a
normal user menu and must not carry any trainer, Pokémon, save or walk data.
Before gameplay messages can be enabled, implement a standard TLS channel
and explicit mutual verification (for example, compare the matching
channel binding on both screens using the TLS exporter described in
[RFC 9266](https://www.rfc-editor.org/rfc/rfc9266)); require both confirmations,
bind the transfer kind/identity to that channel and preserve transaction
receipts. Do not use a discoverable beacon ID, low-entropy shared PIN or
uncertified endpoint as a cryptographic key. Choose and verify the actual TLS
dependency against all platform toolchains first. No proprietary data
is used by the socket tests.

`pwx_tcp_tests` uses real nonblocking loopback TCP to test manual IP,
discovery-to-TCP connection, two-way synthetic 128 KiB transfer, partial
reads, bounded chunks, listener closure, disconnect and refusal. It
does not prove true cross-device Wi-Fi or encrypted gameplay transfer.

## TLS 1.3 user-verification channel (stage three)

Optional `pwx_secure_link` uses the upstream maintained
[Mbed TLS 4.1.2 LTS](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-4.1.2)
and TF-PSA-Crypto submodule, pinned by exact commit including framework
gitlinks in `tools/fetch_mbedtls.sh`. The dependency is built from source
only when `PWX_BUILD_SECURE_TRANSPORT=ON`; no extra crypto dependency or
network access is added to the normal gameplay application yet. The
library is dual Apache-2.0 OR GPL-2.0-or-later; OpenWalker uses the
Apache-2.0 option. Preserve upstream license/notice on future packaging.

Every connection performs a new TLS 1.3 ECDHE handshake with an ephemeral
P-256 self-signed receiver certificate protected by AES-128-GCM. No
session tickets, legacy TLS, or shared PIN. The receiver generates its
certificate with PSA and neither device trusts the unverified channel
yet. Each endpoint derives the full 32-byte
[RFC 9266 TLS exporter](https://www.rfc-editor.org/rfc/rfc9266), label
`EXPORTER-Channel-Binding`, zero-length context. Pairing version 2 uses
a fresh random 32-byte nonce on each side and a two-phase exchange over
TLS. Each endpoint sends a SHA-256 commitment to its nonce, binding it to
the exporter, protocol version, purpose and sender/receiver role. Only
after exchanging commitments can either side reveal its nonce. Each
verifies the other's commitment before displaying a code. The code is
derived from SHA-256 of a distinct domain label, purpose, exporter, and
both nonces (sender then receiver); reduce the first 64 bits modulo one
million and display zero-padded as three digits, a space, three digits.
This prevents adaptive code selection after learning the other nonce;
a six-digit match gives approximately a one-in-a-million chance per
properly committed impersonation attempt. Users must compare all six
digits on both devices and explicitly confirm; mismatch or failure
aborts, never automatically retries or approves. No PIN is used as a key.
New pairing requires version 2 on both devices; old discovery beacons
are ignored and there is no insecure fallback. This remains a single-use
manually authenticated TLS channel, not public CA trust.

Once each user approves, the two ends exchange only an encrypted six-byte
confirmation: ASCII OWP2, receive purpose, sender/receiver role. Both
confirmations must be complete, and purpose and opposite role must match,
before the secure link permits queued, bounded application I/O. No
trainer or game information is sent in the handshake. A timeout (30 s
handshake, 120 s confirmation), role mismatch, disconnect or cancel aborts.
Close the link after the single transaction. Higher-level application
messages must still implement session binding/receipt, capacity checks and
verified backup; TLS alone does not authorize any save mutation.

The 3DS PSA entropy hook seeds the upstream DRBG using libctru's documented
[PS_GenerateRandomBytes](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/ps.h)
and aborts on failure, with no clock or game RNG fallback. Desktop and
Android use TF-PSA-Crypto's platform entropy. CI builds and links a
non-networked probe for native 3DS and Android ABIs. No normal app
connection screen or additional service permissions are enabled yet.

Host test (synthetic data only, no save access):

    bash tools/fetch_mbedtls.sh /tmp/ow-mbedtls
    # Install Python Jinja2 and jsonschema for upstream generated code.
    cmake -S . -B build -DPWX_BUILD_DESKTOP=OFF -DPWX_BUILD_SECURE_TRANSPORT=ON -DPWX_MBEDTLS_SOURCE=/tmp/ow-mbedtls
    cmake --build build --target pwx_secure_tests
    ctest --test-dir build -R pwx_secure --output-on-failure

Real local TLS client/server tests check matching fresh exporters, required
confirmation on both devices, role mismatch, stale-code rejection, timeout,
cancel, and exact encrypted synthetic data in both directions. Actual Android
and 3DS connection menus/pairing code display and hardware entropy/network
testing remain future integration work.


## Physical connection pilot (stage four)

The optional Wi-Fi connection test uses the real discovery, direct IPv4,
TCP and manually authenticated TLS components. Its separate diagnostic
purpose (4) is incompatible with gameplay Send/Receive roles. It opens
no game save, transfers only a fixed synthetic probe, reply and receipt
acknowledgment, and must not be confused with sending a real Pokémon.
On success the sender has verified the response and the receiver has
verified acknowledgement; the controller closes all sockets. Cancelling
or leaving the test also closes the sockets.

- On 3DS, use a Wi-Fi-enabled test build, press X from the walker, then
  A to receive or Y to send. The receiver displays its actual IPv4:port.
  Sender uses Up/Down + A to pick a receiver, or X for manual IPv4 entry.
  Compare all six pairing code digits on both devices
  before pressing A. B returns to the walker, START exits the app.
- On Android, use a Wi-Fi-enabled test APK. Open Wi-Fi connection test
  from the app's menu/settings, choose Receive test or Send test, then
  select the receiver or enter its displayed address. Compare all six
  code digits and explicitly confirm on both devices. Back/cancel or
  leaving the test closes the connection.

Both directions can be tested. Connect both devices to the same Wi-Fi
subnet; automatic discovery is the default, but direct IPv4 still works
when broadcast packets are blocked. Client isolation or a firewall that
blocks unicast prevents both methods. Actual hardware testing remains
to be performed; desktop CMake tests simulate both directions through
real loopback and verify a separate diagnostic role, shared code, both
approvals, synthetic reply, manual/discovered endpoint, timeout and cancel.

The normal offline Android APK and 3DS session-only build remain possible.
The manual **Build signed Android release APK** workflow has an explicit
`wifi_test` opt-in that uses the existing signing key and packages the
Mbed TLS / TF-PSA-Crypto licenses; it does not publish a public release.
The diagnostic uses only the selected Wi-Fi address and no changed
network profiles. It does not enable gameplay transfers or the host save
handler yet.
