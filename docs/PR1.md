# PRISM Connect PR1

One direct foreground session carries one file. The host presents a private invitation with five pipe-separated fields in order — PR1, socket address, SHA-256 certificate fingerprint in hex, 48-character hex token and host direction S or R. Invitations are secrets. Clients pin the host certificate before sending the token as ASCII over TLS.

The host sends four random bytes. Both screens show the unsigned big-endian value modulo one million, padded to six digits. Compare before host approval. Approval sends ASCII Y. Disconnect or refusal ends the session.

The sender writes a big-endian unsigned 64-bit byte count, one byte of UTF-8 name length, the basename, exactly the declared payload and its 32-byte SHA-256 digest. Limit payloads to 16 GiB and names to 1–255 UTF-8 bytes. Reject leading dots, control characters and either path separator. The receiver verifies in private temporary storage and publishes without replacing an existing file before replying ASCII K. A lost acknowledgement leaves delivery uncertain.

PR1 has no stable device identity, resume, relay, background queue or sync semantics. New incompatible framing requires another version. Never transmit an absolute source path as a resource identifier.
