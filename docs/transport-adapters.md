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

## Android BLE implementation plan

Use a connectable foreground BLE GATT service. It is preferable to Android's
L2CAP-only socket API because the same service can later be implemented on
Windows, Linux and embedded walkers. Advertise an OpenWalker service UUID
and a bounded, purpose-specific discovery hint; scan only while the user is
choosing a receiver. Never send private save, trainer record or session
payload in advertising. A short user-readable device alias is not proof of
identity. Discovery is not pairing, and no permanent OS bond is required.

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
