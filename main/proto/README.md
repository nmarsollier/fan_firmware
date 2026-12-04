# Fan serial protocol

The internal fan protocol is a positional CSV line protocol carried over USB
CDC-ACM — one message per LF-terminated line — replacing the earlier
length-prefixed JSON protocol. It is the same PROTO01 grammar as the mount,
with a fan-specific command catalog (8 commands) and identity
(`device_type=1` accessories, `device_id="fan"`).

The authoritative wire specification is
[`docs/PROTO01_SPECIFICATION.md`](../../docs/PROTO01_SPECIFICATION.md) (command
catalog, framing, parser, handshake, result codes, precision and line-size
budgets).  Do not duplicate it here; this file only points at it.
