"""Icom IC-7300 Spectrum Scope (CI-V 0x27 0x00) reassembler and downsampler.

Handles both:
- Serial multi-division scope frames (div 1..11, ~50 bytes/division -> 475 bins)
- LAN / single-packet scope frames (div 1 of 1 -> 475 bins in one packet)

Downsamples the raw 0..160 amplitude bins to target_bins (default 288 px) using
peak-preserving max-pooling so narrow CW/FT8 signals remain crisp on the 480x480 display.
"""

from __future__ import annotations

import time
from dataclasses import dataclass

from .civ_codec import bcd_byte_to_int, decode_freq_bcd


@dataclass(frozen=True)
class ScopeLine:
    bins: bytes       # Length == target_bins, values scaled 0..255
    span_khz: int     # Total displayed span in kHz (e.g., 50 for +/-25 kHz)
    flags: int        # Bit 0: fixed mode (1) vs center mode (0); Bit 1: out-of-range
    raw_count: int    # Original number of bins before downsampling


class ScopeProcessor:
    """Reassembles CI-V 0x27 0x00 frames and emits throttled downsampled ScopeLines."""

    def __init__(self, target_bins: int = 288, max_fps: int = 15) -> None:
        self.target_bins = target_bins
        self._min_interval = 1.0 / max(1, max_fps)
        self._last_emit = 0.0

        self._accum = bytearray()
        self._expected_div = 1
        self._div_max = 1
        self._span_khz = 50
        self._flags = 0

    def feed_civ_27(self, data: bytes, now: float | None = None) -> ScopeLine | None:
        """Feed the data bytes of a CI-V command 0x27 frame.

        Returns a complete ScopeLine when the final division arrives (and FPS limit allows),
        otherwise returns None.
        """
        # Must be subcommand 0x00 (waveform data) with at least [0x00, scope_id, div, div_max]
        if len(data) < 4 or data[0] != 0x00:
            return None

        # data[1] is scope id (0x00 = main)
        div = bcd_byte_to_int(data[2])
        div_max = bcd_byte_to_int(data[3])

        if div < 1 or div_max < 1 or div > div_max:
            self._reset()
            return None

        if div == 1:
            self._accum.clear()
            self._div_max = div_max
            self._expected_div = 1

            # Division 1 carries metadata before waveform bytes:
            # [4]: mode (0=center, 1=fixed)
            # [5..9]: center/lower freq (5B BCD)
            # [10..14]: span/upper freq (5B BCD)
            # [15]: out-of-range flag (0=ok, 1=oor)
            # [16..]: optional waveform bytes (present in LAN single-packet or some serial builds)
            if len(data) < 16:
                self._reset()
                return None

            scope_mode = data[4] & 0x01
            try:
                f1 = decode_freq_bcd(data[5:10])
                f2 = decode_freq_bcd(data[10:15])
                if scope_mode == 0:
                    # Center mode: f2 is half-span (Hz) on IC-7300 -> total span = 2 * f2
                    span_hz = f2 * 2 if f2 > 0 else 50_000
                else:
                    # Fixed mode: f1 = lower edge, f2 = upper edge
                    span_hz = abs(f2 - f1) if f2 > f1 else 50_000
                self._span_khz = max(1, round(span_hz / 1000))
            except ValueError:
                self._span_khz = 50

            oor = 1 if data[15] != 0 else 0
            self._flags = scope_mode | (oor << 1)

            if len(data) > 16:
                self._accum.extend(data[16:])
        else:
            if div != self._expected_div or div_max != self._div_max:
                self._reset()
                return None
            # Divisions 2..div_max carry raw waveform bytes starting at data[4]
            self._accum.extend(data[4:])

        self._expected_div = div + 1

        if div == div_max:
            raw = bytes(self._accum)
            self._reset()
            if not raw:
                return None

            ts = time.monotonic() if now is None else now
            if self._last_emit > 0.0 and (ts - self._last_emit) < self._min_interval:
                return None
            self._last_emit = ts

            return ScopeLine(
                bins=downsample_peak_scale(raw, self.target_bins),
                span_khz=self._span_khz,
                flags=self._flags,
                raw_count=len(raw),
            )

        return None

    def _reset(self) -> None:
        self._accum.clear()
        self._expected_div = 1
        self._div_max = 1


def downsample_peak_scale(raw_bins: bytes, target_bins: int, max_input: int = 160) -> bytes:
    """Peak-preserving downsampling from raw_bins (0..max_input) to target_bins (0..255)."""
    n = len(raw_bins)
    if n == 0 or target_bins <= 0:
        return b""

    out = bytearray(target_bins)
    scale = 255.0 / max(1, max_input)

    for i in range(target_bins):
        start = (i * n) // target_bins
        end = ((i + 1) * n) // target_bins
        if end <= start:
            end = min(n, start + 1)
        peak = max(raw_bins[start:end])
        v = int(peak * scale)
        out[i] = 255 if v > 255 else v

    return bytes(out)
