"""Main orchestrator for RotaRadioControl Windows Bridge."""

from __future__ import annotations

import asyncio
import logging
import time
from typing import Any

from .civ_client import CivBackend, RadioState
from .config import BridgeConfig, load_config
from .protocol import (
    FRAME_TYPE_JSON,
    Frame,
    encode_json_frame,
    encode_scope_frame,
)
from .rigctld_client import RigctldBackend
from .scope_processor import ScopeLine
from .transports import DualTransport

log = logging.getLogger(__name__)


class RotaRadioBridge:
    """Connects a wfview backend (CI-V or rigctld) with the CrowPanel dual transport."""

    def __init__(self, cfg: BridgeConfig) -> None:
        self.cfg = cfg
        self.transport = DualTransport(cfg, self._on_esp_frame)
        if cfg.wfview.backend.lower() == "rigctld":
            self.backend: CivBackend | RigctldBackend = RigctldBackend(cfg, self._on_radio_state)
        else:
            self.backend = CivBackend(cfg, self._on_radio_state, self._on_scope_line)

        self._ptt_held = False
        self._last_ptt_ping = 0.0
        self._stop = False
        self._tasks: list[asyncio.Task[Any]] = []

    async def start(self) -> None:
        self._stop = False
        log.info(
            "Starting RotaRadioControl Bridge (backend=%s, usb=%s, wifi=%s:%d)",
            self.cfg.wfview.backend,
            self.cfg.transport.usb_port,
            self.cfg.transport.wifi_bind,
            self.cfg.transport.wifi_port,
        )
        await self.transport.start()
        await self.backend.start()
        self._tasks = [
            asyncio.create_task(self._heartbeat_and_watchdog_loop(), name="bridge-watchdog"),
        ]

    async def stop(self) -> None:
        self._stop = True
        if self._ptt_held:
            log.warning("Bridge stopping while PTT held — forcing RX")
            await self.backend.set_ptt(False)
            self._ptt_held = False
        for t in self._tasks:
            t.cancel()
        await asyncio.gather(*self._tasks, return_exceptions=True)
        await self.backend.stop()
        await self.transport.stop()

    async def _on_radio_state(self, state: RadioState) -> None:
        payload = state.to_payload()
        payload["link"] = self.transport.active_transport
        await self.transport.send(encode_json_frame(payload))

    async def _on_scope_line(self, line: ScopeLine) -> None:
        if self.transport.active_transport == "none":
            return
        await self.transport.send(encode_scope_frame(line.bins, line.span_khz, line.flags))

    async def _on_esp_frame(self, frame: Frame, source: str) -> None:
        if frame.frame_type != FRAME_TYPE_JSON:
            return
        try:
            msg = frame.as_json()
        except Exception as exc:
            log.warning("Invalid JSON from ESP32 (%s): %s", source, exc)
            return

        cmd = msg.get("cmd")
        if cmd == "vfo_delta":
            steps = int(msg.get("steps", 0))
            step_hz = int(msg.get("step_hz", 100))
            if steps != 0:
                await self.backend.adjust_freq(steps * step_hz)
        elif cmd == "set_freq":
            await self.backend.set_freq(int(msg["freq"]))
        elif cmd == "set_mode":
            await self.backend.set_mode(str(msg["mode"]))
        elif cmd == "set_band":
            await self.backend.set_band(str(msg["band"]))
        elif cmd == "set_vfo":
            await self.backend.set_vfo(str(msg["vfo"]))
        elif cmd == "set_level":
            await self.backend.set_level(str(msg["name"]), int(msg["val"]))
        elif cmd == "ptt":
            tx = bool(msg.get("tx", 0))
            self._ptt_held = tx
            self._last_ptt_ping = time.monotonic()
            await self.backend.set_ptt(tx)
        elif cmd == "ping":
            self._last_ptt_ping = time.monotonic()
            await self._on_radio_state(self.backend.state)

    async def _heartbeat_and_watchdog_loop(self) -> None:
        while not self._stop:
            now = time.monotonic()

            # Safety watchdog: release TX if ESP32 link drops during PTT Hold
            if self._ptt_held:
                last_seen = max(self._last_ptt_ping, self.transport.last_esp_rx_ts)
                if (now - last_seen) > self.cfg.safety.ptt_watchdog_sec:
                    log.error(
                        "PTT Hold watchdog triggered (no ESP32 heartbeat for %.1fs) — forcing RX!",
                        now - last_seen,
                    )
                    self._ptt_held = False
                    await self.backend.set_ptt(False)

            # Periodic state heartbeat so ESP32 knows USB/Wi-Fi bridge is alive
            if self.transport.active_transport != "none":
                await self._on_radio_state(self.backend.state)

            await asyncio.sleep(self.cfg.safety.heartbeat_sec)


async def run_forever(config_path: str | None = None) -> None:
    cfg = load_config(config_path)
    bridge = RotaRadioBridge(cfg)
    await bridge.start()
    try:
        while True:
            await asyncio.sleep(3600)
    except (KeyboardInterrupt, asyncio.CancelledError):
        pass
    finally:
        await bridge.stop()
