#!/usr/bin/env python3
"""Signs one Rad Pro build the way radpro/tools/sign.py signs releases.

  python sign_radpro.py firmware.elf firmware.bin signed.bin
"""
import re, struct, sys


def crc(buffer, value=0xFFFFFFFF):  # STM32 CRC unit, fed with little-endian words
    for i in range(len(buffer)):
        value ^= buffer[(i & ~3) + (3 - i & 3)] << 24
        for _ in range(8):
            value = value << 1 if not value & 0x80000000 else (value << 1) ^ 0x104C11DB7
    return value


elf, image, out = sys.argv[1:4]
blob = open(elf, "rb").read()


def constant(name):  # the build records its memory layout as strings in the ELF
    return eval(re.search(name.encode() + rb": ([^\x00]+)\x00", blob).group(1).decode())


size = constant("FIRMWARE_SIZE")
firmware = open(image, "rb").read()
assert len(firmware) <= size - 4, "firmware too large"
signed = bytearray(firmware) + b"\xff" * (size - len(firmware))
struct.pack_into("<II", signed, 0x20, constant("STATES_BASE"), constant("STATES_SIZE"))
struct.pack_into("<I", signed, size - 4, crc(signed[:size - 4]))
open(out, "wb").write(signed)
print("signed %d bytes; states at 0x%x, size 0x%x, data log at 0x%x"
      % (size, constant("STATES_BASE"), constant("STATES_SIZE"), constant("DATALOG_BASE")))
