# PR1 • experimental one-file transfer

LAN IPv4 only. Host binds one selected private interface or loopback. It creates an in-memory ephemeral P-256 key and self-signed certificate. A private out-of-band invitation encodes PR1|address:port|certificate-SHA256-hex|192-bit-token-hex|S-or-R (host sends or receives). Never post it publicly. Joiners check the exact DER certificate fingerprint before sending the 48 ASCII token bytes over TLS 1.3. No changes to system trust stores. Six attempts maximum, 120 seconds through approval. The listener closes on token acceptance. Both screens show the same random 32-bit big-endian challenge modulo one million. Host must compare in person and approve. This confirms the live session, not permanent device ownership.

After host sends ASCII Y, sender writes unsigned 64-bit big-endian length, unsigned byte UTF-8 name length, basename bytes, exact payload and 32-byte SHA-256 digest. Receiver checks length, path and digest, syncs a temporary file and publishes without replacement. K acknowledges publication. An interrupted acknowledgement leaves status uncertain. Inspect destination before retrying. Limit 16 GiB. TCP backpressure, one file per session. No LAN discovery, QUIC, relays, background delivery, trust list, browser guests, clipboard sync, workspace synchronization or resume. Private addressing cannot establish which physical network carries traffic. Avoid untrusted VPNs, forwarded ports and shared screens. If joining fails, check Wi-Fi client isolation, matching direction, IP, expiry and firewall. No firewall changes made.

A copied invitation is a bearer credential. Confirm both displays. Closing the host panel terminates the worker. Forced termination can leave a hidden partial or temporary QR until cleanup. No independent security audit.

Use a basename of 1–255 UTF-8 bytes. Reject leading dots, control characters and either path separator. An absolute path is never a resource identity. Incompatible framing requires a distinct version.

## Provider contract

The portable Rust Transport interface receives an explicit wire protocol, role and direction. Only an approved duplex stream reaches the PR1 transfer engine. The provider owns discovery, identity, trust, credentials, channel security and pairing UI. The engine owns file access, progress, validation and publication. Local destinations never enter the provider interface. The built-in LanTls provider remains the only runtime provider.

A future Nexus-ARK provider must explicitly support SingleFileV1 or reject the request. Never silently downgrade to PR1. Durable identity, revocation, resumable batches, workspace conflict handling and handoff require separately negotiated capabilities. A PR1 invitation grants no persistent trust or sync scope. PRISM has no ARK runtime dependency.
