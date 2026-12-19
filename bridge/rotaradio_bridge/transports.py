"""Dual-transport manager: USB Serial (priority) + Wi-Fi TCP server (fallback)."""

from __future__ import annotations

import asyncio
import logging
import threading
import time
from typing import Any, Awaitable, Callable

import serial
from serial.tools import list_ports

from .config import BridgeConfig
from .protocol import Frame, FrameDecoder

log = logging.getLogger(__name__)

# Known USB VID/PIDs for ESP32-S3 native USB-Serial/JTAG and common UART bridges
ESP_USB_KEYWORDS = (
    "303A:",  # Espressif ESP32-S3 native USB-JTAG/Serial
    "1A86:",  # WCH CH340 / CH343 / CH9102
    "10C4:",  # Silicon Labs CP210x
    "0403:",  # FTDI
)


def detect_esp32_port(exclude_port: str | None = None) -> str | None:
    """Auto-detect a plugged-in ESP32-S3 / CrowPanel USB serial port."""
    excl = (exclude_port or "").upper()
    for p in list_ports.comports():
        if p.device.upper() == excl:
            continue
        hwid = (p.hwid or "").upper()
        desc = (p.description or "").upper()
        if any(k in hwid for k in ESP_USB_KEYWORDS) or "ESP32" in desc or "USB SERIAL" in desc:
            return p.device
    return None


class DualTransport:
    """Manages both USB Serial (priority) and Wi-Fi TCP fallback to the CrowPanel."""

    def __init__(
        self,
        cfg: BridgeConfig,
        on_frame: Callable[[Frame, str], Awaitable[None]],
    ) -> None:
        self.cfg = cfg
        self.on_frame = on_frame

        self._loop: asyncio.AbstractEventLoop | None = None
        self._stop_event = threading.Event()

        # USB state
        self._usb_ser: serial.Serial | None = None
        self._usb_lock = threading.Lock()
        self._usb_decoder = FrameDecoder()
        self._usb_rx_queue: asyncio.Queue[bytes] = asyncio.Queue(maxsize=128)
        self.usb_port_name: str | None = None

        # Wi-Fi TCP state
        self._tcp_server: asyncio.Server | None = None
        self._tcp_writer: asyncio.StreamWriter | None = None
        self._tcp_decoder = FrameDecoder()

        self.last_esp_rx_ts: float = 0.0
        self._tasks: list[asyncio.Task[Any]] = []

    @property
    def active_transport(self) -> str:
        if self._usb_ser is not None and self._usb_ser.is_open:
            return "usb"
        if self._tcp_writer is not None and not self._tcp_writer.is_closing():
            return "wifi"
        return "none"

    async def start(self) -> None:
        self._loop = asyncio.get_running_loop()
        self._stop_event.clear()

        self._tasks = [
            asyncio.create_task(self._usb_connect_loop(), name="esp-usb-conn"),
            asyncio.create_task(self._usb_rx_loop(), name="esp-usb-rx"),
        ]

        if self.cfg.transport.wifi_enabled:
            self._tcp_server = await asyncio.start_server(
                self._handle_tcp_client,
                self.cfg.transport.wifi_bind,
                self.cfg.transport.wifi_port,
            )
            log.info(
                "Wi-Fi TCP fallback listening on %s:%d",
                self.cfg.transport.wifi_bind,
                self.cfg.transport.wifi_port,
            )

    async def stop(self) -> None:
        self._stop_event.set()
        for t in self._tasks:
            t.cancel()
        await asyncio.gather(*self._tasks, return_exceptions=True)
        self._close_usb()
        if self._tcp_writer is not None:
            try:
                self._tcp_writer.close()
                await self._tcp_writer.wait_closed()
            except Exception:
                pass
        if self._tcp_server is not None:
            self._tcp_server.close()
            await self._tcp_server.wait_closed()

    async def send(self, framed_bytes: bytes) -> None:
        """Send a framed packet over USB (priority) or Wi-Fi TCP (fallback)."""
        if self._usb_ser is not None and self._usb_ser.is_open:
            try:
                with self._usb_lock:
                    self._usb_ser.write(framed_bytes)
                return
            except Exception as exc:
                log.warning("ESP32 USB write error: %s", exc)
                self._close_usb()

        writer = self._tcp_writer
        if writer is not None and not writer.is_closing():
            try:
                writer.write(framed_bytes)
                await writer.drain()
            except Exception as exc:
                log.warning("ESP32 Wi-Fi TCP write error: %s", exc)
                self._tcp_writer = None

    def _close_usb(self) -> None:
        ser = self._usb_ser
        self._usb_ser = None
        self.usb_port_name = None
        if ser is not None:
            try:
                ser.close()
            except Exception:
                pass

    async def _usb_connect_loop(self) -> None:
        while not self._stop_event.is_set():
            if self._usb_ser is None or not self._usb_ser.is_open:
                target = self.cfg.transport.usb_port
                if target.lower() == "auto":
                    target = detect_esp32_port(exclude_port=self.cfg.wfview.civ_port)
                if target:
                    try:
                        ser = serial.Serial(
                            port=target,
                            baudrate=self.cfg.transport.usb_baud,
                            timeout=0.05,
                        )
                        self._usb_ser = ser
                        self.usb_port_name = target
                        log.info(
                            "Connected to CrowPanel over USB %s @ %d baud",
                            target,
                            self.cfg.transport.usb_baud,
                        )
                        threading.Thread(
                            target=self._usb_reader_thread,
                            args=(ser,),
                            daemon=True,
                            name="esp-usb-reader",
                        ).start()
                    except Exception as exc:
                        log.debug("Could not open ESP32 USB port %s: %s", target, exc)
            await asyncio.sleep(1.5)

    def _usb_reader_thread(self, ser: serial.Serial) -> None:
        loop = self._loop
        if loop is None:
            return
        while not self._stop_event.is_set() and ser.is_open:
            try:
                waiting = ser.in_waiting
                chunk = ser.read(waiting if waiting > 0 else 64)
                if chunk:
                    loop.call_soon_threadsafe(self._enqueue_usb, chunk)
            except Exception as exc:
                log.warning("ESP32 USB read error: %s", exc)
                self._close_usb()
                break

    def _enqueue_usb(self, chunk: bytes) -> None:
        try:
            self._usb_rx_queue.put_nowait(chunk)
        except asyncio.QueueFull:
            pass

    async def _usb_rx_loop(self) -> None:
        while not self._stop_event.is_set():
            chunk = await self._usb_rx_queue.get()
            self.last_esp_rx_ts = time.monotonic()
            for frame in self._usb_decoder.feed(chunk):
                await self.on_frame(frame, "usb")

    async def _handle_tcp_client(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        peer = writer.get_extra_info("peername")
        log.info("CrowPanel connected over Wi-Fi TCP from %s", peer)
        # Replace previous TCP client if any
        if self._tcp_writer is not None and not self._tcp_writer.is_closing():
            self._tcp_writer.close()
        self._tcp_writer = writer
        self._tcp_decoder = FrameDecoder()
        try:
            while not self._stop_event.is_set():
                data = await reader.read(1024)
                if not data:
                    break
                self.last_esp_rx_ts = time.monotonic()
                for frame in self._tcp_decoder.feed(data):
                    await self.on_frame(frame, "wifi")
        except Exception as exc:
            log.debug("Wi-Fi TCP client error (%s): %s", peer, exc)
        finally:
            if self._tcp_writer is writer:
                self._tcp_writer = None
            try:
                writer.close()
                await writer.wait_closed()
            except Exception:
                pass
            log.info("CrowPanel Wi-Fi TCP client disconnected (%s)", peer)
