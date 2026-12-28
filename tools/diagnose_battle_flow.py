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
    parser.add_argument("--require-battle", action="store_true",
                        help="Require Battle framework entry and allocated line tables")
    args = parser.parse_args()
    probe = GbaProbe(args.rom, args.elf)
    try:
        chain = probe.syms["main_chain"]
        saw_battle = False
        for frame in range(1, args.frames + 1):
            probe.gba.run(1)
            raw = probe.snapshot()
            kept = probe.read_u16(chain, raw)
            framework = probe.framework_name(raw)
            if framework.startswith("battle_frame_work"):
                saw_battle = True
                tables = probe.read_u32(probe.syms["line_tables"], raw)
                if args.require_battle and not (0x02000000 <= tables < 0x02040000):
                    raise SystemExit(f"Battle line tables missing at frame {frame}: {tables:#x}")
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
        if args.require_battle and not saw_battle:
            raise SystemExit(f"No Battle framework observed in {args.frames} frames")
        print(f"Flow count stayed within 24 through {args.frames} frames.")
        if args.require_battle:
            print("Battle framework and EWRAM line tables observed. Victory/return unverified.")
        else:
            print("Battle entry and completion remain unverified.")
    finally:
        probe.close()


if __name__ == "__main__":
    main()
