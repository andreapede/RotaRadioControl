"""Async CI-V Virtual Serial backend for wfview (Icom IC-7300).

Connects to the paired virtual serial port (e.g., COM11 via com0com) exposed by
wfview External Control -> Virtual Serial Port, providing full transceiver control
plus real-time 0x27 0x00 Spectrum/Waterfall streaming.
"""

from __future__ import annotations

import asyncio
import logging
import threading
import time
from dataclasses import dataclass, asdict
from typing import Any, Awaitable, Callable

import serial

from .civ_codec import (
    BAND_PRESETS_HZ,
    CIV_MODE_TO_NAME,
    CivFrame,
    CivStreamParser,
    LEVEL_SUBCMD,
    METER_SMETER,
    METER_TX_POWER,
    SUBCMD_TO_LEVEL,
    band_for_freq,
    cmd_enable_scope,
    cmd_read_freq,
    cmd_read_level,
    cmd_read_meter,
    cmd_read_mode,
    cmd_read_ptt,
    cmd_set_freq,
    cmd_set_level,
    cmd_set_mode,
    cmd_set_ptt,
    cmd_set_vfo,
    decode_freq_bcd,
    decode_level_bcd,
)
from .config import BridgeConfig
from .scope_processor import ScopeLine, ScopeProcessor

log = logging.getLogger(__name__)


@dataclass
class RadioState:
    freq: int = 14_074_000
    mode: str = "USB"
    vfo: str = "VFOA"
    band: str = "20m"
    tx: int = 0
    af: int = 50
    rf: int = 100
    sql: int = 0
    pwr: int = 50
    s_raw: int = 0       # 0..255
    tx_pwr: int = 0      # 0..255
    wf_ok: int = 0       # 1 when connected to wfview

    def to_payload(self) -> dict[str, Any]:
        d = asdict(self)
        d["type"] = "state"
        return d


class CivBackend:
    """wfview Virtual Serial Port (CI-V) backend with integrated 0x27 scope stream."""

    def __init__(
        self,
        cfg: BridgeConfig,
        on_state: Callable[[RadioState], Awaitable[None]],
        on_scope: Callable[[ScopeLine], Awaitable[None]],
    ) -> None:
        self.cfg = cfg
        self.on_state = on_state
        self.on_scope = on_scope
        self.state = RadioState()

        self._to = cfg.wfview.civ_radio_addr
        self._from = cfg.wfview.civ_ctrl_addr
        self._parser = CivStreamParser()
        self._scope = ScopeProcessor(
            target_bins=cfg.scope.target_bins,
            max_fps=cfg.scope.max_fps,
        )

        self._ser: serial.Serial | None = None
        self._write_lock = threading.Lock()
        self._stop_event = threading.Event()
        self._rx_thread: threading.Thread | None = None
        self._loop: asyncio.AbstractEventLoop | None = None
        self._rx_queue: asyncio.Queue[bytes] = asyncio.Queue(maxsize=256)
        self._last_tune_ts = 0.0
        self._last_rx_ts = 0.0
        self._tasks: list[asyncio.Task[Any]] = []

    async def start(self) -> None:
        self._loop = asyncio.get_running_loop()
        self._stop_event.clear()
        self._tasks = [
            asyncio.create_task(self._connection_loop(), name="civ-conn"),
            asyncio.create_task(self._rx_dispatch_loop(), name="civ-rx"),
            asyncio.create_task(self._poll_loop(), name="civ-poll"),
        ]

    async def stop(self) -> None:
        self._stop_event.set()
        for t in self._tasks:
            t.cancel()
        await asyncio.gather(*self._tasks, return_exceptions=True)
        self._close_serial()

    def _close_serial(self) -> None:
        ser = self._ser
        self._ser = None
        if ser is not None:
            try:
                ser.close()
            except Exception:
                pass
        self.state.wf_ok = 0

    def _write_raw(self, data: bytes) -> bool:
        ser = self._ser
        if ser is None or not ser.is_open:
            return False
        try:
            with self._write_lock:
                ser.write(data)
            return True
        except Exception as exc:
            log.warning("CI-V write error: %s", exc)
            self._close_serial()
            return False

    async def _connection_loop(self) -> None:
        port = self.cfg.wfview.civ_port
        baud = self.cfg.wfview.civ_baud
        while not self._stop_event.is_set():
            if self._ser is None or not self._ser.is_open:
                try:
                    ser = serial.Serial(port=port, baudrate=baud, timeout=0.05)
                    self._ser = ser
                    self.state.wf_ok = 1
                    log.info("Connected to wfview CI-V port %s @ %d baud", port, baud)
                    self._rx_thread = threading.Thread(
                        target=self._serial_reader_thread,
                        args=(ser,),
                        daemon=True,
                        name="civ-serial-reader",
                    )
                    self._rx_thread.start()

                    # Initial state query + scope enable
                    self._write_raw(cmd_read_freq(self._to, self._from))
                    self._write_raw(cmd_read_mode(self._to, self._from))
                    self._write_raw(cmd_read_ptt(self._to, self._from))
                    for lvl in LEVEL_SUBCMD:
                        self._write_raw(cmd_read_level(lvl, self._to, self._from))
                    if self.cfg.wfview.civ_enable_scope:
                        for f in cmd_enable_scope(True, self._to, self._from):
                            self._write_raw(f)
                    await self.on_state(self.state)
                except Exception as exc:
                    if self.state.wf_ok:
                        self.state.wf_ok = 0
                        await self.on_state(self.state)
                    log.debug("Waiting for wfview CI-V port %s: %s", port, exc)
            await asyncio.sleep(1.5)

    def _serial_reader_thread(self, ser: serial.Serial) -> None:
        loop = self._loop
        if loop is None:
            return
        while not self._stop_event.is_set() and ser.is_open:
            try:
                waiting = ser.in_waiting
                chunk = ser.read(waiting if waiting > 0 else 64)
                if chunk:
                    loop.call_soon_threadsafe(self._enqueue_rx, chunk)
            except Exception as exc:
                log.warning("CI-V read error: %s", exc)
                self._close_serial()
                break

    def _enqueue_rx(self, chunk: bytes) -> None:
        try:
            self._rx_queue.put_nowait(chunk)
        except asyncio.QueueFull:
            # Drop oldest to keep waterfall low-latency
            try:
                self._rx_queue.get_nowait()
                self._rx_queue.put_nowait(chunk)
            except asyncio.QueueEmpty:
                pass

    async def _rx_dispatch_loop(self) -> None:
        while not self._stop_event.is_set():
            chunk = await self._rx_queue.get()
            self._last_rx_ts = time.monotonic()
            frames = self._parser.feed(chunk)
            state_dirty = False
            for frame in frames:
                # Ignore our own echoed frames if loopback echo is enabled
                if frame.from_addr == self._from:
                    continue
                if frame.cmd == 0x27:
                    line = self._scope.feed_civ_27(frame.data)
                    if line is not None:
                        await self.on_scope(line)
                else:
                    if self._apply_civ_frame(frame):
                        state_dirty = True
            if state_dirty:
                await self.on_state(self.state)

    def _apply_civ_frame(self, f: CivFrame) -> bool:
        s = self.state
        if f.cmd in (0x00, 0x03) and len(f.data) == 5:
            try:
                hz = decode_freq_bcd(f.data)
                if hz != s.freq:
                    s.freq = hz
                    s.band = band_for_freq(hz)
                    return True
            except ValueError:
                return False
        elif f.cmd in (0x01, 0x04) and len(f.data) >= 1:
            name = CIV_MODE_TO_NAME.get(f.data[0])
            if name and name != s.mode:
                s.mode = name
                return True
        elif f.cmd == 0x1C and len(f.data) >= 2 and f.data[0] == 0x00:
            tx = 1 if f.data[1] != 0 else 0
            if tx != s.tx:
                s.tx = tx
                return True
        elif f.cmd == 0x14 and len(f.data) == 3:
            lvl_name = SUBCMD_TO_LEVEL.get(f.data[0])
            if lvl_name:
                raw = decode_level_bcd(f.data[1:3])
                pct = round(raw * 100 / 255)
                attr = lvl_name.lower()
                if getattr(s, attr) != pct:
                    setattr(s, attr, pct)
                    return True
        elif f.cmd == 0x15 and len(f.data) == 3:
            sub = f.data[0]
            raw = decode_level_bcd(f.data[1:3])
            if sub == METER_SMETER and raw != s.s_raw:
                s.s_raw = raw
                return True
            if sub == METER_TX_POWER and raw != s.tx_pwr:
                s.tx_pwr = raw
                return True
        return False

    async def _poll_loop(self) -> None:
        last_state = 0.0
        last_levels = 0.0
        while not self._stop_event.is_set():
            now = time.monotonic()
            if self._ser is not None and self._ser.is_open:
                if (now - self._last_tune_ts) >= self.cfg.polling.tune_holdoff_sec:
                    # Fast meter poll
                    if self.state.tx:
                        self._write_raw(cmd_read_meter(METER_TX_POWER, self._to, self._from))
                    else:
                        self._write_raw(cmd_read_meter(METER_SMETER, self._to, self._from))

                    if (now - last_state) >= self.cfg.polling.state_interval_sec:
                        last_state = now
                        self._write_raw(cmd_read_freq(self._to, self._from))
                        self._write_raw(cmd_read_mode(self._to, self._from))
                        self._write_raw(cmd_read_ptt(self._to, self._from))

                    if (now - last_levels) >= self.cfg.polling.levels_interval_sec:
                        last_levels = now
                        for lvl in LEVEL_SUBCMD:
                            self._write_raw(cmd_read_level(lvl, self._to, self._from))

            await asyncio.sleep(self.cfg.polling.meter_interval_sec)

    # --- Control actions from ESP32 ---

    async def set_freq(self, freq_hz: int) -> None:
        self._last_tune_ts = time.monotonic()
        freq_hz = max(30_000, min(74_800_000, int(freq_hz)))
        self.state.freq = freq_hz
        self.state.band = band_for_freq(freq_hz)
        self._write_raw(cmd_set_freq(freq_hz, self._to, self._from))
        await self.on_state(self.state)

    async def adjust_freq(self, delta_hz: int) -> None:
        await self.set_freq(self.state.freq + delta_hz)

    async def set_mode(self, mode: str) -> None:
        frames = cmd_set_mode(mode, 1, self._to, self._from)
        for f in frames:
            self._write_raw(f)
        self.state.mode = mode.upper()
        await self.on_state(self.state)

    async def set_band(self, band: str) -> None:
        hz = BAND_PRESETS_HZ.get(band)
        if hz is not None:
            await self.set_freq(hz)

    async def set_vfo(self, vfo: str) -> None:
        self._write_raw(cmd_set_vfo(vfo, self._to, self._from))
        self.state.vfo = "VFOA" if vfo.upper() in ("VFOA", "VFO A", "A") else "VFOB"
        self._write_raw(cmd_read_freq(self._to, self._from))
        await self.on_state(self.state)

    async def set_level(self, name: str, pct: int) -> None:
        key = name.upper()
        if key not in LEVEL_SUBCMD:
            return
        pct = max(0, min(100, int(pct)))
        self._write_raw(cmd_set_level(key, pct, self._to, self._from))
        setattr(self.state, key.lower(), pct)
        await self.on_state(self.state)

    async def set_ptt(self, tx: bool) -> None:
        self._write_raw(cmd_set_ptt(tx, self._to, self._from))
        self.state.tx = 1 if tx else 0
        await self.on_state(self.state)
