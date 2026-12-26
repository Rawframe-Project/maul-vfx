#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# Builds the GPU part's kernel containers offline: naga compiles each
# rhi/kernels/NAME.wgsl (and each test-only one, test/kernels/NAME.wgsl) to
# SPIR-V, spirv-val checks it for Vulkan 1.3, and
# Maul RHI's tools cross it to DXIL (spirv-cross and dxc) and Metal
# (spirv-cross) and write the container with the WGSL beside it, which
# lands in NAME.container beside it, its bindings described by
# NAME.json. A line "// include: PATH.wgsl" in a kernel is replaced by
# rhi/kernels/PATH.wgsl before naga reads it, a file once, and the
# container carries the result: shared/ holds what several kernels splice
# (functions with no bindings), a kernel's own directory (sim/) the parts
# only it splices, cut at its top-level declarations.
# WGSL is the kernels' one source (the GPU path's decision on shaders).
# CI runs none of these tools; the containers are committed, and this
# script is run again whenever a kernel changes, with naga, spirv-val,
# spirv-opt, spirv-link, spirv-cross and dxc on the path. The build writes
# each container into the C array it compiles (cmake/KernelContainer.cmake).
#
# Each directory of containers has a stamp, containers.stamp: the Maul RHI
# release whose tools cooked them, the flags its DXC compiles passed, and
# each container's SHA-256. The container format has no place for them,
# and DXIL compiled without -Gis cannot be told apart by its bytes: DXC
# without it marks every float operation fast and folds the math, so
# D3D12 would compute other than the kernels' source and the other APIs.
# This refuses to cook with a Maul RHI tree other than the release
# cmake/Rhi.cmake pins, or one whose mrhi_dxil.py passes no -Gis, and to
# cook some kernels only where the stamp names another release or other
# flags, so that a move of Maul RHI cooks every kernel again.
#
# With --check it needs none of the tools: each committed container must
# carry a fresh splice of its kernel's sources, byte for byte, so a part
# or shared file edited without a rebuild fails the gate and CI. It also
# refuses a stamp of another release than the pin, or without -Gis, a
# container that is missing, not in its stamp or not the bytes stamped,
# and a stamped name no kernel gives.
#
# Metal's compiler fuses a multiply and an add into one rounding unless it
# is told not to, even with fast math off (Maul RHI compiles the MSL in
# Metal's safe math mode), where SPIR-V, DXIL (with -Gis) and the core
# round each. Maul RHI's tools/mrhi_msl.py therefore opens every entry's
# MSL by turning contraction off (from 0.38.2), and --check refuses a
# container with an entry whose MSL lacks that line.
#
# usage: gen_kernels.py <a Maul RHI source tree, for its tools/> [NAME ...]
#        gen_kernels.py --check

import ast
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KERNELS = os.path.join(ROOT, "rhi", "kernels")
TEST_KERNELS = os.path.join(ROOT, "test", "kernels")
INCLUDE = "// include: "
STAMP = "containers.stamp"
NO_CONTRACTION = "#pragma clang fp contract(off)\n"


def folder(name):
    """The directory a kernel's sources are in: the part's, or the tests'."""
    tested = os.path.join(TEST_KERNELS, f"{name}.wgsl")
    return TEST_KERNELS if os.path.exists(tested) else KERNELS


def run(*command):
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"{command[0]} failed:\n{result.stdout}{result.stderr}")


def spliced(path, seen):
    """A kernel's WGSL with each included file in place of its line, a file
    once."""
    lines = []
    with open(path, encoding="utf-8") as file:
        for line in file.read().split("\n"):
            if not line.startswith(INCLUDE):
                lines.append(line)
                continue
            name = line[len(INCLUDE):].strip()
            if name in seen:
                sys.exit(f"{path}: {name} included twice")
            seen.add(name)
            lines.append(spliced(os.path.join(KERNELS, name), seen).rstrip("\n"))
    return "\n".join(lines)


# SPIR-V lets a driver fuse a multiply and an add into one rounding unless
# the instruction carries NoContraction, and naga marks none: NVIDIA's
# Vulkan driver on an RTX 5080 fused a gas's lift (#393). So every float
# arithmetic result of the SPIR-V the container carries, and of the one
# DXIL is crossed from, is decorated NoContraction (spirv-cross writes
# HLSL's precise for it). The stamp records the pass, and --check refuses
# one without it.
SPIRV_MAGIC = 0x07230203
DECORATE = 71
NO_CONTRACTION_DECORATION = 42
# OpFNegate, OpFAdd, OpFSub, OpFMul, OpFDiv, OpFRem, OpFMod, the vector and
# matrix products and OpDot: each has its result id in its third word.
ARITHMETIC = {127, 129, 131, 133, 136, 140, 141, 142, 143, 144, 145, 146, 147, 148}
# What may come before the types: the capabilities, extensions, imports,
# memory model, entry points and execution modes, the debug instructions
# and the annotations, in that order; decorations join the annotations.
HEADER = {2, 3, 4, 5, 6, 7, 8, 10, 11, 14, 15, 16, 17, 71, 72, 73, 74, 75, 317, 330, 331, 332,
          5632, 5633}

# Nor does Vulkan round a division or a square root correctly, and
# NVIDIA's driver leaves many a unit in the last place off (#429). Where
# such a unit decides something, a kernel says so in a line
#   // exact: NAME, NAME
# or "// exact: every function", and in the same two forms each float
# division and Sqrt of those functions is a call of the exact ones in
# shared/device_exact.wgsl. Only there: each call is some forty
# instructions more, and a driver compiles every one in its place. The
# stamp records that file's digest.
EXACT = "// exact: "

# NVIDIA's and AMD's Vulkan drivers run a kernel's function calls as calls: a
# frame of cloth took an RTX 5080 29 ms with Vulkan and 2.8 with Direct3D 12
# (#472).
# A line
#   // inline: NAME, NAME
# in a kernel names entry points whose calls Maul RHI's tools/mrhi_inline.py
# puts in their place in the module Vulkan gets, and out of whose loops, where
# they surely end, it takes the counter naga adds. DXC and Metal's compiler
# inline themselves. Only what gains is named: other entries got slower, each
# named one carries its own copy of all it calls, and AMD's driver takes up to
# five times as long to compile it.
INLINE = "// inline: "
EVERY = "every function"
EXACT_SOURCE = os.path.join(KERNELS, "shared", "device_exact.wgsl")
QUOTIENT, ROOT_OF = "deviceQuotient", "deviceRoot"
# The debug instructions naga -g writes, whose names the pass reads and
# then leaves out: OpSourceContinued, OpSource, OpSourceExtension, OpName,
# OpMemberName, OpString, OpLine, OpNoLine, OpModuleProcessed.
DEBUG = {2, 3, 4, 5, 6, 7, 8, 317, 330}
OP_NAME, EXT_INST_IMPORT, EXT_INST, TYPE_FLOAT, TYPE_VECTOR = 5, 11, 12, 22, 23
CONSTANT, CONSTANT_COMPOSITE, FUNCTION, FUNCTION_CALL = 43, 44, 54, 57
CONSTRUCT, EXTRACT, DIVIDE, GLSL_SQRT = 80, 81, 136, 31


def spirv_pass():
    """What the stamps record of the passes over the SPIR-V."""
    with open(EXACT_SOURCE, "rb") as file:
        digest = hashlib.sha256(file.read()).hexdigest()
    return f"no-contraction,exact:{digest[:16]},layouts,inline"


def named(text, mark):
    """The names the lines of a kernel's text that start with mark list."""
    return {word.strip() for line in text.split("\n") if line.startswith(mark)
            for word in line[len(mark):].split(",")}


def inlined_entries(name, text):
    """The entry points a kernel's text wants without calls."""
    wanted = sorted(named(text, INLINE))
    missing = [word for word in wanted
               if not re.search(rf"^@compute [^\n]*\nfn {word}\(", text, re.M)]
    if missing:
        sys.exit(f"{name}.wgsl wants entry points inlined it does not have: {', '.join(missing)}")
    return wanted


def exact_functions(name, text):
    """The functions a kernel's text wants exact: a set of names, EVERY,
    or none."""
    wanted = named(text, EXACT)
    if EVERY in wanted:
        return EVERY
    missing = [word for word in sorted(wanted) if not re.search(rf"^fn {word}\(", text, re.M)]
    if missing:
        sys.exit(f"{name}.wgsl wants exact functions it does not have: {', '.join(missing)}")
    return wanted


def instructions_of(words):
    """A module's instructions after its header: each one's opcode and its
    words."""
    out, at = [], 5
    while at < len(words):
        count = words[at] >> 16
        if count == 0 or at + count > len(words):
            sys.exit("naga wrote a SPIR-V instruction past the module's end")
        out.append((words[at] & 0xFFFF, words[at:at + count]))
        at += count
    return out


def exact_divisions(name, data, wanted):
    """A SPIR-V module with its debug instructions, compiled behind
    device_exact.wgsl: without them, and with every float division and Sqrt
    of the wanted functions a call of that file's, a vector's a call for
    each component. A division by a power of two is exact as it is."""
    words = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
    module = instructions_of(words)
    names = {i[1]: b"".join(w.to_bytes(4, "little") for w in i[2:]).split(b"\0")[0].decode()
             for op, i in module if op == OP_NAME}
    functions = {names.get(i[2]): i[2] for op, i in module if op == FUNCTION}
    floats = {i[1] for op, i in module if op == TYPE_FLOAT and i[2] == 32}
    vectors = {i[1]: i[3] for op, i in module if op == TYPE_VECTOR and i[2] in floats}
    glsl = {i[1] for op, i in module if op == EXT_INST_IMPORT}
    powers = {i[2] for op, i in module
              if op == CONSTANT and i[1] in floats and i[3] & 0x007FFFFF == 0}
    powers |= {i[2] for op, i in module if op == CONSTANT_COMPOSITE and powers.issuperset(i[3:])}
    lost = {QUOTIENT, ROOT_OF} | (set() if wanted == EVERY else wanted)
    lost -= set(functions)
    if lost:
        sys.exit(f"{name}: naga's SPIR-V names no function {', '.join(sorted(lost))}")
    out, bound, inside = words[:5], words[3], None
    for op, i in module:
        if op in DEBUG:
            continue
        inside = names.get(i[2]) if op == FUNCTION else inside
        chosen = (inside not in (None, QUOTIENT, ROOT_OF) and
                  (wanted == EVERY or inside in wanted))
        divides = chosen and op == DIVIDE and i[4] not in powers
        roots = chosen and op == EXT_INST and i[3] in glsl and i[4] == GLSL_SQRT
        if not (divides or roots):
            out += i
            continue
        called = functions[QUOTIENT if divides else ROOT_OF]
        given = i[3:5] if divides else i[5:6]
        if i[1] in floats:
            out += [(4 + len(given)) << 16 | FUNCTION_CALL, i[1], i[2], called, *given]
            continue
        scalar, parts = next(iter(floats)), []
        for component in range(vectors[i[1]]):
            taken = []
            for value in given:
                out += [5 << 16 | EXTRACT, scalar, bound, value, component]
                taken.append(bound)
                bound += 1
            out += [(4 + len(taken)) << 16 | FUNCTION_CALL, scalar, bound, called, *taken]
            parts.append(bound)
            bound += 1
        out += [(3 + len(parts)) << 16 | CONSTRUCT, i[1], i[2], *parts]
    out[3] = bound
    return b"".join(word.to_bytes(4, "little") for word in out)


def no_contraction(data):
    """A SPIR-V module with every float arithmetic result decorated
    NoContraction."""
    if len(data) % 4 != 0 or len(data) < 20:
        sys.exit("naga wrote no SPIR-V module")
    words = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
    if words[0] != SPIRV_MAGIC:
        sys.exit("naga wrote no little-endian SPIR-V module")
    at, end, decorated, results = 5, 5, set(), []
    in_header = True
    while at < len(words):
        count, opcode = words[at] >> 16, words[at] & 0xFFFF
        if count == 0 or at + count > len(words):
            sys.exit("naga wrote a SPIR-V instruction past the module's end")
        if in_header and opcode in HEADER:
            end = at + count
        else:
            in_header = False
        if opcode == DECORATE and count >= 3 and words[at + 2] == NO_CONTRACTION_DECORATION:
            decorated.add(words[at + 1])
        if opcode in ARITHMETIC:
            results.append(words[at + 2])
        at += count
    added = [word for result in results if result not in decorated
             for word in ((3 << 16) | DECORATE, result, NO_CONTRACTION_DECORATION)]
    words[end:end] = added
    return b"".join(word.to_bytes(4, "little") for word in words)


def without_layouts(tools, path):
    """The path of a module without the strides naga gives workgroup arrays,
    which Vulkan forbids there and the pinned spirv-val refuses, checked."""
    if tools not in sys.path:
        sys.path.insert(0, tools)
    import spirv_layouts  # Maul RHI's, from the tree given.
    with open(path, "rb") as file:
        data = spirv_layouts.drop_workgroup_layouts(file.read())
    mended = f"{path[:-4]}.mended.spv"
    with open(mended, "wb") as file:
        file.write(data)
    run("spirv-val", "--target-env", "vulkan1.3", mended)
    return mended


def build(work, tools, name):
    source = os.path.join(work, f"{name}.wgsl")
    text = spliced(os.path.join(folder(name), f"{name}.wgsl"), set())
    with open(source, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)
    module = os.path.join(work, f"{name}.spv")
    precise = os.path.join(work, f"{name}.precise.spv")
    # Restrict holds every index into an array, a buffer or a texture in
    # range, so a kernel's result is defined for any input on every driver.
    run("naga", "--index-bounds-check-policy", "Restrict", source, module)
    with open(module, "rb") as file:
        words = file.read()
    wanted = exact_functions(name, text)
    if wanted:
        exact = os.path.join(work, f"{name}.exact.wgsl")
        with open(EXACT_SOURCE, encoding="utf-8") as file:
            behind = file.read()
        with open(exact, "w", encoding="utf-8", newline="\n") as file:
            file.write(behind + text)
        run("naga", "-g", "--index-bounds-check-policy", "Restrict", exact, precise)
        with open(precise, "rb") as file:
            words = exact_divisions(name, file.read(), wanted)
    words = no_contraction(words)
    with open(precise, "wb") as file:
        file.write(words)
    without_layouts(tools, module)
    vulkan = without_layouts(tools, precise)
    reflection = os.path.join(folder(name), f"{name}.json")
    dxil = os.path.join(work, "dxil")
    msl = os.path.join(work, "msl")
    run(sys.executable, os.path.join(tools, "mrhi_dxil.py"), precise, reflection, dxil)
    # The MSL comes from naga's module as it is: its pragma already turns
    # contraction off, and spirv-cross writes a NoContraction multiply as
    # fma(a, b, 0), which gives +0 where the product is -0.
    run(sys.executable, os.path.join(tools, "mrhi_msl.py"), module, reflection, msl)
    entries = inlined_entries(name, text)
    if entries:
        mended, linked = vulkan, os.path.join(work, f"{name}.linked.spv")
        vulkan = os.path.join(work, f"{name}.inline.spv")
        run(sys.executable, os.path.join(tools, "mrhi_inline.py"),
            *(word for entry in entries for word in ("--entry", entry)),
            "--drop-loop-counters", mended, linked)
        # The inlining leaves thousands of blocks one after another; joined,
        # and with the counters gone, NVIDIA's driver takes cloth 2.7 ms a
        # frame where either alone leaves it at 4.6.
        run("spirv-opt", "--target-env=vulkan1.3", "--merge-blocks", linked, "-o", vulkan)
        run("spirv-val", "--target-env", "vulkan1.3", vulkan)
    container = os.path.join(work, f"{name}.mrsc")
    run(sys.executable, os.path.join(tools, "mrhi_container.py"), "--dxil", dxil, "--msl", msl,
        vulkan, source, reflection, container)
    with open(container, "rb") as file:
        return file.read()


def kernel_names():
    return sorted(f[:-5] for d in (KERNELS, TEST_KERNELS) for f in os.listdir(d)
                  if f.endswith(".wgsl"))


def pinned_release():
    """The Maul RHI release the build takes (cmake/Rhi.cmake)."""
    with open(os.path.join(ROOT, "cmake", "Rhi.cmake"), encoding="utf-8") as file:
        found = re.search(r"^set\(MAUL_VFX_RHI_VERSION (\S+)\)$", file.read(), re.M)
    if found is None:
        sys.exit("cmake/Rhi.cmake sets no MAUL_VFX_RHI_VERSION")
    return found.group(1)


def tree_release(tree):
    """A Maul RHI tree's release, from its version macros."""
    with open(os.path.join(tree, "include", "maul-rhi", "base.h"), encoding="utf-8") as file:
        text = file.read()
    parts = [re.search(rf"^#define MRHI_VERSION_{part} (\d+)$", text, re.M)
             for part in ("MAJOR", "MINOR", "PATCH")]
    return ".".join(part.group(1) for part in parts) if all(parts) else None


def dxc_flags(tree):
    """The DXC_FLAGS a Maul RHI tree's mrhi_dxil.py assigns, read from its
    source without running it; None when it assigns no tuple of strings."""
    with open(os.path.join(tree, "tools", "mrhi_dxil.py"), encoding="utf-8") as file:
        module = ast.parse(file.read())
    for node in module.body:
        if (isinstance(node, ast.Assign) and len(node.targets) == 1 and
                isinstance(node.targets[0], ast.Name) and node.targets[0].id == "DXC_FLAGS"):
            try:
                flags = ast.literal_eval(node.value)
            except ValueError:
                return None
            if isinstance(flags, tuple) and all(isinstance(flag, str) for flag in flags):
                return flags
            return None
    return None


def directories():
    """Each directory of containers and the kernels whose containers it
    holds."""
    held = {KERNELS: [], TEST_KERNELS: []}
    for name in kernel_names():
        held[folder(name)].append(name)
    return held


def read_stamp(directory):
    """A stamp's release, its DXC flags (a string), its SPIR-V pass and
    each container's SHA-256 by kernel name; None when it is missing."""
    path = os.path.join(directory, STAMP)
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8") as file:
        text = file.read()
    release = re.search(r"^maul-rhi (\S+)$", text, re.M)
    flags = re.search(r"^dxc-flags (.*)$", text, re.M)
    spirv = re.search(r"^spirv-pass (\S+)$", text, re.M)
    return (release.group(1) if release else None, flags.group(1) if flags else None,
            spirv.group(1) if spirv else None,
            dict(re.findall(r"^container (\S+) ([0-9a-f]{64})$", text, re.M)))


def write_stamp(directory, names, cooked, release, flags):
    """Writes a directory's stamp: the digests of the containers cooked
    now, and for the others the ones the old stamp holds, so a cook by name
    vouches for no container it did not make; one the old stamp lacks is
    left out, and --check refuses it."""
    old = read_stamp(directory)
    kept = old[3] if old is not None else {}
    lines = [
        "# Written by tools/gen_kernels.py and read by its --check: the Maul RHI",
        "# release whose tools cooked these containers, the flags its DXC",
        "# compiles passed, the pass run on naga's SPIR-V and each",
        "# container's SHA-256.",
        f"maul-rhi {release}",
        f"dxc-flags {' '.join(flags)}",
        f"spirv-pass {spirv_pass()}",
    ]
    for name in sorted(names):
        data = committed(name) if name in cooked else None
        digest = hashlib.sha256(data).hexdigest() if data is not None else kept.get(name)
        if digest is not None:
            lines.append(f"container {name} {digest}")
    with open(os.path.join(directory, STAMP), "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(lines) + "\n")


def stamp_problems():
    """What in the containers no longer matches their stamps."""
    found = []
    release = pinned_release()
    for directory, names in directories().items():
        shown = os.path.relpath(os.path.join(directory, STAMP), ROOT)
        stamp = read_stamp(directory)
        if stamp is None:
            found.append(f"{shown}: missing")
            continue
        stamped, flags, spirv, hashes = stamp
        if stamped != release:
            found.append(f"{shown}: cooked with Maul RHI {stamped or 'of no release'}, "
                         f"cmake/Rhi.cmake pins {release}")
        if flags is None or "-Gis" not in flags.split():
            found.append(f"{shown}: its DXIL was compiled without -Gis")
        if spirv != spirv_pass():
            found.append(f"{shown}: its SPIR-V had other passes than {spirv_pass()}")
        for name in names:
            data = committed(name)
            if data is None:
                found.append(f"{name}.container: missing")
            elif name not in hashes:
                found.append(f"{name}.container: not in {shown}")
            elif hashes[name] != hashlib.sha256(data).hexdigest():
                found.append(f"{name}.container: not the bytes {shown} names")
        for name in sorted(set(hashes) - set(names)):
            found.append(f"{shown}: names {name}, which no kernel gives")
    return found


def committed(name):
    """The bytes of a kernel's committed container."""
    path = os.path.join(folder(name), f"{name}.container")
    if not os.path.exists(path):
        return None
    with open(path, "rb") as file:
        return file.read()


# WGSL the crossing tools break on though naga takes it: spirv-cross
# 2021.01.15 (Vulkan SDK 1.3.239, as Debian and Ubuntu ship it) writes an
# OpAtomicStore in a branch or a called function as an InterlockedExchange
# into a result it never declares, which dxc refuses, so kernels store an
# atomic by `_ = atomicExchange(&a, v);`. The check refuses the word, as
# CI runs no dxc; it goes when the pinned spirv-cross writes it right.
REFUSED = {"atomicStore": "write `_ = atomicExchange(&a, v);` (spirv-cross 2021.01.15's HLSL)"}

# Vector built-ins Metal rounds otherwise than their written forms, though
# contraction is off and its functions are precise (#393): its cross was
# apart from the written one on about one normal input in six, and the
# frames of box pairs it turned in 984 of 1000. The kernels write them out
# (shared/vector.wgsl), and inverseSqrt as a division by sqrt, which
# Metal's precise functions round correctly.
BUILT_IN_CALL = re.compile(r"\b(cross|dot|length|normalize|distance|mix|inverseSqrt)\(")
BUILT_IN_INSTEAD = ("write it out as shared/vector.wgsl does (dot3, dot4, cross3, "
                    "sqrt(dot3(v, v)), v / sqrt(...))")

# A workgroupUniformLoad whose read SPIRV-Cross moved behind both of its
# barriers, where another invocation may have stored the next value. Only this
# form is looked for; the stamp holds the others, by the release it names.
LATE_LOAD = re.compile(rb"threadgroup_barrier\([^;]*\);\s*threadgroup_barrier\([^;]*\);\s*"
                       rb"return _\d+;")


def check():
    stale = []
    for name in kernel_names():
        data = committed(name)
        text = spliced(os.path.join(folder(name), f"{name}.wgsl"), set())
        for word, instead in REFUSED.items():
            if word in text:
                sys.exit(f"{name}.wgsl uses {word}: {instead}")
        called = BUILT_IN_CALL.search(text)
        if called:
            sys.exit(f"{name}.wgsl calls {called.group(1)}: {BUILT_IN_INSTEAD}")
        exact_functions(name, text)
        inlined_entries(name, text)
        if data is None or text.encode("utf-8") not in data:
            stale.append(name)
            continue
        with open(os.path.join(folder(name), f"{name}.json"), encoding="utf-8") as file:
            entries = len(json.load(file)["entries"])
        if data.count(NO_CONTRACTION.encode("utf-8")) != entries:
            sys.exit(f"{name}.container: an entry's MSL leaves contraction on (cook it with "
                     "Maul RHI 0.38.2 or later)")
        if LATE_LOAD.search(data):
            sys.exit(f"{name}.container: an MSL function returns a workgroup variable it reads "
                     "behind both barriers (cook it with Maul RHI 0.41.1 or later)")
    if stale:
        sys.exit(f"stale kernel containers (run gen_kernels.py): {' '.join(stale)}")
    found = stamp_problems()
    if found:
        sys.exit("kernel containers their stamps do not vouch for (run gen_kernels.py "
                 "with the pinned Maul RHI):\n  " + "\n  ".join(found))


def main():
    if sys.argv[1:] == ["--check"]:
        check()
        return
    if len(sys.argv) < 2:
        sys.exit("usage: gen_kernels.py <a Maul RHI source tree> [NAME ...]")
    tree = os.path.abspath(sys.argv[1])
    tools = os.path.join(tree, "tools")
    release = tree_release(tree)
    if release != pinned_release():
        sys.exit(f"{tree} is Maul RHI {release or 'of no release'}; cmake/Rhi.cmake pins "
                 f"{pinned_release()}")
    flags = dxc_flags(tree)
    if flags is None or "-Gis" not in flags:
        sys.exit(f"{tools}/mrhi_dxil.py compiles DXIL without -Gis: D3D12 would fold the float "
                 "math the other APIs keep")
    names = sys.argv[2:] or kernel_names()
    for directory in directories():
        stamp = read_stamp(directory)
        if sys.argv[2:] and (stamp is None or
                             stamp[:3] != (release, " ".join(flags), spirv_pass())):
            sys.exit(f"{os.path.relpath(os.path.join(directory, STAMP), ROOT)} names another "
                     "Maul RHI release, other DXC flags or no SPIR-V pass: cook every kernel")
    for name in names:
        with tempfile.TemporaryDirectory() as work:
            data = build(work, tools, name)
        path = os.path.join(folder(name), f"{name}.container")
        with open(path, "wb") as file:
            file.write(data)
        print(f"{os.path.relpath(path, ROOT)}: {len(data)} bytes")
    for directory, held in directories().items():
        write_stamp(directory, held, set(names), release, flags)


if __name__ == "__main__":
    main()
