"""gba_probe.py: Non-invasive live engine instrumentation for ct_gba_realgame.gba.

Reads ELF symbols via arm-none-eabi-nm and inspects live GBA memory directly
from mGBA's retro_serialize() buffer (verified offsets: VRAM=0x001000,
IWRAM=0x019000, EWRAM=0x021000, CPU SP=0x000054, PC=0x00005C).
"""
import ctypes
import re
import struct
import subprocess
import sys
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
ELF = BASE / "build" / "ct_gba_realgame.elf"
ROM = BASE / "build" / "ct_gba_realgame.gba"
NM = Path(r"D:\devkitPro\devkitARM\bin\arm-none-eabi-nm.exe")

sys.path.insert(0, str(BASE / "tools"))
import headless_test as ht


class GbaProbe:
    VRAM_BASE = 0x001000
    IWRAM_BASE = 0x019000
    EWRAM_BASE = 0x021000
    REG_SP_OFF = 0x000054
    REG_PC_OFF = 0x00005C

    def __init__(self, rom_path: Path = ROM, elf_path: Path = ELF):
        self.gba = ht.HeadlessGBA(str(rom_path))
        self.gba.lib.retro_get_memory_data.restype = ctypes.c_void_p
        self.gba.lib.retro_get_memory_data.argtypes = [ctypes.c_uint]
        self.gba.lib.retro_serialize_size.restype = ctypes.c_size_t
        self.gba.lib.retro_serialize.restype = ctypes.c_bool
        self.gba.lib.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.syms, self.addr_to_sym = self._load_symbols(elf_path)
        self.state_size = self.gba.lib.retro_serialize_size()
        self._state_buf = (ctypes.c_uint8 * self.state_size)()

    @staticmethod
    def _load_symbols(elf_path: Path):
        out = subprocess.check_output([str(NM), "-n", str(elf_path)], text=True)
        syms = {}
        addr_to_sym = {}
        for line in out.splitlines():
            m = re.match(r"^([0-9a-f]+)\s+[A-Za-z]\s+(\S+)$", line.strip())
            if m:
                addr = int(m.group(1), 16)
                name = m.group(2)
                syms[name] = addr
                addr_to_sym[addr] = name
        return syms, addr_to_sym

    def snapshot(self) -> bytes:
        ok = self.gba.lib.retro_serialize(self._state_buf, self.state_size)
        if not ok:
            raise RuntimeError("retro_serialize failed")
        return bytes(self._state_buf)

    def _offset(self, addr: int) -> int:
        if 0x02000000 <= addr < 0x02040000:
            return self.EWRAM_BASE + (addr - 0x02000000)
        if 0x03000000 <= addr < 0x03008000:
            return self.IWRAM_BASE + (addr - 0x03000000)
        if 0x06000000 <= addr < 0x06018000:
            return self.VRAM_BASE + (addr - 0x06000000)
        raise ValueError(f"Unsupported address 0x{addr:08X}")

    def read_bytes(self, addr: int, size: int, raw: bytes = None) -> bytes:
        if raw is None:
            raw = self.snapshot()
        off = self._offset(addr)
        return raw[off:off + size]

    def read_u8(self, addr: int, raw: bytes = None) -> int:
        return self.read_bytes(addr, 1, raw)[0]

    def read_u16(self, addr: int, raw: bytes = None) -> int:
        return struct.unpack_from("<H", self.read_bytes(addr, 2, raw), 0)[0]

    def read_u32(self, addr: int, raw: bytes = None) -> int:
        return struct.unpack_from("<I", self.read_bytes(addr, 4, raw), 0)[0]

    def cpu_regs(self, raw: bytes = None):
        if raw is None:
            raw = self.snapshot()
        return (
            struct.unpack_from("<I", raw, self.REG_PC_OFF)[0],
            struct.unpack_from("<I", raw, self.REG_SP_OFF)[0],
        )

    def framework_name(self, raw: bytes = None) -> str:
        ptr = self.read_u32(self.syms["s_cur_framework"], raw)
        if ptr == 0:
            return "NULL(Field)"
        return self.addr_to_sym.get(ptr, f"0x{ptr:08X}")

    def close(self) -> None:
        self.gba.close()


def main() -> None:
    p = GbaProbe()
    try:
        p.gba.run(160)
        raw = p.snapshot()
        pc, sp = p.cpu_regs(raw)
        print(f"Title f=160: fw={p.framework_name(raw)}, PC=0x{pc:08X}, SP=0x{sp:08X}, restart={p.read_u8(p.syms['gba_restart_requested'], raw)}")

        p.gba.tap(ht.BTN_A, hold=6, wait=20)
        p.gba.run(500)
        raw = p.snapshot()
        pc, sp = p.cpu_regs(raw)
        print(
            f"House f=686: fw={p.framework_name(raw)}, PC=0x{pc:08X}, SP=0x{sp:08X}, "
            f"place={p.read_u16(p.syms['s_last_place'], raw)}, "
            f"dialogue_step={p.read_u8(p.syms['dialogue'], raw)}, "
            f"buttons_held=0x{p.read_u16(p.syms['buttons'], raw):04X}, "
            f"obj_count={p.read_u16(p.syms['object_count'], raw)}"
        )
    finally:
        p.close()


if __name__ == "__main__":
    main()
