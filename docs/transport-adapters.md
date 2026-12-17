# Transport adapters

OpenWalker sends exactly the same authenticated, versioned departure and
return messages regardless of radio. The core gameplay and HGSS journal
must not know which transport was chosen. The discovery layer is untrusted;
TLS 1.3, the committed six-digit comparison and both participants' explicit
approval bind the role and purpose before an exchange can inspect or modify
a save.

`ByteStream` is the narrow transport seam: ordered, reliable, nonblocking
full-duplex bytes. `LanTcp` implements it. `ConnectionPilot::startConnected`
takes ownership of a connected non-IP stream and runs the existing TLS and
confirmation state machine, without opening an IP listener or discovery
socket. Closing the pilot also closes the supplied adapter. The fragmented
in-memory test exercises this path, including a purpose mismatch, without
requiring Bluetooth hardware.

## Android BLE implementation

The implementation uses a connectable foreground BLE GATT service. It is preferable to Android's
L2CAP-only socket API because the same service can later be implemented on
Windows, Linux and embedded walkers. Advertise an OpenWalker service UUID
and a bounded, purpose-specific discovery hint; scan only while the user is
choosing a receiver. Never send private save, trainer record or session
payload in advertising. A random two-byte display suffix distinguishes anonymous receivers without exposing a trainer or device name. It is not proof of identity. Discovery is not pairing, and no permanent OS bond is required.

Use write-with-response for sender-to-receiver bytes and confirmed
indications (CCCD enabled) for receiver-to-sender bytes. Only one operation
per direction in flight. Honor negotiated ATT MTU (default payload 20 bytes),
copy callback arrays, reject prepared writes/offset errors and unexpected
peers, bound RX/TX buffers (RX must accommodate at least a full TLS record,
prefer 256 KiB to accommodate the maximum session and TLS overhead) and close on overflow, disconnect or operation
failure. Report progress to TLS only for the actual consumed bytes; account
for asynchronous callbacks and avoid sending the same bytes twice when TLS
retries a nonblocking write. Verify both the small-MTU and negotiated-MTU
paths; 128 KiB session frames must fit the transfer deadline or fail safely.

On supported Android devices request Nearby Devices permissions only when
Bluetooth is selected; older Android versions may need a location permission
for scanning. No background advertising, Bluetooth-enable automation, device
pairing request or automatic reconnect. Explicit cancellation and Activity
pause close the adapter; durable handoff receipts remain available to retry
via either transport. Keep Wi-Fi discovery/direct IPv4 and existing journals
unchanged. Reuse existing departure and return screens, with a clear transport
choice and the same six-digit comparison and final save confirmation.

References: Android SDK BluetoothLeAdvertiser, BluetoothGatt,
BluetoothGattCallback, and BluetoothGattServer API documentation. Use the
API 33 byte-array overloads where available, with compatible implementations
on older supported Android versions. Physical phone-to-phone validation is
required; Linux host tests cannot validate actual Bluetooth controller timing.

The Android transfer screen chooses Wi-Fi or Bluetooth before opening either
radio. Both native game host and walker reuse their existing journals; a
retry may use either bearer. The GATT service UUID embeds purpose 1 (stroll
departure), 2 (return), with space for 3 (trainer exchange) and 4 (diagnostic).
All callbacks are processed on the transfer HandlerThread; the server copies
request values before posting. The JNI adapter retains the Java bearer on that
thread, reports acknowledgement progress, and closes it with the pilot.
No device-wide pairing is initiated. Android permissions are requested for the
chosen role only, in the opt-in wireless build. The default offline APK includes
no Bluetooth or Internet permissions.

The host smoke suite exercises the actual Android game-host JNI and walker flow
over both localhost TCP and a fragmented mock byte stream through the JNI
bridge. The pure Java `BlePipeSmoke` checks acknowledgement retry, MTU,
backpressure, bounded RX, disconnection and final buffered-byte draining.
Actual GATT callbacks and two-phone performance require physical validation.

## Nintendo 3DS local wireless (UDS)

The native wireless screen offers Wi-Fi or Local wireless (3DS). UDS
uses a two-device ad-hoc network instead of infrastructure Wi-Fi. It
opens only while the user is on the transfer screen. Its public service
ID, purpose-specific beacon and fresh random 16-byte session token let a
sender select the matching receiver. The token is also the local network
passphrase, but it is public, not an authentication secret. The same
TLS 1.3 six-digit comparison authenticates the chosen peer and purpose.
No additional game protocol or save data is exposed in discovery. No
system Wi-Fi profiles are edited or registered.

The libctru UDS service exposes bounded datagrams, not a reliable byte
stream. `ReliableDatagramStream` carries up to 1024 bytes in each frame,
using direction-local sequence numbers, stop-and-wait acknowledgements,
80 ms retries, a 10-second outstanding write limit, and a 256 KiB RX
bound. It handles lost, delayed and duplicate packets; acknowledgements
are repeated before releasing received data to TLS to reduce final-frame
disconnect loss. The existing durable handoff journal remains necessary
for a lost final receipt. The adapter polls during pairing, including
human confirmation, and preserves exactly the same messages across
Wi-Fi and UDS. Wrong peer, wrong purpose, or unrecoverable timeout never
authorizes a save change.

libctru `udsInit` enters the local-communication exclusive state; SOC and
UDS are therefore never opened together by OpenWalker. UDS requires
`ndm:u` and `nwm::UDS` in the wireless-enabled CIA, with matching native
system module dependencies. Normal offline builds retain the old narrow
permission set. See the devkitPro [UDS API](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/uds.h)
and [sample](https://github.com/devkitPro/3ds-examples/blob/master/network/uds/source/uds.c).

A simulated radio test sends 128 KiB through loss, duplication and busy
sends; it also checks wrong-session rejection, timeouts, changed retry
detection and the actual shared TLS diagnostic without saves. An encrypted 70 KiB synthetic departure and authenticated return also run over the lossy radio with one commit each. Real
hardware must still verify discovery, both directions, and the save-safe
handoff using a disposable numbered copy. Wireless must be enabled, but
an access point or saved Wi-Fi profile is not required.
