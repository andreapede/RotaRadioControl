"""Tests for Icom IC-7300 CI-V codec (civ_codec.py)."""

import unittest

from rotaradio_bridge.civ_codec import (
    CivStreamParser,
    band_for_freq,
    cmd_set_freq,
    cmd_set_level,
    cmd_set_mode,
    cmd_set_ptt,
    cmd_set_scope_span_khz,
    decode_freq_bcd,
    decode_level_bcd,
    encode_freq_bcd,
    encode_level_bcd,
)


class TestCivCodec(unittest.TestCase):
    def test_freq_bcd_roundtrip(self) -> None:
        for hz in (1_840_000, 7_074_000, 14_074_000, 28_512_345, 50_313_000):
            bcd = encode_freq_bcd(hz)
            self.assertEqual(len(bcd), 5)
            self.assertEqual(decode_freq_bcd(bcd), hz)

        # Verify exact Icom LSB-first byte ordering for 14.074.000 Hz
        self.assertEqual(encode_freq_bcd(14_074_000), bytes((0x00, 0x40, 0x07, 0x14, 0x00)))

    def test_level_bcd_roundtrip(self) -> None:
        self.assertEqual(encode_level_bcd(0), b"\x00\x00")
        self.assertEqual(encode_level_bcd(128), b"\x01\x28")
        self.assertEqual(encode_level_bcd(255), b"\x02\x55")
        for val in (0, 1, 50, 120, 241, 255):
            self.assertEqual(decode_level_bcd(encode_level_bcd(val)), val)

    def test_stream_parser_multiple_frames(self) -> None:
        f1 = cmd_set_freq(14_074_000)
        f2 = cmd_set_ptt(True)
        f3 = cmd_set_level("AF", 50)
        stream = b"\xFE" + f1 + b"\x99\x00" + f2 + f3

        parser = CivStreamParser()
        out = []
        for i in range(0, len(stream), 4):
            out.extend(parser.feed(stream[i : i + 4]))

        self.assertEqual(len(out), 3)
        self.assertEqual(out[0].cmd, 0x05)
        self.assertEqual(decode_freq_bcd(out[0].data), 14_074_000)
        self.assertEqual(out[1].cmd, 0x1C)
        self.assertEqual(out[1].data, b"\x00\x01")
        self.assertEqual(out[2].cmd, 0x14)

    def test_mode_and_band_helpers(self) -> None:
        frames = cmd_set_mode("DATA")
        self.assertEqual(len(frames), 2)
        self.assertEqual(band_for_freq(14_074_000), "20m")
        self.assertEqual(band_for_freq(50_313_000), "6m")

    def test_set_scope_span_khz(self) -> None:
        # 50 kHz total span -> 25 kHz half-span -> 25000 Hz in 5-byte LSB-first BCD.
        out = CivStreamParser().feed(cmd_set_scope_span_khz(50))
        self.assertEqual(len(out), 1)
        self.assertEqual(out[0].cmd, 0x27)
        # data = subcommand 0x15, mode 0x00 (Center), then half-span in Hz (BCD)
        self.assertEqual(out[0].data[0], 0x15)
        self.assertEqual(out[0].data[1], 0x00)
        self.assertEqual(decode_freq_bcd(out[0].data[2:7]), 25_000)

    def test_set_scope_span_khz_matches_freq_bcd(self) -> None:
        # The half-span BCD must round-trip through the same encoder the radio uses.
        for total_khz in (10, 20, 50, 100, 200):
            half_hz = total_khz * 1000 // 2
            out = CivStreamParser().feed(cmd_set_scope_span_khz(total_khz))
            self.assertEqual(len(out), 1)
            self.assertEqual(out[0].cmd, 0x27)
            self.assertEqual(decode_freq_bcd(out[0].data[2:7]), half_hz)


if __name__ == "__main__":
    unittest.main()
