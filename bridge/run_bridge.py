"""Entrypoint to run RotaRadioControl Windows Bridge."""

from __future__ import annotations

import argparse
import asyncio
import logging

from rotaradio_bridge.main import run_forever


def main() -> None:
    parser = argparse.ArgumentParser(description="RotaRadioControl Bridge for wfview")
    parser.add_argument("-c", "--config", default=None, help="Path to config.toml")
    parser.add_argument("-v", "--verbose", action="store_true", help="Enable debug logging")
    args = parser.parse_args()

    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
    )

    try:
        asyncio.run(run_forever(args.config))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
