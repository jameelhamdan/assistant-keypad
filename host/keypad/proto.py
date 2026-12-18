"""Keypad wire protocol v5 (see proto/PROTOCOL.md).

Host -> device messages are plain dicts built by the helpers below;
device -> host messages are validated by decode().
"""

from __future__ import annotations

import json
from enum import StrEnum
from typing import Any

VERSION = 5
TCP_PORT = 7470
MDNS_SERVICE = "_ckeypad._tcp.local."
USB_VENDOR_ID = 0x303A  # Espressif native USB

MAX_HOST_MSG = 16000  # the keypad takes 16 KB (whole Claude messages)
MAX_DEVICE_MSG = 1024
class Refusal(StrEnum):
    """no.code: why a keypad refused a Wi-Fi connection (no.why is the same in words)."""

    BAD_HELLO = "bad_hello"  # not our protocol version
    NOT_PAIRED = "not_paired"
    OTHER_HOST = "other_host"  # paired, but not with this computer
    BUSY = "busy"  # another computer holds the keypad (no.host names it)
    BAD_NONCE = "bad_nonce"


DEVICE_TYPES = {"hello", "pong", "session", "focus", "seen", "act", "answer", "provisioned", "ota"}


# Text buffers on the keypad (firmware/src/model.h), in bytes without the NUL.
# Text is fitted to these so it is never cut inside a UTF-8 character there.
SESSION_PROJECT, SESSION_NAME, SESSION_TITLE, SESSION_DETAIL, SESSION_MODE = 39, 39, 63, 239, 23
LOG_TEXT, LOG_USER_TEXT, LOG_CLAUDE_TEXT = 203, 2000, 8000  # per transcript entry, by kind
LOG_POOL = 12000  # all transcript text together (the keypad's buffer is 12288 bytes)
TOAST_TEXT, DEVICE_NAME, HOST_NAME = 127, 24, 31


def fit(s: str, nbytes: int) -> str:
    """s shortened to at most nbytes of UTF-8, whole characters only, with an
    ellipsis marking a cut."""
    if len(s.encode()) <= nbytes:
        return s
    b = s.encode()[: max(0, nbytes - 3)]  # room for "…" (3 bytes)
    return b.decode(errors="ignore") + "…"


class InvalidMessage(ValueError):
    pass


def encode(msg: dict[str, Any]) -> bytes:
    """Marshals a host message and enforces the size limit."""
    b = json.dumps(msg, ensure_ascii=False, separators=(",", ":")).encode()
    if len(b) > MAX_HOST_MSG:
        raise InvalidMessage(f"message too large ({len(b)} bytes)")
    return b


def decode(b: bytes) -> dict[str, Any]:
    """Parses and validates a device message."""
    if not b or len(b) > MAX_DEVICE_MSG:
        raise InvalidMessage("bad size")
    try:
        m = json.loads(b)
    except (ValueError, UnicodeDecodeError) as e:
        raise InvalidMessage("not JSON") from e
    if not isinstance(m, dict) or m.get("t") not in DEVICE_TYPES:
        raise InvalidMessage("unknown type")
    if len(str(m.get("sid", ""))) > 64 or len(str(m.get("a", ""))) > 24:
        raise InvalidMessage("field out of range")
    return m
