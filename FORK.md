# scrcpy Automation Fork

This is an unofficial fork of scrcpy v4.1 maintained for AutoDelta and other
local Python automation clients. It keeps the upstream Android server protocol
and adds a small opt-in host-side bridge.

## Enable the bridge

Set `SCRCPY_AUTOMATION_PORT` to a non-zero TCP port. The scrcpy host connects
outbound to `127.0.0.1:<port>`; it does not listen on the port. When the
variable is absent, the bridge is disabled and scrcpy follows upstream behavior.

The bridge is intentionally local-only and has no authentication layer. The
fork does not change the Android server or add a CLI option.

## Protocol

The Python client sends one newline-terminated command at a time:

* `PING` returns `PONG`.
* `FRAME` returns `FRAME <width> <height>\n` followed immediately by exactly
  `width * height * 3` bytes in BGR24 order. The byte array can be reshaped as
  `(height, width, 3)`.
* `TOUCH <down|move|up> <x> <y>` returns `OK`. Coordinates are in the current
  decoded video frame coordinate system; the host clamps them to the frame
  bounds before sending the existing scrcpy touch control message.

Malformed or unsupported commands return `ERR invalid_command`.

## Releases and licensing

The rolling `latest` prerelease contains the host, matching scrcpy server, ADB,
platform runtime libraries, licenses, NOTICE, and `SHA256SUMS.txt`. It is
unsigned and built by the fork's GitHub Actions workflow.

This derivative remains under the Apache License, Version 2.0. See
[NOTICE](NOTICE) for the fork and redistribution notice.
