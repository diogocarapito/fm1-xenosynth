#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make build/gen (tables, fonts, icons, samples) without JieLi's toolchain or SDK.

The browser emulator (web/emu) and the host tests need only build/gen; ./build.sh makes it too, but
also needs the toolchain and the SDK for the firmware itself.

    python3 tools/xen/gen.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import build  # noqa: E402  (tools/build.py)

if __name__ == "__main__":
    if not (ROOT / "firmware" / "engines" / "src" / "felucca_engine.h").exists():
        sys.exit("gen: firmware/engines is empty (git submodule update --init)")
    build.generate()
    print(f"gen: {ROOT / 'build' / 'gen'}")
