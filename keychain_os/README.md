# Keychain OS StopWatch candidate

This Arduino target uses the StopWatch ESP32-S3, CO5300 display and two buttons. It has Home, Directions, Music and Settings pages. A advances through pages. The lower touch area also advances a page. On Home, B opens the local clock editor. Tap A for hours and B for minutes, then hold B to save. The phone also sends its local time when the secure link connects. Time is volatile.

The board layer uses the pinned Arduino GFX CO5300 driver and the expander and pin assignments from the existing Espressif StopWatch BSP. It reads the CST816-family touch register layout provisionally. Check both C152 hardware revisions against the manufacturer recovery release and validate each delivered unit's touch hardware. Buttons cover page navigation, clock entry, pairing, forgetting and play/pause. Touch adds previous/next on the music page. Directions use textual maneuver, distance and street fields. The device's dedicated power switch remains under factory hardware control.

## Build and host test

Use Arduino CLI 1.6.0, Espressif core 3.1.3, GFX Library for Arduino 1.5.5 and NimBLE-Arduino 2.3.7. The portable CLI and directory activation follow the central Windows build guide. In the firmware repository, run the following with a separate build directory.

```powershell
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,CDCOnBoot=cdc' --build-path '../smart-keychain/.local/arduino/build-keychain-os' keychain_os
```

To exercise the portable frame parser with a host C++17 compiler, build tests/native_frames.cpp and run it. It uses fictional data and verifies rejection of malformed frames and clearing of private fields. The original esp32-firmware sketch still has its separate C3 build recipe. This pass removes street and media strings from C3 serial logs. Keep the archived original C3 image as a size reference.

## Enrollment and link

Open Settings and press B to open a 60-second enrollment window. Select KeychainOS through Android's device chooser. Check the six digits on the watch against Android's pairing dialog. Press B for a match or A to reject. After enrollment the watch accepts its stored peer identity and requires an encrypted, MITM-authenticated, bonded Secure Connections link with a 128-bit key. It refuses repeat pairing. On the watch, hold B on Settings and confirm Forget to remove the stored phone. Also forget the display in the app and Android Bluetooth Settings before enrolling afresh.

The companion requires Android 10 or later and Companion Device Manager. It uses Android's secure LE L2CAP socket and the Bluetooth stack's own keys. The advertised service UUID is for discovery. The matching peer and secure socket gate data traffic. This protocol uses the StopWatch candidate and companion together. The original C3 GATT protocol remains available with its original companion.

The LE channel uses PSM 0x0081 and a 256-byte local MTU. Each phone update is one SDU, with a one-byte type and up to 192 bytes of display ASCII payload. N carries maneuver|distance|street, M carries state|title|artist and T carries three big-endian bytes for local seconds since midnight. Nend|| and Mnone|| clear their fields. Watch commands are single-byte P, N or V. The display clears navigation and media when the channel drops. No maneuver bitmap or history is stored.

Before use with personal data, exercise positive enrollment, cancellation, mismatch, timeout, rejection of an unenrolled phone, bond reuse after both sides restart, address resolution, permission revocation, forget/re-pair and the largest permitted frames on real hardware. Confirm the compiled board settings, color, orientation, both inputs and the factory recovery path on the delivered unit.

The paired companion uses secure LE CoC. The first draft hard-codes a dynamic SPSM. Bluetooth Core requires clients to obtain that value from GATT on each reconnection. This remains an open transport decision in the central Android audit. Keep the firmware draft paired with its matching Android draft and retain the existing S3 build as review evidence.
