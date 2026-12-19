"""Binary framing protocol shared between RotaRadio Bridge and ESP32-S3 firmware.

Frame layout (identical over USB Serial and Wi-Fi TCP):
    [ 0xAA ] [ 0x55 ] [ Type (1B) ] [ Length (2B LE) ] [ Payload (N bytes) ] [ CRC8 (1B) ]

CRC-8/MAXIM (poly 0x07, init 0x00) is computed over [Type, LenLo, LenHi, Payload...].
"""

from __future__ import annotations

import json
import struct
from dataclasses import dataclass
from typing import Any

SYNC_0 = 0xAA
SYNC_1 = 0x55
HEADER_LEN = 5  # sync0 + sync1 + type + len_u16_le
MAX_PAYLOAD_LEN = 2048

FRAME_TYPE_JSON = 0x01
FRAME_TYPE_SCOPE = 0x02


def crc8(data: bytes | bytearray | memoryview) -> int:
    """Compute CRC-8 (polynomial 0x07, init 0x00)."""
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ 0x07) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
    return crc


def encode_frame(frame_type: int, payload: bytes) -> bytes:
    """Wrap a payload in a framed packet with sync bytes and trailing CRC8."""
    if len(payload) > MAX_PAYLOAD_LEN:
        raise ValueError(f"Payload too large: {len(payload)} > {MAX_PAYLOAD_LEN}")
    body = struct.pack("<BH", frame_type & 0xFF, len(payload)) + payload
    return bytes((SYNC_0, SYNC_1)) + body + bytes((crc8(body),))


def encode_json_frame(obj: dict[str, Any]) -> bytes:
    """Encode a control/state dictionary as a FRAME_TYPE_JSON packet."""
    raw = json.dumps(obj, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    return encode_frame(FRAME_TYPE_JSON, raw)


def encode_scope_frame(bins: bytes, span_khz: int, flags: int = 0) -> bytes:
    """Encode a downsampled waterfall/spectrum line as a FRAME_TYPE_SCOPE packet.

    Payload layout: [flags (1B)][span_khz (2B LE)][bins (N bytes, 0..255)]
    """
    payload = struct.pack("<BH", flags & 0xFF, max(0, min(65535, span_khz))) + bins
    return encode_frame(FRAME_TYPE_SCOPE, payload)


def decode_scope_payload(payload: bytes) -> tuple[int, int, bytes]:
    """Decode a FRAME_TYPE_SCOPE payload into (flags, span_khz, bins)."""
    if len(payload) < 3:
        raise ValueError("Scope payload shorter than 3-byte header")
    flags, span_khz = struct.unpack("<BH", payload[:3])
    return flags, span_khz, payload[3:]


@dataclass(frozen=True)
class Frame:
    frame_type: int
    payload: bytes

    def as_json(self) -> dict[str, Any]:
        if self.frame_type != FRAME_TYPE_JSON:
            raise ValueError(f"Expected JSON frame, got type 0x{self.frame_type:02X}")
        return json.loads(self.payload.decode("utf-8"))


class FrameDecoder:
    """Streaming byte-by-byte / chunked frame decoder with resynchronization."""

    def __init__(self) -> None:
        self._buf = bytearray()
        self.crc_errors = 0

    def feed(self, data: bytes | bytearray) -> list[Frame]:
        """Feed incoming bytes and return all complete, CRC-valid frames."""
        self._buf.extend(data)
        frames: list[Frame] = []

        while True:
            # Find 0xAA 0x55 sync pair
            sync_idx = self._find_sync()
            if sync_idx < 0:
                # Keep trailing 0xAA in case 0x55 arrives in next chunk
                if self._buf and self._buf[-1] == SYNC_0:
                    del self._buf[:-1]
                else:
                    self._buf.clear()
                break

            if sync_idx > 0:
                del self._buf[:sync_idx]

            if len(self._buf) < HEADER_LEN:
                break

            frame_type = self._buf[2]
            payload_len = self._buf[3] | (self._buf[4] << 8)
            if payload_len > MAX_PAYLOAD_LEN:
                # False sync; advance past 0xAA and resync
                del self._buf[:1]
                continue

            total_len = HEADER_LEN + payload_len + 1
            if len(self._buf) < total_len:
                break

            body = bytes(self._buf[2 : HEADER_LEN + payload_len])
            expected_crc = self._buf[total_len - 1]
            if crc8(body) == expected_crc:
                payload = bytes(self._buf[HEADER_LEN : HEADER_LEN + payload_len])
                frames.append(Frame(frame_type=frame_type, payload=payload))
                del self._buf[:total_len]
            else:
                self.crc_errors += 1
                # Corrupt frame; discard only the first sync byte to resync
                del self._buf[:1]

        return frames

    def _find_sync(self) -> int:
        buf = self._buf
        limit = len(buf) - 1
        for i in range(limit):
            if buf[i] == SYNC_0 and buf[i + 1] == SYNC_1:
                return i
        return -1
