"""Tests for IC-7300 CI-V 0x27 0x00 scope reassembler and downsampler."""

import unittest

from rotaradio_bridge.civ_codec import encode_freq_bcd
from rotaradio_bridge.scope_processor import ScopeProcessor, downsample_peak_scale


class TestScopeProcessor(unittest.TestCase):
    def test_peak_preserving_downsample(self) -> None:
        raw = bytearray(475)
        raw[200] = 160  # Narrow single-bin peak
        out = downsample_peak_scale(bytes(raw), target_bins=288, max_input=160)
        self.assertEqual(len(out), 288)
        self.assertEqual(max(out), 255)

    def test_lan_single_packet_scope(self) -> None:
        proc = ScopeProcessor(target_bins=288, max_fps=30)
        # sub=0x00, scope_id=0x00, div=0x01, div_max=0x01, mode=0 (center),
        # center=14.074MHz, half_span=25kHz, oor=0, + 475 waveform bytes
        header = (
            bytes((0x00, 0x00, 0x01, 0x01, 0x00))
            + encode_freq_bcd(14_074_000)
            + encode_freq_bcd(25_000)
            + bytes((0x00,))
        )
        bins = bytes((i % 161) for i in range(475))
        line = proc.feed_civ_27(header + bins, now=1.0)

        self.assertIsNotNone(line)
        assert line is not None
        self.assertEqual(line.raw_count, 475)
        self.assertEqual(len(line.bins), 288)
        self.assertEqual(line.span_khz, 50)
        self.assertEqual(line.flags, 0)

    def test_serial_11_division_reassembly_and_fps_throttle(self) -> None:
        proc = ScopeProcessor(target_bins=288, max_fps=10)

        def send_full_sweep(ts: float):
            # Div 1: metadata only (typical IC-7300 serial 11-segment mode)
            div1 = (
                bytes((0x00, 0x00, 0x01, 0x11, 0x00))
                + encode_freq_bcd(7_074_000)
                + encode_freq_bcd(50_000)
                + bytes((0x00,))
            )
            self.assertIsNone(proc.feed_civ_27(div1, now=ts))
            # Divs 2..11: 9 x 50 bytes + 1 x 25 bytes = 475 bytes
            res = None
            for d in range(2, 12):
                bcd_d = ((d // 10) << 4) | (d % 10)
                chunk_len = 25 if d == 11 else 50
                pkt = bytes((0x00, 0x00, bcd_d, 0x11)) + bytes([80] * chunk_len)
                res = proc.feed_civ_27(pkt, now=ts)
            return res

        line1 = send_full_sweep(1.00)
        self.assertIsNotNone(line1)
        assert line1 is not None
        self.assertEqual(line1.raw_count, 475)
        self.assertEqual(line1.span_khz, 100)

        # Too soon (20ms later with max_fps=10 -> 100ms min interval) -> throttled
        self.assertIsNone(send_full_sweep(1.02))

        # After 120ms -> emitted
        self.assertIsNotNone(send_full_sweep(1.12))


if __name__ == "__main__":
    unittest.main()
