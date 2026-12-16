#!/usr/bin/env python3
"""Enforces Christmas Dreams milestone binary byte budgets (M0 <= 150 KB, Final <= 1 MB)."""

import sys
from pathlib import Path


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("Usage: check_size.py <binary_path> <max_bytes>")

    bin_path = Path(sys.argv[1])
    max_bytes = int(sys.argv[2])

    if not bin_path.exists():
        raise SystemExit(f"ERROR: Binary not found: {bin_path}")

    size = bin_path.stat().st_size
    pct = (size / max_bytes) * 100.0 if max_bytes > 0 else 0.0
    headroom = max_bytes - size

    print(
        f"[BYTE BUDGET] {bin_path.name}: {size:,} bytes ({size / 1024.0:.1f} KB) / "
        f"{max_bytes:,} bytes ({max_bytes / 1024.0:.1f} KB) [{pct:.1f}%]"
    )

    if size > max_bytes:
        print(f"FAIL: Exceeded milestone budget by {-headroom:,} bytes!")
        sys.exit(1)

    print(f"PASS: {headroom:,} bytes ({headroom / 1024.0:.1f} KB) headroom remaining.")


if __name__ == "__main__":
    main()
