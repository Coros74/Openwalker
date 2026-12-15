# Foreground Wi-Fi test on native 3DS

This optional test exchanges **synthetic data only**. It cannot select,
open, read, or write any Pokémon game save. The ordinary walker resumes
when the test closes. This is not a walk transfer.

## Test with Android

1. Connect both devices to the same Wi-Fi. Open OpenWalker on both
   devices. On the 3DS press **X** for **Wi-Fi connection test**.
2. On one device choose **Receive test**, and on the other choose
   **Send test**. On the 3DS these are **A** and **Y** respectively.
3. Choose the available receiver. On a 3DS sender, use **Up/Down** and
   **A**. For a router that blocks discovery, press **X** on the 3DS
   sender and enter the receiver's displayed **IPv4:port**. Enter only
   the number, dots, and optional colon/port. The 3DS keyboard closes
   the discovery socket while it is open.
4. Compare all eight groups of the pairing code on both screens. Confirm
   only if they all match. Press **A** to confirm on 3DS. If the codes
   differ, press **B** to cancel. Both devices must confirm.
5. If the 3DS cannot send broadcast packets, it waits for discovery
   requests and replies by unicast. Use an updated sender build for
   this fallback: choose **Receive test** on 3DS and **Send test** on
   Android, then select the 3DS when it appears. This uses UDP 45874
   in addition to the original discovery on UDP 45872. If your router
   blocks both types of discovery packets, use direct IP.
6. Both sides should report the successful synthetic test. Test the
   other direction as well. On 3DS, **B** returns to the walker and
   **START** exits the application. Leaving the test, suspending the
   application, or sleeping the console closes the connection.

## Build

From the repository root, with the normal devkitPro and CIA toolchain
available:

```sh
bash tools/test_tls_cross.sh 3ds
make -C platforms/3ds WIFI_TEST=1 verify-packages
```

The Makefile uses the pinned, cross-compiled libraries in
`../../build-tls-3ds` (from `platforms/3ds`); use `TLS_BUILD` to specify a
different output directory. Normal builds omit this test when
`WIFI_TEST` is unset or zero. The diagnostic CIA adds only `soc:U` for
networking and `ps:ps` for the cryptographic entropy source, with their
native system-module dependencies. Network settings are never changed
by the app. Distribute the pinned Mbed TLS and TF-PSA-Crypto upstream
license notices alongside the network-enabled builds (Apache-2.0
option).
