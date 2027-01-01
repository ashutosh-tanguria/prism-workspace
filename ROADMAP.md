# Roadmap

## Available today

The [compatibility table](README.md#compatibility) describes the experimental Linux reader, basic PDF tools and local workspace. Windows offers a limited viewer preview. Pocket remains a local build.

## Proposed work

Track candidate work in [milestones](https://github.com/ashutosh-tanguria/prism-workspace/milestones). Dates and scope are open. Contributions to Windows accessibility and packaging, a Debian build and macOS platform planning are welcome.

1. Stabilize Pure on Wayland, HiDPI, touch and small windows. Add bounded continuous pages, spreads and region actions, and verify keyboard, stylus and assistive technology behavior.
2. Harden project recovery and history, reduce large-image serialization, add richer page editing and broader sheet capabilities. Verify optional Office engines before advertising interchange.
3. Extend interoperable PDF annotations and forms. Require separate engine and security review for true redaction and certificate signing.
4. Improve board grouping, link recovery, search navigation and indexing maintenance. Keep folder access opt-in.
5. Test PR1 on real devices. Validate existing resumable transfers across interrupted connections and add durable batch receipts. Require stable IDs, content digests, explicit peer authorization and preserved conflicting revisions. Evaluate cross-network transport separately.
6. Verify clean installs, upgrades, resource limits, Android notices, accessibility and publication credentials before distributing Pocket.
