#!/usr/bin/env python3
"""Assemble a bootable raw disk image for XTXOS."""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")

KERNEL_LBA = 32
STAGE2_SECTORS = 16
IMAGE_SIZE = 8 * 1024 * 1024


def read(name):
    with open(os.path.join(BUILD, name), "rb") as f:
        return f.read()


def main():
    boot = read("boot.bin")
    stage2 = read("stage2.bin")
    kernel = read("kernel.bin")

    if len(boot) != 512:
        sys.exit(f"boot.bin must be 512 bytes, got {len(boot)}")
    if len(stage2) > STAGE2_SECTORS * 512:
        sys.exit(f"stage2.bin too large: {len(stage2)} > {STAGE2_SECTORS * 512}")

    off = KERNEL_LBA * 512
    if off + len(kernel) > IMAGE_SIZE:
        sys.exit("kernel does not fit in image")

    img = bytearray(IMAGE_SIZE)
    img[0:512] = boot
    img[512:512 + len(stage2)] = stage2
    img[off:off + len(kernel)] = kernel

    out = os.path.join(BUILD, "xtxos.img")
    with open(out, "wb") as f:
        f.write(img)

    print(f"xtxos.img: boot={len(boot)}B stage2={len(stage2)}B "
          f"kernel={len(kernel)}B ({len(kernel)//512 + (1 if len(kernel) % 512 else 0)} sectors)")


if __name__ == "__main__":
    main()
