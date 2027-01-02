# Keychain OS StopWatch candidate

## E2C Media

[Central #71](https://github.com/arjunptm/smart-keychain/issues/71) integrates [K5](../PROTOCOL.md#k5-media) with the existing secure standalone. Production always uses composition C. Invalid timing removes the read-only inner ring and numbers while retaining the grouped title, credits and playback targets. The outer Navigation band remains independent. Disabled targets consume taps. Contacts and delayed B commands capture the original control generation. A single and double do nothing.

The link owns one validated pending or complete tile. The display loop copies a matching version under the existing mutex. Only the currently visible stationary frame may remain intact for partial repaint. A full panel transfer still follows a changed frame. The E2B section below records the older candidate. Comparison builds now enable A and B in addition to C. See AGENTS.md for current host tests. No HID or account path.

## E2B Media

[Central #67](https://github.com/arjunptm/smart-keychain/issues/67) uses AI-e2b over #11. Preview 05 remains installed. The E2B standalone app used provisional grouped layout A and accepts Preview 05 printable play/pause payloads. The legacy channel carries no per-action mask, album tile or time. It shows black, no progress, and keeps previous, toggle and next available when the player is present. Nothing dispatches Like. An inactive or disconnected view clears stale labels and consumes control taps.

- media.cpp shares the glyph atlas and single RGB565 surface. MEDIA_COMPARISON enables host B/C and numerical time. Do not include the separate media_art.cpp feasibility program in the sketch.
- media_state.h assigns tap rectangles only after shell recognition. Keep A hold, B, chords, top and bottom swipes unchanged. The Media switch is a lower background tap. A single and double remain inert. FeedbackGate is a future binding guard only.
- Instantiate Clock per link. Reset on disconnect, select an accepted epoch/session/item before accepting increasing timing revisions and reject old ownership outside the clock. Only expose validated Progress. Rebase at receipt, invalidate expired data and skip hidden or unchanged frames. Keep the back buffer clearing policy. redrawProgress requires an intact composition and cannot be used after the shell has moved, clipped or cleared it.
- Run all existing Preview 05 checks and the two host programs described in AGENTS.md with C++17 assertions enabled. Use the central comparison tool with the ten filtered synthetic input tiles. Standalone builds use the Preview 05 flags and standard sketch toolchain. Existing recovery, support regions and security policy remain unchanged.

The proposed extension needs independent negotiation. No wire-format change, HID dependency, Like dispatch or new gesture in E2B.

## Navigation Preview 05

Standalone successor to accepted D2 for [central #56](https://github.com/arjunptm/smart-keychain/issues/56). The About label still identifies the D2 shell. Identify the candidate by revision and verified app image. No hardware evaluation yet.

A fresh K4 numeric reading for a named ordinary turn can anchor the last confirmed arc if its image is available. The next guidance must carry explicit continuation permission, match the epoch, symbol, street and nonzero asset and follow without a revision gap. A miss, rejected composition, disconnect, clear or replacement disarms. Consecutive visibly identical revisions can reuse the same pixels.

See approach.h for the provisional five-second freshness limit, three-second stationary hold and two-second fade. Only the fraction survives, never the digits. The 13 px gradient, distance conversion and calibration stay fixed. Blend toward the inactive track in 50 ms increments using the same state in Navigation and all mirrors. A fresh number always wins. Unmarked input preserves D2 behavior. Matching evidence cannot exclude two identical consecutive turns.

Build tests/approach_test.cpp with keychain_os/shell.cpp and keychain_os/navigation.cpp as C++17 alongside the existing Navigation tests. Cover skipped revisions, rollover, stale and repeated posts, retreat, image and label changes, expiry and legacy peers. Keep the same off-screen compose and final snapshot check. No new buffers for artwork or frames.

## Stage D2 standalone

Offline successor to installed D1. See [interaction decisions](https://github.com/arjunptm/smart-keychain/issues/52) and [physical semantics](https://github.com/arjunptm/smart-keychain/issues/41). No deployment approval.

* On Home, Navigation, Music and ordinary Settings pages, swipe up from the bottom for applications or down from the top for Quick Settings. Swipe back to restore the live app. A low tap swaps Navigation and Music. The latter keeps its separate previous, play/pause and next targets.
* Settings snaps left/right through Display, Bluetooth, Date & Time, Controls and About. Use Set time and the two pairs of plus/minus controls, then Save or Cancel. Time is volatile and the phone synchronizes on secure connection. Bluetooth exposes Pair phone when unenrolled and Forget phone otherwise. A separate confirmation is required. The opening target spans rows 250–330. Both final actions start at row 340. Keep the fresh-contact guard and run the exhaustive target check in shell_test.cpp. Editors and confirmations consume system gestures. Use Back or Cancel first.
* Hold A for the launcher. A single/double are unassigned. B single/double/hold sends next/previous/play-pause through the existing link. Short A+B swaps Navigation and Music or returns to the last favorite. Hold both for Quick Settings. Release after two seconds to execute. Holding both for five seconds reserves the gesture without executing any action. One ice dot at two seconds and two amber dots at five give visual feedback. Red remains factory controlled.
* Quick Settings shows approximate battery, link state and manual brightness. Tap one of six segments or use minus and plus. Quick Settings and Display label the stored driver bytes 24, 64, 112, 160, 208 and 255 as Level 1 through Level 6 respectively. The preference remains a driver byte. The shortcut opens Display. Dismiss upward or leave idle for five seconds.
* Build tests/buttons_test.cpp as a standalone C++17 executable. Link tests/shell_test.cpp with shell.cpp and navigation.cpp, keeping assertions enabled. Run native_frames, navigation_test and artwork_test as below. The shell test now exercises horizontal overflow. Production registers only the four D1 destinations.

The board layer uses the existing pinned Arduino GFX CO5300 driver, bounded expander startup sequence and provisional touch register layout. Keep the historical M7 shell separate. The following D1 section documents the superseded inputs at firmware #7.

## Stage D1 shell

This is the standalone offline successor to Preview 04. The separate M7 switching screen is unchanged.

* Home shows local time in 24-hour format after phone sync or manual entry. Unknown time shows dashes. No date or charging status is supplied to the device renderer. The clock remains volatile. The read-only M5PM1 voltage sample at address 0x6e, register 0x22 uses the existing C152 factory-style linear estimate from 3300 to 4200 mV. A failed or implausible read shows a question mark. The estimate can vary with load. It is not a fuel gauge. Sample on startup and at most once per 20 seconds on idle Home.
* The four destinations in shell.h use a shared two-column layout. Music is the existing app. Home closes the drawer. Touch and visual geometry share the same offset. Press highlights the icon and label. Activate on release within the cell, with 12 px tap slop. A vertical drag follows the finger. Releasing 145 px from the resting position commits the swipe. Reversal, a failed read and interruptions cancel pending activation. Settling uses up to 180 ms of elapsed time. Extra rows scroll before downward dismissal. All parameters are provisional.
* Tap below y=315 in Navigation, Music or ordinary Settings to return. A keeps its page cycle and opens Navigation from the drawer. B retains its clock, playback and enrollment roles. The existing clock editor and Forget confirmation take priority. Do not infer the future global button scheme from this build.
* Reuse the one Navigation surface for shell and classic GFX text. The foreground Navigation renderer retains its own idle and warning states. Other pages mirror only current valid Navigation distance. No playback position is available. Wipe temporary data and recheck link-derived content before display. Failure to allocate the required surface leaves a visible startup fault. The optional artwork pool can still degrade independently to native symbols.

Build tests/shell_test.cpp with keychain_os/shell.cpp and keychain_os/navigation.cpp under C++17 with assertions enabled. Run the three prior host suites below. Compare the 23 synthetic Navigation outputs byte for byte with #6. Use tools/navigation_font.py with the same pinned Roboto Condensed input and an extra --clock argument for the D1 digit atlas. The existing invocation regenerates only the Navigation atlas.

## Build and host test

Use Arduino CLI 1.6.0, Espressif core 3.1.3, GFX Library for Arduino 1.5.5 and NimBLE-Arduino 2.3.7. The portable CLI and directory activation follow the central Windows build guide. In the firmware repository, run the following with a separate build directory.

```powershell
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,CDCOnBoot=cdc' --build-path '../smart-keychain/.local/arduino/build-keychain-os' keychain_os
```

To exercise the portable frame parser with a host C++17 compiler, build tests/native_frames.cpp and run it. It uses fictional data and verifies rejection of malformed frames and clearing of private fields. The original esp32-firmware sketch still has its separate C3 build recipe. This pass removes street and media strings from C3 serial logs. Keep the archived original C3 image as a size reference.

## Enrollment and link

In a controlled location, select Settings → Bluetooth → Pair phone → Start for a 60-second window and choose KeychainOS on Android. The watch uses bonded LE Secure Connections Just Works. This provides encryption without active MITM protection during initial pairing. Keep other potential pairing initiators away. The watch rejects legacy pairing, repeat pairing and connections outside enrollment from any identity except its remembered phone.

The watch hosts service 87d6c1cb with encrypted acknowledged writes on 87d6c1cd and playback notifications on 87d6c1cf. All three UUIDs end in -2194-4b28-9199-6c9d73298a20. Use ATT MTU of at least 196. A frame fits in one write of up to 193 bytes. The first accepted write is T followed by three big-endian bytes for seconds since midnight. On an encrypted bonded link with a 16-byte key, this saves the phone identity during enrollment or verifies it on reconnect. Android remembers the watch after the write succeeds.

N carries maneuver|distance|street and M carries state|title|artist. Nend|| and Mnone|| clear their respective fields. Disconnect clears both. Single-byte P, N and V notifications are restricted to the connected, subscribed owner. Subscription alone grants no access.

If initial setup is interrupted, check both ends for partial enrollment before trying again. The watch discards provisional bonds on disconnect. Older incompatible owner records block new enrollment. To reset deliberately, select Settings → Bluetooth → Forget phone and confirm Forget, forget the watch in the companion and remove the corresponding Android Bluetooth bond. See the central controlled M5 test card before any device work.

## Secure Connections build and validation

Keep both flags in build_opt.h. The ESP32 core passes this option file to the NimBLE host C compiler and the sketch C++ compiler. MYNEWT_VAL_BLE_SM_LEGACY=0 excludes legacy pairing. The library rejects a peer without Secure Connections in ble_sm_verify_auth_requirements. Verify the application ELF includes ble_sm_sc_io_action and excludes ble_sm_lgcy_* symbols. Use a fresh output directory when changing options.

Leave sm_sc_only off in this pinned library. In NimBLE-Arduino 2.3.7 that runtime switch also requires MITM authentication for secured ATT access, which prevents encrypted Just Works writes. Keep WRITE_ENC, the 16-byte key checks, persistent bonding, the physical window and owner validation. Recheck both the pairing and ATT paths on library upgrades.

D2 keeps link diagnostics internal. The former Settings page displayed only fixed stages from the current or last attempt. ENC is the encryption event status, K the observed key length, Sub a subscription observed and Clock a valid first clock write received. Stop names the first local application termination branch. A dash means none recorded. DC is the NimBLE disconnect reason. Minus one means unobserved. These values reset on a new connection or enrollment window. Record them before retrying. No payloads, peer identifiers or key material are shown.

## Navigation review candidate

For Smart Keychain #44, the standalone target renders from the accepted GATT snapshot. D2 moves brightness into Display and Quick Settings. The six provisional driver values are 24, 64 (fallback), 112, 160, 208 and 255. GFX 1.5.5 writes the byte directly to CO5300 command 0x51. Changes apply immediately and save after 1.5 seconds without another step in keychain-ui/light. A failed write leaves a RAM setting and an unsaved indication. Enrollment remains in keychain-peer.

Navigation uses one explicitly allocated 434,312-byte PSRAM surface. Drawing occurs outside the link lock, followed by a fresh snapshot check, synchronous mutable RGB565 transfer and scratch clear. This uses the same transfer path as Arduino_Canvas with explicit placement. At 40 MHz quad the payload alone takes at least 21.7 ms. Partial regions would complicate the perimeter and retreat. Measure actual latency, tearing, input response and heap on hardware. D1 extends this surface to the other pages.

Distance supports ft, mi, m and km. Ambiguous three-digit fractional groups on whole feet/meters are suppressed conservatively. Preview 04 uses one clockwise 13 px track from radius 220 to 233. With feet d, fill is zero from 2,000 ft out, (2000-d)/3000 down to 500 ft and 1-d/1000 thereafter. Missing distance is inactive. The fixed amber transition is at 75% (250 ft). No original distance, reliable route identity or exit geometry is inferred. End clears. Idle shows local time when available. The page waits after reconnection. No automatic focus, stale instructions or inferred arrival.

Build tests/navigation_test.cpp with keychain_os/navigation.cpp as C++17 with assertions on. Run from a private empty output directory, then run tools/contact_sheet.py there with Python and Pillow. The sheet masks the same RGB565 pixels to a desktop circle. It cannot verify the panel. The generated atlas uses 4-bit coverage from [Roboto Condensed](https://github.com/google/fonts/tree/main/ofl/robotocondensed), under [SIL OFL 1.1](../fonts/OFL.txt), separate from the firmware license. Regenerate using tools/navigation_font.py with the pinned variable TTF as argument and Pillow 11.3.

For an isolated stationary test only, copy tests/calibration/calibration.ino into a private calibration sketch directory with board.cpp, board.h, frame.h, appearance.h, navigation.cpp, navigation.h, type.h, nav_font.h and perimeter.h. Use the same standalone board options and a fresh build path. This separate sketch has no BLE or saved adjustments. Tap minus or plus, then Tap to start for one 25-second PRACTICE approach. Look for a stable 750 ft during a media change, retreat, a new maneuver and a missing distance. Never use it for guidance. Physical testing requires separate approval.

## Preview 04 artwork

This applies to the standalone encrypted StopWatch service only. The original C3 protocol remains separate. The watch sends K4 over subscribed controls after the authenticated clock if its optional PSRAM allocation succeeds. N remains valid, cancels pending artwork and never borrows an image. Older peers operate without artwork. The unchanged 193-byte limit includes each tag. Integer fields use network byte order.

* G carries revision u32, image ID u32 and at most 184 bytes of existing ASCII navigation data. Revision must increase within a link. Zero ID means no artwork. A clear or changed ID immediately invalidates the old display association. A distance change with the same ID keeps a partial transfer.
* For nonzero current images the watch returns H (hit) or R (request) with both numbers. Only a matching answer is actionable. Subsequent guidance can recover from lost feedback. There is no periodic retransmission.
* I carries image ID u32, total u16, offset u16 and 1–184 bytes. Require current ID, contiguous chunks and at most 4096 bytes. Offset zero starts a fresh copy. The first four packed bytes are CRC32 of the remaining bytes. Span length is one plus the low seven bits. A set high bit repeats the next byte, otherwise copy that many literals. Require exactly 135 × 135 alpha values before publishing. No image data goes to flash.

The receiver holds four decoded images and one partial transfer. The render task takes a private copy, scales white alpha to fit 166 px with transparent borders removed and checks the current snapshot again before presentation. An absent image leaves the current native token or neutral text. No default U-turn side. Disconnect resets the receiver. The optional receiver and UI copy use 95,281 bytes of S3 PSRAM beyond the existing surface.

Build tests/artwork_test.cpp alone as C++17 with assertions enabled. Run without arguments for synthetic checks or pass private wire transcripts from the central tools/controlled/preview04.py to compare every visible plane. Keep transcripts private. Repeat native_frames and navigation_test. Only physical checks can validate scheduling, panel bounds and actual heap headroom.
