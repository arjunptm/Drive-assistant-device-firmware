# Keychain OS StopWatch candidate

This Arduino target uses the StopWatch ESP32-S3, CO5300 display and two buttons. It has Home, Directions, Music and Settings pages. A advances through pages. The lower touch area also advances a page. On Home, B opens the local clock editor. Tap A for hours and B for minutes, then hold B to save. The phone also sends its local time when the secure link connects. Time is volatile.

The board layer uses the pinned Arduino GFX CO5300 driver and the expander and pin assignments from the existing Espressif StopWatch BSP. It reads the CST816-family touch register layout provisionally. Check both C152 hardware revisions against the manufacturer recovery release and validate each delivered unit's touch hardware. Buttons cover page navigation, clock entry, pairing, forgetting and play/pause. Touch adds previous/next on the music page. Directions use textual maneuver, distance and street fields. The device's dedicated power switch remains under factory hardware control.

The secure standalone validation candidate reuses the early M7 shell's tested 100 kHz I²C, bounded expander readiness and button pull-up setup, and draws home before starting the BLE stack. The standalone BLE variant still requires physical validation. The historical shell remains available with its separate build flag and shared layout. Use the standalone candidate and matching secure companion for initial M5; the owner-approved native gesture mapping is a subsequent implementation stage.

## Build and host test

Use Arduino CLI 1.6.0, Espressif core 3.1.3, GFX Library for Arduino 1.5.5 and NimBLE-Arduino 2.3.7. The portable CLI and directory activation follow the central Windows build guide. In the firmware repository, run the following with a separate build directory.

```powershell
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,CDCOnBoot=cdc' --build-path '../smart-keychain/.local/arduino/build-keychain-os' keychain_os
```

To exercise the portable frame parser with a host C++17 compiler, build tests/native_frames.cpp and run it. It uses fictional data and verifies rejection of malformed frames and clearing of private fields. The original esp32-firmware sketch still has its separate C3 build recipe. This pass removes street and media strings from C3 serial logs. Keep the archived original C3 image as a size reference.

## Enrollment and link

Open Settings and press B to open a 60-second enrollment window. Select KeychainOS through Android's device chooser. Check the six digits on the watch against Android's pairing dialog. Press B for a match or A to reject. After physical confirmation the watch requires an encrypted, MITM-authenticated, bonded Secure Connections link with a 128-bit key. Only the enrolled identity may reconnect. It refuses repeat pairing. On the watch, hold B on Settings and confirm Forget to remove the stored phone. Also forget the display in the app and Android Bluetooth Settings before enrolling afresh.

The companion requires Android 10 or later and Companion Device Manager. It uses Android's secure LE L2CAP socket and the Bluetooth stack's own keys. The advertised service UUID is for discovery. The matching peer and secure socket gate data traffic. This protocol uses the StopWatch candidate and companion together. The original C3 GATT protocol remains available with its original companion.

On each link attempt the app reads the SPSM as a little-endian uint16 from the read-only GATT characteristic 87d6c1cc-2194-4b28-9199-6c9d73298a20 under the advertised service 87d6c1cb-2194-4b28-9199-6c9d73298a20. It disconnects and closes GATT before opening the authenticated socket. The watch currently publishes 0x0081. The characteristic carries only the channel number.

The LE channel has a 256-byte local MTU. Each phone update is one SDU with a one-byte type and up to 192 display-ASCII bytes. The session starts with T followed by three big-endian bytes for local seconds since midnight. The watch persists a newly approved owner only after validating that frame on the authenticated CoC, then replies with one R byte. Android persists the peer only after that reply. N carries maneuver|distance|street and M carries state|title|artist. Nend|| and Mnone|| clear their fields. Watch commands are single-byte P, N or V after readiness. The display clears navigation and media when the channel drops. No maneuver bitmap or history is stored.

Before use with personal data, exercise positive enrollment, cancellation, mismatch, timeout, rejection of an unenrolled phone, bond reuse after both sides restart, address resolution, permission revocation, forget/re-pair and the largest permitted frames on real hardware. Confirm the compiled board settings, color, orientation, both inputs and the factory recovery path on the delivered unit.

Interrupted discovery, pairing or CoC startup before the valid time frame leaves no saved owner on the watch. The watch discards any provisional bond on disconnect, and the app removes failed enrollment associations. A disconnect after the owner write and before Android records the ready reply can leave a one-sided enrollment. Use the watch and app Forget actions and remove the bond in Android Bluetooth settings before attempting enrollment again.
