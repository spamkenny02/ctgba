"""Read-only Flow integrity check for an explicitly supplied diagnostic ROM/ELF.

This detects memory corruption, not battle completion. The ROM and ELF must
come from the same build. No save state or emulated memory is modified.
"""
import argparse
import json
from pathlib import Path

from gba_probe import GbaProbe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--frames", type=int, default=440)
    args = parser.parse_args()
    probe = GbaProbe(args.rom, args.elf)
    try:
        chain = probe.syms["main_chain"]
        for frame in range(1, args.frames + 1):
            probe.gba.run(1)
            raw = probe.snapshot()
            kept = probe.read_u16(chain, raw)
            if kept > 24:
                pc, sp = probe.cpu_regs(raw)
                print(json.dumps({
                    "first_invalid_frame": frame,
                    "framework": probe.framework_name(raw),
                    "main_chain_address": hex(chain),
                    "main_chain_kept": kept,
                    "main_chain_prefix": probe.read_bytes(chain, 32, raw).hex(),
                    "battle_request_prefix": probe.read_bytes(
                        probe.syms["battle_request"], 32, raw).hex(),
                    "pc": hex(pc), "sp": hex(sp),
                }, indent=2))
                raise SystemExit(1)
        print(f"Flow count stayed within 24 through {args.frames} frames. "
              "Battle entry and completion remain unverified.")
    finally:
        probe.close()


if __name__ == "__main__":
    main()
