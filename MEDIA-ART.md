# Media background study · C++17 host only

[Central #63](https://github.com/arjunptm/smart-keychain/issues/63) evaluates artwork separately from playback. Use Preview 05 #9 as the firmware base. No changes to the sketch, configuration, BLE, controls or partition layout. HID #10 remains independent.

Build tests/media_art.cpp alone in a private directory with a C++17 compiler, optimization and assertions. The little-endian desktop runner includes the actual Navigation atlas, face metrics, 466 px surface contract and edge::paint. Partial glyphs blend against the background. Controls, layout, white foreground, bilinear expansion, gain and ordered rounding are experimental. Do not infer touch handling, radio performance, device memory use or panel readability.

Each input line specifies one synthetic frame.

```text
tile.bin output.rgb 16 102 P 85 Sample title|Sample artist
- missing.rgb 16 102 S -1 Another title|Another artist
```

- Supply a square little-endian RGB565 tile of exactly 2 × side² bytes, side 1 through 64. Use a dash for missing. Use only local fixture filenames without spaces.
- Gain is a fraction of 256. Zero disables artwork. 102 keeps about 40% of source channel values. P shows pause during playback, S shows play during pause, I and D disable controls, B produces a background plate only. Use -1 for no perimeter or 0 through 100 for mirrored Navigation percentage. Label inputs use the current 85-byte ASCII limits.
- Each native output has 434,312 bytes. Reported host microseconds exclude file I/O. The renderer shares one frame and uses a small tile. Host file handling, string allocations and antialiasing are for evaluation. An embedded implementation must budget compositing time, recheck the selected item before presentation and preserve Navigation priority.

Use the central tools/media_art scripts to exercise all synthetic frames. The runner checks interpolation endpoints, invalid dimensions, clear and disconnected states, glyph containment and the shared edge. Also run the existing native_frames, navigation_test, shell_test, artwork_test, buttons_test and approach_test suites.
