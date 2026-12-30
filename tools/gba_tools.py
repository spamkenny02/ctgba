"""Resolve devkitPro and libretro paths on Windows and Linux."""
import os
from pathlib import Path
import shutil

ROOT = Path(os.getenv("DEVKITPRO", r"D:\devkitPro" if os.name == "nt" else "/opt/devkitpro"))
ARM = Path(os.getenv("DEVKITARM", ROOT / "devkitARM"))
LIBTONC = Path(os.getenv("LIBTONC", ROOT / "libtonc"))


def tool(name):
    directory = ROOT / "tools" if name == "gbafix" else ARM
    candidate = directory / "bin" / (name + (".exe" if os.name == "nt" else ""))
    return candidate if candidate.is_file() else Path(shutil.which(name) or candidate)


def core(name):
    suffix = ".dll" if os.name == "nt" else ".so"
    filename = name + "_libretro" + suffix
    local = Path(__file__).resolve().parents[1] / "build" / "emu" / filename
    default = local if local.exists() or os.name == "nt" else Path("/usr/lib/libretro") / filename
    return Path(os.getenv(name.upper() + "_LIBRETRO", default))
