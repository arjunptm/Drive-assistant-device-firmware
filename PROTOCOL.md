# Drive Assistant — BLE Protocol

### StopWatch standalone · Navigation Preview 05

The optional K4 G text form `turn-left|~|Example Road` (likewise turn-right) reserves a single nonnumeric distance character for an eligible distance-free continuation. The 184-byte budget still applies. Send only after current notification and artwork checks. It carries no distance, timer, arrow or identity. No new capability, packet, persistence or acknowledgment. D2 treats the field as invalid and leaves the distance blank. Preview 05 requires an independently matching recent numeric anchor and current artwork. Unmarked empty distance, legacy N, any invalidation or unresolved identity retain immediate inactive behavior. No change to the upstream device protocol.

Connection between the Android app (BLE **central**) and the ESP32
(BLE **peripheral / GATT server**).

## Roles

| Device        | BLE role                  | Job                                              |
|---------------|---------------------------|--------------------------------------------------|
| ESP32         | Peripheral / GATT server  | Advertises the service, receives writes, displays |
| Android phone | Central / GATT client     | Scans, connects, writes navigation updates       |

The phone is the data source (Google Maps + GPS). The ESP32 only mirrors it.

## UUIDs

(modeled on the Nordic UART Service so they are recognizable in BLE scanner apps)

| Element                          | UUID                                   |
|----------------------------------|----------------------------------------|
| Service                          | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Navigation characteristic (Write)| `6e400002-b5a3-f393-e0a9-e50e24dcca9e` |
| Icon characteristic (Write)      | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` |
| Media characteristic (Write)     | `6e400004-b5a3-f393-e0a9-e50e24dcca9e` |
| Command characteristic (Notify)  | `6e400005-b5a3-f393-e0a9-e50e24dcca9e` |

- ESP32 advertising name: **`Drive Assistant`**
- The write characteristics have the **WRITE** (and WRITE_NR) property. The
  phone writes, the ESP32 receives.

## Navigation payload

One UTF-8 string per update, fields separated by `|`:

```
<maneuver>|<distance>|<street>
```

Examples:

```
turn-right|200 m|Hauptstraße
slight-left|1.2 km|B6
straight|450 m|
roundabout|80 m|Marktplatz
arrive|30 m|Ziel
```

### Field 1 — `maneuver` (maneuver token)

Fixed vocabulary that the ESP32 firmware maps to an arrow angle:

| Token          | Meaning              | Arrow angle (0° = straight up) |
|----------------|----------------------|--------------------------------|
| `straight`     | go straight          | 0°                             |
| `slight-right` | slight right         | +45°                           |
| `turn-right`   | turn right           | +90°                           |
| `sharp-right`  | sharp right          | +135°                          |
| `uturn`        | U-turn               | 180°                           |
| `sharp-left`   | sharp left           | −135°                          |
| `turn-left`    | turn left            | −90°                           |
| `slight-left`  | slight left          | −45°                           |
| `roundabout`   | roundabout           | circle symbol                  |
| `merge`        | merge                | +30°                           |
| `arrive`       | destination reached  | destination symbol             |
| `unknown`      | not recognized       | dot / "?"                      |

### Field 2 — `distance`

Pre-formatted text exactly as read from the Maps notification (e.g. `200 m`,
`1.2 km`). The ESP32 just displays it and does no conversion.

### Field 3 — `street`

Name of the next street / destination. May be empty. May be truncated on the
display if it doesn't fit the round area.

## Icon characteristic (maneuver image)

Google Maps provides the turn direction only as an **image** in the
notification, not as text. The app therefore sends this image to the ESP32 as
a mini bitmap, which the ESP32 upscales and displays — so the exact original
Maps symbol appears (including roundabout variants etc.).

Binary format (a single write, 203 bytes):

| Offset | Length | Content                                          |
|--------|--------|--------------------------------------------------|
| 0      | 1      | `'I'` (0x49, magic)                              |
| 1      | 1      | Width in pixels (40)                             |
| 2      | 1      | Height in pixels (40)                            |
| 3      | 200    | Pixel data: 1 bit/pixel, row-major from the top, MSB first |

- A set bit = foreground (arrow); the ESP32 draws it in its accent color.
- The app only sends the icon when it **changes** (hash comparison).
- If the ESP32 receives no icon (e.g. from an older app version), it falls
  back to the vector arrows derived from the `maneuver` token.
- On `clear` the ESP32 discards the last received icon.
- **Clearing the icon:** `'I', 0, 0` (3 bytes, width = height = 0) explicitly
  discards the stored icon → the display draws the vector fallback. The app
  sends this e.g. with the test packet so no stale Maps bitmap is shown.

## Media characteristic (music control)

The app observes the system's active media sessions (via notification access)
and mirrors the state to the display's music screen. One UTF-8 string per
update, deduplicated:

```
<state>|<title>|<artist>
```

- `state`: `play` (playing), `pause` (paused) or `none` (no playback;
  `title`/`artist` are then empty → the display shows "no playback").
- `title`/`artist` are ASCII-sanitized (like fields 2/3 of the navigation
  payload); `|` is replaced with `/` since it is the field separator.

## Command characteristic (buttons from the display)

The only ESP32 → phone channel: the ESP32 **notifies** 1 byte when a button
is tapped on the music screen. The app subscribes to notifications (CCCD)
after connecting and executes the command on the active media session:

| Byte  | Meaning                         |
|-------|---------------------------------|
| `'P'` | Toggle play/pause               |
| `'N'` | Next track (skipToNext)         |
| `'V'` | Previous track (skipToPrevious) |

## Notes

- MTU: after connecting, the phone requests a larger MTU (256) so longer
  street names fit into a single write.
- Update rate: ~1× per second during active navigation. The ESP32 only
  redraws when the content has changed.
- An empty string or the token `clear` means "no navigation active" → the
  ESP32 shows the wait screen.
- The token `end` (payload `end||`) means "navigation was ended": the app
  sends it when the Maps notification has been gone for 15 s straight
  (debounced — Maps constantly removes and re-posts it during active
  navigation). The ESP32 then shows a "navigation ended" screen (checkmark)
  for ~30 s and falls back to the wait screen. `end` only takes effect while
  a navigation is currently displayed — so re-sending the last payload after
  a reconnect cannot produce a stale end screen. Together with `end` the app
  sends `'I',0,0` (discard icon).
