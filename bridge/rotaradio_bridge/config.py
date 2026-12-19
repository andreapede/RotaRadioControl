"""Configuration loader for RotaRadioControl Bridge."""

from __future__ import annotations

import tomllib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any


@dataclass
class WfviewConfig:
    backend: str = "civ"  # "civ" or "rigctld"
    civ_port: str = "COM11"
    civ_baud: int = 115200
    civ_radio_addr: int = 0x94
    civ_ctrl_addr: int = 0xE0
    civ_enable_scope: bool = True
    rigctld_host: str = "127.0.0.1"
    rigctld_port: int = 4533


@dataclass
class ScopeConfig:
    target_bins: int = 288
    max_fps: int = 15


@dataclass
class TransportConfig:
    usb_port: str = "auto"
    usb_baud: int = 921600
    wifi_enabled: bool = True
    wifi_bind: str = "0.0.0.0"
    wifi_port: int = 7300


@dataclass
class SafetyConfig:
    ptt_watchdog_sec: float = 2.5
    heartbeat_sec: float = 1.0


@dataclass
class PollingConfig:
    meter_interval_sec: float = 0.12
    state_interval_sec: float = 0.30
    levels_interval_sec: float = 0.80
    tune_holdoff_sec: float = 0.35


@dataclass
class BridgeConfig:
    wfview: WfviewConfig = field(default_factory=WfviewConfig)
    scope: ScopeConfig = field(default_factory=ScopeConfig)
    transport: TransportConfig = field(default_factory=TransportConfig)
    safety: SafetyConfig = field(default_factory=SafetyConfig)
    polling: PollingConfig = field(default_factory=PollingConfig)


def _merge(dc_cls: type, data: dict[str, Any]) -> Any:
    valid = {f: data[f] for f in dc_cls.__dataclass_fields__ if f in data}
    return dc_cls(**valid)


def load_config(path: str | Path | None = None) -> BridgeConfig:
    """Load BridgeConfig from a TOML file, falling back to defaults."""
    if path is None:
        base = Path(__file__).resolve().parent.parent
        local_cfg = base / "config.local.toml"
        path = local_cfg if local_cfg.exists() else base / "config.toml"
    else:
        path = Path(path)

    if not path.exists():
        return BridgeConfig()

    with path.open("rb") as f:
        raw = tomllib.load(f)

    return BridgeConfig(
        wfview=_merge(WfviewConfig, raw.get("wfview", {})),
        scope=_merge(ScopeConfig, raw.get("scope", {})),
        transport=_merge(TransportConfig, raw.get("transport", {})),
        safety=_merge(SafetyConfig, raw.get("safety", {})),
        polling=_merge(PollingConfig, raw.get("polling", {})),
    )
