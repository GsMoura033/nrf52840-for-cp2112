"""Build a local application UF2 without opening or programming a device."""

import argparse
import os
from pathlib import Path
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
ENVIRONMENTS = {"bench": "nicenano_cp2112", "sim": "nicenano_cp2112_sim"}
FAMILY = 0xADA52840
APP_START = 0x26000
APP_LIMIT = 0xED000


def check_uf2(path):
    contents = path.read_bytes()
    count, remainder = divmod(len(contents), 512)
    if not count or remainder:
        raise ValueError("invalid UF2 file length")
    addresses = set()
    for index in range(count):
        offset = index * 512
        first, second, flags, address, size, block, total, family = struct.unpack_from(
            "<8I", contents, offset
        )
        (end,) = struct.unpack_from("<I", contents, offset + 508)
        if (first, second, end) != (0x0A324655, 0x9E5D5157, 0x0AB16F30):
            raise ValueError(f"invalid UF2 magic in block {index}")
        if (flags, size, block, total, family) != (0x2000, 256, index, count, FAMILY):
            raise ValueError(f"unexpected UF2 header in block {index}")
        if address % size or address < APP_START or address + size > APP_LIMIT:
            raise ValueError(f"block {index} is outside the expected application layout")
        if address in addresses:
            raise ValueError(f"duplicate address in block {index}")
        addresses.add(address)
    if min(addresses) != APP_START:
        raise ValueError(f"application must start at 0x{APP_START:X}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=ENVIRONMENTS)
    parser.add_argument("--pio", default="pio", help="PlatformIO Core executable")
    args = parser.parse_args()
    env = ENVIRONMENTS[args.mode]
    core = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
    packages = Path(os.environ.get("PLATFORMIO_PACKAGES_DIR", core / "packages"))
    converter = packages / "framework-arduinoadafruitnrf52/tools/uf2conv/uf2conv.py"
    src = ROOT / ".pio" / "build" / env / "firmware.hex"
    out = ROOT / "dist" / f"nice-nano-cp2112-{args.mode}.uf2"
    temporary = out.with_suffix(".uf2.tmp")
    subprocess.run([args.pio, "run", "-e", env], cwd=ROOT, check=True)
    out.parent.mkdir(exist_ok=True)
    try:
        subprocess.run(
            [sys.executable, str(converter), "-c", "-f", hex(FAMILY), "-o", str(temporary), str(src)],
            cwd=ROOT, check=True,
        )
        check_uf2(temporary)
        temporary.replace(out)
    finally:
        temporary.unlink(missing_ok=True)
    print(f"Validated UF2: {out}")


if __name__ == "__main__":
    main()
