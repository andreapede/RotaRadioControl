"""Tests for binary framing protocol (protocol.py)."""

import unittest

from rotaradio_bridge.protocol import (
    FRAME_TYPE_JSON,
    FRAME_TYPE_SCOPE,
    FrameDecoder,
    decode_scope_payload,
    encode_json_frame,
    encode_scope_frame,
)


class TestProtocol(unittest.TestCase):
    def test_json_roundtrip_chunked(self) -> None:
        msg = {"cmd": "vfo_delta", "steps": -3, "step_hz": 100}
        raw = encode_json_frame(msg)
        dec = FrameDecoder()

        frames = []
        for i in range(0, len(raw), 3):
            frames.extend(dec.feed(raw[i : i + 3]))

        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].frame_type, FRAME_TYPE_JSON)
        self.assertEqual(frames[0].as_json(), msg)
        self.assertEqual(dec.crc_errors, 0)

    def test_scope_roundtrip(self) -> None:
        bins = bytes(range(256)) + bytes(32)
        raw = encode_scope_frame(bins, span_khz=50, flags=1)
        dec = FrameDecoder()
        frames = dec.feed(raw)

        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].frame_type, FRAME_TYPE_SCOPE)
        flags, span_khz, out_bins = decode_scope_payload(frames[0].payload)
        self.assertEqual(flags, 1)
        self.assertEqual(span_khz, 50)
        self.assertEqual(out_bins, bins)

    def test_corrupt_frame_resync(self) -> None:
        good = encode_json_frame({"cmd": "ping"})
        bad = bytearray(encode_json_frame({"cmd": "ptt", "tx": 1}))
        bad[-1] ^= 0xFF  # Corrupt CRC

        dec = FrameDecoder()
        frames = dec.feed(b"\x00\xFF\xAA" + bytes(bad) + b"\x12\x34" + good)

        self.assertEqual(dec.crc_errors, 1)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].as_json(), {"cmd": "ping"})


if __name__ == "__main__":
    unittest.main()
