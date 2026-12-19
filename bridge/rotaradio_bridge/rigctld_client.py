"""Async Hamlib rigctld TCP backend for wfview (lightweight mode without waterfall).

Connects to wfview's built-in rigctld server (default 127.0.0.1:4533).
"""

from __future__ import annotations

import asyncio
import logging
import time
from typing import Any, Awaitable, Callable

from .civ_client import RadioState
from .civ_codec import BAND_PRESETS_HZ, band_for_freq
from .config import BridgeConfig

log = logging.getLogger(__name__)

RIGCTLD_LEVEL_MAP = {
    "AF": "AF",
    "RF": "RF",
    "SQL": "SQL",
    "PWR": "RFPOWER",
}


class RigctldBackend:
    """Async TCP client for wfview's Hamlib rigctld emulation server."""

    def __init__(
        self,
        cfg: BridgeConfig,
        on_state: Callable[[RadioState], Awaitable[None]],
    ) -> None:
        self.cfg = cfg
        self.on_state = on_state
        self.state = RadioState()

        self._reader: asyncio.StreamReader | None = None
        self._writer: asyncio.StreamWriter | None = None
        self._cmd_lock = asyncio.Lock()
        self._stop = False
        self._last_tune_ts = 0.0
        self._tasks: list[asyncio.Task[Any]] = []

    async def start(self) -> None:
        self._stop = False
        self._tasks = [
            asyncio.create_task(self._poll_loop(), name="rigctld-poll"),
        ]

    async def stop(self) -> None:
        self._stop = True
        for t in self._tasks:
            t.cancel()
        await asyncio.gather(*self._tasks, return_exceptions=True)
        await self._disconnect()

    async def _connect(self) -> bool:
        if self._writer is not None and not self._writer.is_closing():
            return True
        host = self.cfg.wfview.rigctld_host
        port = self.cfg.wfview.rigctld_port
        try:
            self._reader, self._writer = await asyncio.wait_for(
                asyncio.open_connection(host, port), timeout=2.0
            )
            self.state.wf_ok = 1
            log.info("Connected to wfview rigctld at %s:%d", host, port)
            return True
        except Exception as exc:
            if self.state.wf_ok:
                self.state.wf_ok = 0
                await self.on_state(self.state)
            log.debug("Waiting for wfview rigctld %s:%d (%s)", host, port, exc)
            return False

    async def _disconnect(self) -> None:
        w = self._writer
        self._reader = None
        self._writer = None
        if w is not None:
            try:
                w.close()
                await w.wait_closed()
            except Exception:
                pass
        self.state.wf_ok = 0

    async def _send_cmd(self, line: str, expect_lines: int = 1) -> list[str] | None:
        async with self._cmd_lock:
            if not await self._connect():
                return None
            assert self._writer is not None and self._reader is not None
            try:
                self._writer.write((line.strip() + "\n").encode("ascii"))
                await self._writer.drain()
                out: list[str] = []
                for _ in range(expect_lines):
                    raw = await asyncio.wait_for(self._reader.readline(), timeout=1.0)
                    if not raw:
                        await self._disconnect()
                        return None
                    text = raw.decode("ascii", errors="ignore").strip()
                    out.append(text)
                    if text.startswith("RPRT"):
                        break
                return out
            except Exception as exc:
                log.warning("rigctld I/O error on '%s': %s", line, exc)
                await self._disconnect()
                return None

    async def _poll_loop(self) -> None:
        last_levels = 0.0
        while not self._stop:
            now = time.monotonic()
            if (now - self._last_tune_ts) >= self.cfg.polling.tune_holdoff_sec:
                if await self._connect():
                    changed = False

                    resp = await self._send_cmd("f", 1)
                    if resp and resp[0].isdigit():
                        hz = int(resp[0])
                        if hz != self.state.freq:
                            self.state.freq = hz
                            self.state.band = band_for_freq(hz)
                            changed = True

                    resp = await self._send_cmd("m", 2)
                    if resp and not resp[0].startswith("RPRT"):
                        mode = resp[0].upper()
                        if mode != self.state.mode:
                            self.state.mode = mode
                            changed = True

                    resp = await self._send_cmd("t", 1)
                    if resp and resp[0] in ("0", "1"):
                        tx = int(resp[0])
                        if tx != self.state.tx:
                            self.state.tx = tx
                            changed = True

                    # S-Meter strength (dB relative to S9: -54..+60 -> 0..241)
                    resp = await self._send_cmd("l STRENGTH", 1)
                    if resp and not resp[0].startswith("RPRT"):
                        try:
                            db = float(resp[0])
                            s_raw = max(0, min(241, round((db + 54.0) * 241.0 / 114.0)))
                            if s_raw != self.state.s_raw:
                                self.state.s_raw = s_raw
                                changed = True
                        except ValueError:
                            pass

                    if (now - last_levels) >= self.cfg.polling.levels_interval_sec:
                        last_levels = now
                        for key, token in RIGCTLD_LEVEL_MAP.items():
                            r = await self._send_cmd(f"l {token}", 1)
                            if r and not r[0].startswith("RPRT"):
                                try:
                                    pct = max(0, min(100, round(float(r[0]) * 100)))
                                    if getattr(self.state, key.lower()) != pct:
                                        setattr(self.state, key.lower(), pct)
                                        changed = True
                                except ValueError:
                                    pass

                    if changed:
                        await self.on_state(self.state)

            await asyncio.sleep(self.cfg.polling.state_interval_sec)

    # --- Control actions from ESP32 ---

    async def set_freq(self, freq_hz: int) -> None:
        self._last_tune_ts = time.monotonic()
        freq_hz = max(30_000, min(74_800_000, int(freq_hz)))
        self.state.freq = freq_hz
        self.state.band = band_for_freq(freq_hz)
        await self._send_cmd(f"F {freq_hz}", 1)
        await self.on_state(self.state)

    async def adjust_freq(self, delta_hz: int) -> None:
        await self.set_freq(self.state.freq + delta_hz)

    async def set_mode(self, mode: str) -> None:
        m = "PKTUSB" if mode.upper() == "DATA" else mode.upper()
        await self._send_cmd(f"M {m} 0", 1)
        self.state.mode = mode.upper()
        await self.on_state(self.state)

    async def set_band(self, band: str) -> None:
        hz = BAND_PRESETS_HZ.get(band)
        if hz is not None:
            await self.set_freq(hz)

    async def set_vfo(self, vfo: str) -> None:
        v = "VFOA" if vfo.upper() in ("VFOA", "VFO A", "A") else "VFOB"
        await self._send_cmd(f"V {v}", 1)
        self.state.vfo = v
        await self.on_state(self.state)

    async def set_level(self, name: str, pct: int) -> None:
        token = RIGCTLD_LEVEL_MAP.get(name.upper())
        if not token:
            return
        pct = max(0, min(100, int(pct)))
        await self._send_cmd(f"L {token} {pct / 100.0:.2f}", 1)
        setattr(self.state, name.lower(), pct)
        await self.on_state(self.state)

    async def set_ptt(self, tx: bool) -> None:
        await self._send_cmd(f"T {1 if tx else 0}", 1)
        self.state.tx = 1 if tx else 0
        await self.on_state(self.state)
