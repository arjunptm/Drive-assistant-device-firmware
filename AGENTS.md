# Smart Keychain fork

Keep upstream README, license, notices and build instructions intact. This fork sits beside smart-keychain. Read ../smart-keychain/AGENTS.md and ../smart-keychain/HANDOFF.md first. Use ../smart-keychain/docs/knowledge/INDEX.md for relevant source revisions, build guidance and decisions. If the central checkout is unavailable, report that before repeating research.

Keep personal setup, paths, machine details, accessory identities, raw logs and private test results exclusively in the central ignored ../smart-keychain/.local/ directory. Keep credentials and signing keys in secret storage. Treat tracked files, issues, PRs, commits, fixtures, captures and CI output as public. Use synthetic test data. Inspect staged content before commit and publication. Never force-add private files. Report any exposure with affected commits and seek approval before history repair.

Use a focused branch and PR. Keep source changes independent across firmware projects. Preserve existing user changes. Merge only with explicit approval.

Build the separate S3 candidate from [keychain_os](keychain_os/README.md) with its own output directory and pins. Keep the C3 target available for baseline comparison. The central audit applies to the matching secure StopWatch and Android branches. Record hardware revision and all physical acceptance evidence privately.

Follow the central [native-first decisions](../smart-keychain/docs/native-first.md). Validate secure standalone native and companion together before integrating BLE into the shared-layout shell. Reuse the shell's demonstrated bounded C152 board readiness sequence. Preserve the shell build mode and its matching shared MiniNav image. Navigation is the first visual candidate on the standalone preview. Preserve the original preview and defer #41 gesture migration. See keychain_os/README.md for host tests, font generation, appearance storage and the separate tests/calibration sketch. Keep all synthetic sources outside the daily sketch.

Follow the current central transport decision and keychain_os/README.md. Keep peer and bond data private. Preserve encrypted access, explicit enrollment and Forget, bounded parsing and clearing on disconnect. Separate historical transport builds from the matching pair under review.

Keep sketch-wide NimBLE flags in keychain_os/build_opt.h so the host C sources and sketch use the same settings. Verify the effective options and linked pairing symbols after library or toolchain changes. See keychain_os/README.md for the distinction between Secure Connections negotiation and ATT access policy.

For Preview 04 read [the standalone artwork contract](keychain_os/README.md#preview-04-artwork). Exercise tests/artwork_test.cpp as well as both prior C++17 suites. Keep K4 optional on the existing authenticated service, IDs link-local, the surface and image cache in PSRAM, and all real wire transcripts and frames private. The nonlinear proximity track is independent of images. Preserve the daily and calibration separation.
