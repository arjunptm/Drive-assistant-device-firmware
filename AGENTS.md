# Smart Keychain fork

Keep upstream README, license, notices and build instructions intact. This fork sits beside smart-keychain. Read ../smart-keychain/AGENTS.md and ../smart-keychain/HANDOFF.md first. Use ../smart-keychain/docs/knowledge/INDEX.md for relevant source revisions, build guidance and decisions. If the central checkout is unavailable, report that before repeating research.

Keep personal setup, paths, machine details, accessory identities, raw logs and private test results exclusively in the central ignored ../smart-keychain/.local/ directory. Keep credentials and signing keys in secret storage. Treat tracked files, issues, PRs, commits, fixtures, captures and CI output as public. Use synthetic test data. Inspect staged content before commit and publication. Never force-add private files. Report any exposure with affected commits and seek approval before history repair.

Use a focused branch and PR. Keep source changes independent across firmware projects. Preserve existing user changes. Merge only with explicit approval.

Build the separate S3 candidate from [keychain_os](keychain_os/README.md) with its own output directory and pins. Keep the C3 target available for baseline comparison. The central audit applies to the matching secure StopWatch and Android branches. Record hardware revision and all physical acceptance evidence privately.
