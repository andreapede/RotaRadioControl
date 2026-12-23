"""Icom IC-7300 CI-V frame encoder, decoder, and streaming extractor.

CI-V frame format:
    FE FE <to_addr> <from_addr> <cmd> [data...] FD
"""

from __future__ import annotations

from dataclasses import dataclass

CIV_PREAMBLE = 0xFE
CIV_EOM = 0xFD
CIV_OK = 0xFB
CIV_NG = 0xFA

IC7300_DEFAULT_ADDR = 0x94
CONTROLLER_DEFAULT_ADDR = 0xE0

# CI-V Mode byte <-> human-readable mode name
CIV_MODE_TO_NAME: dict[int, str] = {
    0x00: "LSB",
    0x01: "USB",
    0x02: "AM",
    0x03: "CW",
    0x04: "RTTY",
    0x05: "FM",
    0x07: "CW-R",
    0x08: "RTTY-R",
}
NAME_TO_CIV_MODE: dict[str, int] = {v: k for k, v in CIV_MODE_TO_NAME.items()}

# Level subcommands under 0x14
LEVEL_SUBCMD: dict[str, int] = {
    "AF": 0x01,
    "RF": 0x02,
    "SQL": 0x03,
    "PWR": 0x0A,
}
SUBCMD_TO_LEVEL: dict[int, str] = {v: k for k, v in LEVEL_SUBCMD.items()}

# Meter subcommands under 0x15
METER_SMETER = 0x02
METER_TX_POWER = 0x11
METER_SWR = 0x12

# Standard IC-7300 HF + 6m band preset frequencies (Hz)
BAND_PRESETS_HZ: dict[str, int] = {
    "160m": 1_840_000,
    "80m": 3_573_000,
    "40m": 7_074_000,
    "30m": 10_136_000,
    "20m": 14_074_000,
    "17m": 18_100_000,
    "15m": 21_074_000,
    "12m": 24_915_000,
    "10m": 28_074_000,
    "6m": 50_313_000,
}


def encode_freq_bcd(freq_hz: int) -> bytes:
    """Encode frequency in Hz as 5-byte LSB-first BCD (Icom standard)."""
    if freq_hz < 0 or freq_hz > 9_999_999_999:
        raise ValueError(f"Frequency out of range: {freq_hz}")
    digits = f"{freq_hz:010d}"
    out = bytearray(5)
    # Byte 0 = 10 Hz (high nibble) | 1 Hz (low nibble), etc.
    for i in range(5):
        hi = int(digits[8 - 2 * i])
        lo = int(digits[9 - 2 * i])
        out[i] = (hi << 4) | lo
    return bytes(out)


def decode_freq_bcd(data: bytes) -> int:
    """Decode 5-byte LSB-first BCD frequency into Hz."""
    if len(data) != 5:
        raise ValueError(f"Expected 5 BCD bytes for frequency, got {len(data)}")
    freq = 0
    mult = 1
    for byte in data:
        lo = byte & 0x0F
        hi = (byte >> 4) & 0x0F
        if lo > 9 or hi > 9:
            raise ValueError(f"Invalid BCD byte: 0x{byte:02X}")
        freq += lo * mult
        mult *= 10
        freq += hi * mult
        mult *= 10
    return freq


def encode_level_bcd(value: int) -> bytes:
    """Encode 0..255 integer as 2-byte big-endian BCD (e.g., 255 -> 0x02 0x55)."""
    v = max(0, min(255, int(value)))
    hundreds = v // 100
    tens = (v % 100) // 10
    ones = v % 10
    return bytes((hundreds, (tens << 4) | ones))


def decode_level_bcd(data: bytes) -> int:
    """Decode 2-byte big-endian BCD into 0..255 integer."""
    if len(data) != 2:
        raise ValueError(f"Expected 2 BCD bytes for level, got {len(data)}")
    b0, b1 = data[0], data[1]
    thousands = (b0 >> 4) & 0x0F
    hundreds = b0 & 0x0F
    tens = (b1 >> 4) & 0x0F
    ones = b1 & 0x0F
    return thousands * 1000 + hundreds * 100 + tens * 10 + ones


def bcd_byte_to_int(b: int) -> int:
    """Convert a single BCD byte (e.g., 0x11 -> 11) to int."""
    return ((b >> 4) & 0x0F) * 10 + (b & 0x0F)


def build_civ_frame(
    cmd: int,
    data: bytes = b"",
    to_addr: int = IC7300_DEFAULT_ADDR,
    from_addr: int = CONTROLLER_DEFAULT_ADDR,
) -> bytes:
    """Build a complete CI-V frame."""
    return bytes((CIV_PREAMBLE, CIV_PREAMBLE, to_addr, from_addr, cmd)) + data + bytes((CIV_EOM,))


# --- High-level command builders ---

def cmd_read_freq(to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x03, b"", to_addr, from_addr)


def cmd_set_freq(freq_hz: int, to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x05, encode_freq_bcd(freq_hz), to_addr, from_addr)


def cmd_read_mode(to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x04, b"", to_addr, from_addr)


def cmd_set_mode(
    mode_name: str,
    filt: int = 1,
    to_addr: int = IC7300_DEFAULT_ADDR,
    from_addr: int = CONTROLLER_DEFAULT_ADDR,
) -> list[bytes]:
    """Build CI-V frame(s) to set operating mode (handles DATA mode via 0x1A 0x06)."""
    upper = mode_name.upper()
    if upper == "DATA":
        # Set USB + DATA ON (FIL1)
        return [
            build_civ_frame(0x06, bytes((0x01, filt)), to_addr, from_addr),
            build_civ_frame(0x1A, bytes((0x06, 0x01, filt)), to_addr, from_addr),
        ]
    code = NAME_TO_CIV_MODE.get(upper)
    if code is None:
        raise ValueError(f"Unsupported IC-7300 mode: {mode_name}")
    return [
        build_civ_frame(0x06, bytes((code, filt)), to_addr, from_addr),
        build_civ_frame(0x1A, bytes((0x06, 0x00, 0x00)), to_addr, from_addr),
    ]


def cmd_set_vfo(vfo: str, to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    sub = 0x00 if vfo.upper() in ("VFOA", "VFO A", "A") else 0x01
    return build_civ_frame(0x07, bytes((sub,)), to_addr, from_addr)


def cmd_read_ptt(to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x1C, bytes((0x00,)), to_addr, from_addr)


def cmd_set_ptt(tx: bool, to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x1C, bytes((0x00, 0x01 if tx else 0x00)), to_addr, from_addr)


def cmd_read_level(name: str, to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    sub = LEVEL_SUBCMD[name.upper()]
    return build_civ_frame(0x14, bytes((sub,)), to_addr, from_addr)


def cmd_set_level(
    name: str,
    pct_0_to_100: int,
    to_addr: int = IC7300_DEFAULT_ADDR,
    from_addr: int = CONTROLLER_DEFAULT_ADDR,
) -> bytes:
    sub = LEVEL_SUBCMD[name.upper()]
    raw = round(max(0, min(100, pct_0_to_100)) * 255 / 100)
    return build_civ_frame(0x14, bytes((sub,)) + encode_level_bcd(raw), to_addr, from_addr)


def cmd_read_meter(subcmd: int, to_addr: int = IC7300_DEFAULT_ADDR, from_addr: int = CONTROLLER_DEFAULT_ADDR) -> bytes:
    return build_civ_frame(0x15, bytes((subcmd,)), to_addr, from_addr)


def cmd_enable_scope(
    enable: bool = True,
    to_addr: int = IC7300_DEFAULT_ADDR,
    from_addr: int = CONTROLLER_DEFAULT_ADDR,
) -> list[bytes]:
    """Enable/disable CI-V scope data output (0x27 0x10 and 0x27 0x11)."""
    flag = 0x01 if enable else 0x00
    return [
        build_civ_frame(0x27, bytes((0x10, flag)), to_addr, from_addr),
        build_civ_frame(0x27, bytes((0x11, flag)), to_addr, from_addr),
    ]


def cmd_set_scope_span_khz(
    span_khz: int,
    to_addr: int = IC7300_DEFAULT_ADDR,
    from_addr: int = CONTROLLER_DEFAULT_ADDR,
) -> bytes:
    """Set the spectrum scope half-span in Center mode (CI-V 0x27 0x15).

    `span_khz` is the *total* displayed span (e.g. 50 for +/-25 kHz), matching the
    value carried in RotaRadio SCOPE frames. The CI-V command itself carries the
    half-span in Hz as 5-byte LSB-first BCD (25 kHz half-span -> 25000 Hz).
    """
    half_span_hz = max(1, int(span_khz)) * 1000 // 2
    return build_civ_frame(
        0x27, bytes((0x15, 0x00)) + encode_freq_bcd(half_span_hz), to_addr, from_addr
    )


@dataclass(frozen=True)
class CivFrame:
    to_addr: int
    from_addr: int
    cmd: int
    data: bytes


class CivStreamParser:
    """Streaming parser that extracts complete FE FE ... FD frames from a byte stream."""

    def __init__(self) -> None:
        self._buf = bytearray()

    def feed(self, chunk: bytes | bytearray) -> list[CivFrame]:
        self._buf.extend(chunk)
        frames: list[CivFrame] = []

        while True:
            start = self._buf.find(b"\xFE\xFE")
            if start < 0:
                # Keep trailing 0xFE if present
                if self._buf and self._buf[-1] == CIV_PREAMBLE:
                    del self._buf[:-1]
                else:
                    self._buf.clear()
                break

            if start > 0:
                del self._buf[:start]

            # Skip extra leading 0xFE bytes if radio sends FE FE FE ...
            while len(self._buf) > 2 and self._buf[2] == CIV_PREAMBLE:
                del self._buf[:1]

            end = self._buf.find(bytes((CIV_EOM,)), 2)
            if end < 0:
                # Guard against runaway buffer without FD
                if len(self._buf) > 4096:
                    self._buf.clear()
                break

            # Minimum valid frame: FE FE <to> <from> <cmd> FD (len >= 6)
            if end >= 5:
                to_addr = self._buf[2]
                from_addr = self._buf[3]
                cmd = self._buf[4]
                data = bytes(self._buf[5:end])
                frames.append(CivFrame(to_addr=to_addr, from_addr=from_addr, cmd=cmd, data=data))

            del self._buf[: end + 1]

        return frames


def band_for_freq(freq_hz: int) -> str:
    """Return amateur band label for a given frequency in Hz."""
    ranges = [
        (1_800_000, 2_000_000, "160m"),
        (3_500_000, 4_000_000, "80m"),
        (5_300_000, 5_410_000, "60m"),
        (7_000_000, 7_300_000, "40m"),
        (10_100_000, 10_150_000, "30m"),
        (14_000_000, 14_350_000, "20m"),
        (18_068_000, 18_168_000, "17m"),
        (21_000_000, 21_450_000, "15m"),
        (24_890_000, 24_990_000, "12m"),
        (28_000_000, 29_700_000, "10m"),
        (50_000_000, 54_000_000, "6m"),
    ]
    for lo, hi, name in ranges:
        if lo <= freq_hz <= hi:
            return name
    return "GEN"
