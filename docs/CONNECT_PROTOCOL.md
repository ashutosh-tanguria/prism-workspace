# PRISM Connect · daily-driver transport

## PR2 and local discovery

Desktop creates PR2 invitations. Both clients can join PR1 or PR2 and require an explicit version, matching direction, TLS 1.3 certificate pin, single-use token and host approval. The LAN listener also supports an already configured private VPN using IPv4 addresses in 100.64.0.0/10. The VPN owns authentication, NAT traversal and any relay configuration. There is no public relay service or persistent trust list built into PRISM.

While hosting, desktop broadcasts a service hint and 12 hexadecimal characters of its ephemeral public certificate fingerprint on UDP 48731. Pocket listens with Connect visible. The hint is untrusted. It never grants access, includes no token and does not replace the invitation or code comparison.

PR2 inserts a resume exchange after the PR1 name. Receiver sends the saved byte count as a big-endian u64. Sender reads that prefix and returns its SHA-256. Receiver sends byte 1 for a match, or resets its staging file and sends byte 0 to restart. The remaining payload is followed by SHA-256 over the entire source. Only validated files are published, without replacing existing names. Reconnect with a fresh invitation and the same original filename, length and destination. Partial files remain locally until resumed or removed. Newly generated ZIPs and handoffs have unique names and cannot resume an older generated payload.

## Payloads

- Files selection or a selected folder produces a ZIP. Hidden items are skipped. Desktop rejects symlinks and caps input at 500 MiB. Pocket caps input at 2 GiB. Both limit entries to 4096. Unpack explicitly after receipt.
- Clipboard sharing reads plain text only on request, with a 64 KiB limit. It arrives as a text file and never changes the receiver's clipboard automatically.
- For a reading handoff, open byte-identical documents on both devices. Send page and ink, receive the packet, then choose Continue in Connect with the matching document open. Each immutable JSON packet carries version 1, the document SHA-256, a one-based page and up to 8192 freehand points. Each row starts with a marker boolean followed by alternating x and y integers normalized to 0–10000. The newest matching packet restores position. Existing local ink takes precedence. Incoming retains the other copy. This does not reconcile deletions or non-freehand objects.
- The separate PRISM Sync utility uses an already authorized ADB device. It makes additive, hash-checked copies in Android Downloads/PRISM Sync, keyed by folder basename or Selected files. Choose distinct folder names. Same-path differences produce versioned sibling copies. Deletions never propagate. This workflow needs no network service.

## Legacy PR1 framing

Private IPv4 or loopback. Host binds one selected private interface or loopback. It creates an in-memory ephemeral P-256 key and self-signed certificate. A private out-of-band invitation encodes PR1|address:port|certificate-SHA256-hex|192-bit-token-hex|S-or-R (host sends or receives). Never post it publicly. Joiners check the exact DER certificate fingerprint before sending the 48 ASCII token bytes over TLS 1.3. No changes to system trust stores. Six attempts maximum, 120 seconds through approval. The listener closes on token acceptance. Both screens show the same random 32-bit big-endian challenge modulo one million. Host must compare in person and approve. This confirms the live session, not permanent device ownership.

After host sends ASCII Y, sender writes unsigned 64-bit big-endian length, unsigned byte UTF-8 name length, basename bytes, exact payload and 32-byte SHA-256 digest. Receiver checks length, path and digest, syncs a temporary file and publishes without replacement. K acknowledges publication. An interrupted acknowledgement leaves status uncertain. Inspect destination before retrying. Limit 16 GiB. TCP backpressure, one file per session. No LAN discovery, QUIC, relays, background delivery, trust list, browser guests, clipboard sync, workspace synchronization or resume. Private addressing cannot establish which physical network carries traffic. Avoid untrusted VPNs, forwarded ports and shared screens. If joining fails, check Wi-Fi client isolation, matching direction, IP, expiry and firewall. No firewall changes made.

A copied invitation is a bearer credential. Confirm both displays. Closing the host panel terminates the worker. Forced termination can leave a hidden partial or temporary QR until cleanup. No independent security audit.

Use a basename of 1–255 UTF-8 bytes. Reject leading dots, control characters and either path separator. An absolute path is never a resource identity. Incompatible framing requires a distinct version.

## Provider contract

The portable Rust Transport interface receives an explicit wire protocol, role and direction. Only an approved duplex stream reaches either transfer engine. The provider owns discovery, identity, trust, credentials, channel security and pairing UI. The engine owns file access, progress, validation and publication. Local destinations never enter the provider interface. The built-in LanTls provider remains the only runtime provider.

A future Nexus-ARK provider must explicitly support the requested protocol or reject the request. Never silently downgrade to PR1. Durable identity, revocation, resumable batches, workspace conflict handling and handoff require separately negotiated capabilities. A PR1 invitation grants no persistent trust or sync scope. PRISM has no ARK runtime dependency.

## Wireless library (PS3)

Launch PRISM Sync → Wireless. Choose a dedicated folder, approve its contents and leave the status window open. In Pocket → Connect scan the private code or paste it, then choose Trust desktop and sync. Use Files → Paired library to read the synced copies. Select phone folder adds a read-only Android document tree under Phone. Desktop changes are available in the paired library, without modifying the source provider. Sync runs on app launch, Sync now and a network-constrained Android job (15 minute minimum, subject to OS scheduling and battery policy). Mobile data may be used. Close the desktop window to stop serving. Choose Forget pairing on the desktop after stopping and Forget on Pocket to reset both ends. Local copies remain on disk.

Only pair with a trusted device. The first client presenting the five-minute private invitation binds its own random credential. Keep the QR and clipboard private. The Android client pins the desktop leaf certificate before sending any data. A UDP 39471 hint identifies a candidate after an address change. Only TLS authentication establishes identity. TCP 39471 must be reachable on the selected network. No automatic router configuration. One peer and one root per profile. The server only runs while the status window is open. Do not share the home directory, secrets, executable paths or a tree writable by untrusted local accounts.

For separate networks provision a private overlay with direct routes or a TCP forward. For example, use an SSH server you control with a restricted forwarding account, remote forwarding enabled and GatewayPorts clientspecified. Allow the chosen listener port through its firewall only for intended clients. On desktop run `ssh -NT -o ExitOnForwardFailure=yes -o ServerAliveInterval=30 -R 0.0.0.0:39472:127.0.0.1:39471 user@relay.example` after verifying the host key. Enter `relay.example:39472` at setup. Pocket tries the invitation host, rediscovery, then the forward. TLS stays end to end. The forward can observe traffic timing and volume. It cannot terminate the pinned session. No relay, DNS, firewall rules or credentials are bundled. No claim of public-network qualification.

Paths exclude hidden entries, symlinks and unsafe names. Maximum 8192 files, 24 path components, 2 GiB per file and 4 MiB control frames. SHA-256 is checked after resume. Deletions do not propagate. Divergent changes retain a Pocket-hash sibling and desktop replacements retain a private .prism-history backup. Close and reopen a synced PDF or PPTX to see position and ink. Positions use the previous common page, desktop wins concurrent movement. Freehand ink is a union of normalized strokes by page, so erasures may return. Desktop-only tools stay local. Document contents are hashed on each pass.
