"""Live diagnostic probe for RotaRadioControl.

1. Lists all detected Windows COM ports (highlighting ESP32-S3 / CrowPanel and com0com pairs).
2. Probes wfview's built-in rigctld server (default 127.0.0.1:4533) and reports supported commands.
3. Optionally probes a CI-V Virtual Serial port (e.g. --civ COM11) for IC-7300 state + 0x27 scope packets.
"""

from __future__ import annotations

import argparse
import socket
import time

import serial
from serial.tools import list_ports

from rotaradio_bridge.civ_codec import (
    CIV_MODE_TO_NAME,
    CivStreamParser,
    cmd_enable_scope,
    cmd_read_freq,
    cmd_read_mode,
    cmd_read_ptt,
    decode_freq_bcd,
)
from rotaradio_bridge.scope_processor import ScopeProcessor
from rotaradio_bridge.transports import ESP_USB_KEYWORDS


def list_serial_ports() -> None:
    print("=== Serial / COM Ports ===")
    ports = list(list_ports.comports())
    if not ports:
        print("  (none found)")
        return
    for p in ports:
        hwid = p.hwid or ""
        tag = ""
        if any(k in hwid.upper() for k in ESP_USB_KEYWORDS):
            tag = " [ESP32/USB-UART candidate]"
        elif "COM0COM" in (p.description or "").upper() or "CNCA" in hwid.upper() or "CNCB" in hwid.upper():
            tag = " [com0com virtual port]"
        print(f"  {p.device:<6} | {p.description} | {hwid}{tag}")


def probe_rigctld(host: str, port: int) -> None:
    print(f"\n=== Probing wfview rigctld ({host}:{port}) ===")
    try:
        sock = socket.create_connection((host, port), timeout=1.5)
        sock.settimeout(1.0)
    except OSError as exc:
        print(f"  Not reachable: {exc}")
        print("  (Enable Settings -> External Control -> Enable RigCtld in wfview to test)")
        return

    cmds = [
        ("Frequency", "f"),
        ("Mode", "m"),
        ("VFO", "v"),
        ("PTT", "t"),
        ("S-Meter (STRENGTH)", "l STRENGTH"),
        ("AF Gain", "l AF"),
        ("RF Gain", "l RF"),
        ("Squelch", "l SQL"),
        ("TX Power", "l RFPOWER"),
    ]
    with sock:
        f = sock.makefile("rwb", buffering=0)
        for label, cmd in cmds:
            try:
                f.write((cmd + "\n").encode("ascii"))
                line = f.readline().decode("ascii", errors="ignore").strip()
                if cmd == "m" and line and not line.startswith("RPRT"):
                    bw = f.readline().decode("ascii", errors="ignore").strip()
                    line = f"{line} (bw={bw})"
                print(f"  {label:<20}: {line or '(empty)'}")
            except Exception as exc:
                print(f"  {label:<20}: ERROR ({exc})")


def probe_civ(port: str, baud: int, radio_addr: int, seconds: float) -> None:
    print(f"\n=== Probing wfview CI-V Virtual Serial ({port} @ {baud}, radio=0x{radio_addr:02X}) ===")
    try:
        ser = serial.Serial(port=port, baudrate=baud, timeout=0.1)
    except Exception as exc:
        print(f"  Could not open {port}: {exc}")
        return

    parser = CivStreamParser()
    scope = ScopeProcessor(target_bins=288, max_fps=30)
    scope_lines = 0
    total_frames = 0

    with ser:
        ser.write(cmd_read_freq(radio_addr))
        ser.write(cmd_read_mode(radio_addr))
        ser.write(cmd_read_ptt(radio_addr))
        for frame in cmd_enable_scope(True, radio_addr):
            ser.write(frame)

        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            chunk = ser.read(256)
            if not chunk:
                continue
            for cf in parser.feed(chunk):
                if cf.from_addr == 0xE0:
                    continue
                total_frames += 1
                if cf.cmd in (0x00, 0x03) and len(cf.data) == 5:
                    print(f"  CI-V Freq  : {decode_freq_bcd(cf.data)} Hz")
                elif cf.cmd in (0x01, 0x04) and cf.data:
                    print(f"  CI-V Mode  : {CIV_MODE_TO_NAME.get(cf.data[0], hex(cf.data[0]))}")
                elif cf.cmd == 0x27:
                    line = scope.feed_civ_27(cf.data)
                    if line is not None:
                        scope_lines += 1
                        if scope_lines == 1:
                            print(
                                f"  CI-V Scope : OK! raw={line.raw_count} bins -> "
                                f"{len(line.bins)} px, span={line.span_khz} kHz"
                            )

    print(f"  Summary ({seconds:.1f}s): {total_frames} CI-V frames, {scope_lines} complete waterfall sweeps")


def main() -> None:
    ap = argparse.ArgumentParser(description="Probe COM ports, wfview rigctld, and CI-V scope")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=4533)
    ap.add_argument("--civ", default=None, help="Virtual Serial COM port for CI-V test (e.g. COM11)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--addr", default="0x94", help="IC-7300 CI-V address (default 0x94)")
    ap.add_argument("--seconds", type=float, default=3.0)
    args = ap.parse_args()

    list_serial_ports()
    probe_rigctld(args.host, args.port)
    if args.civ:
        probe_civ(args.civ, args.baud, int(args.addr, 0), args.seconds)


if __name__ == "__main__":
    main()
