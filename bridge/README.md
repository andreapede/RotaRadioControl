# RotaRadioControl — Windows Bridge

Python `asyncio` service bridging a local **`wfview`** client (Windows) and the **CrowPanel 2.1" ESP32-S3 Rotary Display** over **USB Serial (priority)** or **Wi-Fi TCP (fallback)**.

## Quick Start

1. Install dependency (Python 3.11+):
   ```powershell
   pip install -r requirements.txt
   ```
2. Probe COM ports and `wfview`:
   ```powershell
   python probe_wfview.py
   # With Virtual Serial CI-V (e.g. com0com COM10 <-> COM11):
   python probe_wfview.py --civ COM11
   ```
3. Configure `config.toml` (or create `config.local.toml`, which is git-ignored) and run:
   ```powershell
   python run_bridge.py
   ```

## wfview Setup (Icom IC-7300)

- **Full Mode (Control + Live Waterfall):**
  1. Create a virtual COM pair with `com0com` (e.g., `COM10 ↔ COM11`).
  2. In `wfview` → **Settings → External Control**, assign **Virtual Serial Port** to `COM10` (`115200` baud) and enable waterfall forwarding.
  3. Set `backend = "civ"` and `civ_port = "COM11"` in `config.toml`.
- **Lite Mode (Control without Waterfall):**
  1. In `wfview` → **Settings → External Control**, enable **RigCtld** on `127.0.0.1:4533`.
  2. Set `backend = "rigctld"` in `config.toml`.
