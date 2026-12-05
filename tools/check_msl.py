#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# Compiles the Metal code of every kernel container (rhi/kernels/ and
# test/kernels/) with Xcode's metal compiler, as Maul RHI's Metal driver
# compiles it when a container's shader is made. spirv-cross can write MSL
# that Metal refuses, and Maul RHI's container tools check only its text,
# so a container whose MSL does not compile cooks without a word and is
# refused on Metal at mvfxCreateGpu. No CI cell builds the GPU part on
# macOS; this needs no device, only Xcode, and runs in CI on a macOS
# runner (docs/operations/kernels.md, "What CI checks").
#
# A container (format 4) is "MRSC", its version, its size and a SHA-256,
# then its section count and a table of sections (kind, offset, length).
# Section 11 is the Metal map: a head of 8 bytes, then a record of 16
# bytes per entry (the offset and length of its MSL in section 12), in the
# order of the entries in NAME.json.
#
# usage: check_msl.py [NAME ...]

import concurrent.futures
import json
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDERS = (os.path.join(ROOT, "rhi", "kernels"), os.path.join(ROOT, "test", "kernels"))
VERSION = 4
METAL_MAP = 11
METAL_SOURCE = 12


def sections(data, name):
    magic, version = struct.unpack_from("<4sI", data, 0)
    if magic != b"MRSC" or version != VERSION:
        sys.exit(f"{name}: not a container of format {VERSION}")
    count = struct.unpack_from("<I", data, 48)[0]
    found = {}
    for i in range(count):
        kind, _, offset, length = struct.unpack_from("<IIQQ", data, 64 + 24 * i)
        found[kind] = data[offset:offset + length]
    return found


def entries(folder, name):
    """Each entry's name and MSL, in the container's order."""
    with open(os.path.join(folder, f"{name}.container"), "rb") as file:
        found = sections(file.read(), name)
    with open(os.path.join(folder, f"{name}.json"), encoding="utf-8") as file:
        names = [e["name"] for e in json.load(file)["entries"]]
    if METAL_MAP not in found or METAL_SOURCE not in found:
        sys.exit(f"{name}: the container has no MSL")
    source = found[METAL_SOURCE]
    out = []
    for i, entry in enumerate(names):
        offset, length = struct.unpack_from("<II", found[METAL_MAP], 8 + 16 * i)
        if offset + length > len(source):
            sys.exit(f"{name}: entry {entry}'s MSL lies past the section")
        out.append((entry, source[offset:offset + length]))
    return out


def compile_msl(work, name, entry, code):
    path = os.path.join(work, f"{name}.{entry}.metal")
    with open(path, "wb") as file:
        file.write(code)
    # Maul RHI makes its libraries with fast math off (mrhiMetalCompileOptions).
    result = subprocess.run(["xcrun", "-sdk", "macosx", "metal", "-fno-fast-math", "-c", path,
                             "-o", os.devnull], capture_output=True, text=True)
    errors = [line for line in result.stderr.splitlines() if "error:" in line]
    return name, entry, result.returncode, errors


def main():
    wanted = set(sys.argv[1:])
    kernels = sorted((f[:-len(".container")], d) for d in FOLDERS for f in os.listdir(d)
                     if f.endswith(".container"))
    unknown = wanted - {name for name, _ in kernels}
    if unknown:
        sys.exit(f"no such kernel: {' '.join(sorted(unknown))}")
    jobs = [(name, entry, code) for name, folder in kernels if not wanted or name in wanted
            for entry, code in entries(folder, name)]
    refused = 0
    with tempfile.TemporaryDirectory() as work, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        for name, entry, code, errors in pool.map(lambda j: compile_msl(work, *j), jobs):
            if code != 0:
                refused += 1
                print(f"{name}.{entry}: metal refuses its MSL")
                for line in errors[:5]:
                    print(f"  {line.split(' error: ', 1)[-1]}")
    if refused:
        sys.exit(f"{refused} of {len(jobs)} entries' MSL does not compile")
    print(f"{len(jobs)} entries' MSL compiles")


if __name__ == "__main__":
    main()
