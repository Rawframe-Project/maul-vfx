#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# Prints what a Vulkan driver says of a kernel's pipelines: on NVIDIA the
# registers a thread holds and the size of the code, with the seconds the
# compile took. The registers decide how many threads run at once, so a
# kernel that needs more of them is slower even where the code that needs
# them never runs, and this shows it without a timing
# (docs/operations/kernels.md, "Registers").
#
# It compiles and runs nothing on the device, and needs only Python, a
# Vulkan 1.3 driver and VK_KHR_pipeline_executable_properties, whose
# numbers each driver chooses itself. A pipeline is made without a cache,
# as at a first start.
#
# usage: kernel_registers.py DEVICE KERNEL [ENTRY ...]
#   DEVICE  a part of the device's name, such as 5080
#   KERNEL  a kernel's name (sim), a container or a SPIR-V module
#   ENTRY   entry points; without one, all of them

import ctypes
import os
import struct
import sys
import time
from ctypes import POINTER, byref, c_char, c_char_p, c_double, c_int32, c_size_t
from ctypes import c_uint32, c_uint64, c_void_p

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXTENSION = b"VK_KHR_pipeline_executable_properties"
VULKAN_1_3 = 1 << 22 | 3 << 12
COMPUTE = 0x20
CAPTURE_STATISTICS = 0x8
# A container's section of SPIR-V.
SPIRV_SECTION = 8
# SPIR-V's opcodes, decorations and storage classes the layout needs.
OP_ENTRY_POINT, OP_IMAGE, OP_SAMPLER, OP_POINTER = 15, 25, 26, 32
OP_VARIABLE, OP_DECORATE = 59, 71
BINDING, DESCRIPTOR_SET = 33, 34
UNIFORM, PUSH_CONSTANT = 2, 9
# Vulkan's descriptor types.
SAMPLER, SAMPLED_IMAGE, STORAGE_IMAGE, UNIFORM_BUFFER, STORAGE_BUFFER = 0, 2, 3, 6, 7


def record(name, *fields):
    """A Vulkan struct that starts with its type and its chain."""
    fields = [("sType", c_int32), ("pNext", c_void_p), *fields]
    return type(name, (ctypes.Structure,), {"_fields_": fields})


def plain(name, *fields):
    return type(name, (ctypes.Structure,), {"_fields_": list(fields)})


ApplicationInfo = record("ApplicationInfo", ("name", c_char_p), ("version", c_uint32),
                         ("engine", c_char_p), ("engineVersion", c_uint32), ("api", c_uint32))
InstanceInfo = record("InstanceInfo", ("flags", c_uint32), ("app", c_void_p),
                      ("layerCount", c_uint32), ("layers", c_void_p),
                      ("extensionCount", c_uint32), ("extensions", c_void_p))
QueueInfo = record("QueueInfo", ("flags", c_uint32), ("family", c_uint32), ("count", c_uint32),
                   ("priorities", c_void_p))
DeviceInfo = record("DeviceInfo", ("flags", c_uint32), ("queueCount", c_uint32),
                    ("queues", c_void_p), ("layerCount", c_uint32), ("layers", c_void_p),
                    ("extensionCount", c_uint32), ("extensions", POINTER(c_char_p)),
                    ("features", c_void_p))
Binding = plain("Binding", ("binding", c_uint32), ("type", c_int32), ("count", c_uint32),
                ("stages", c_uint32), ("samplers", c_void_p))
SetLayoutInfo = record("SetLayoutInfo", ("flags", c_uint32), ("count", c_uint32),
                       ("bindings", c_void_p))
PushRange = plain("PushRange", ("stages", c_uint32), ("offset", c_uint32), ("size", c_uint32))
LayoutInfo = record("LayoutInfo", ("flags", c_uint32), ("setCount", c_uint32), ("sets", c_void_p),
                    ("rangeCount", c_uint32), ("ranges", c_void_p))
ModuleInfo = record("ModuleInfo", ("flags", c_uint32), ("size", c_size_t), ("code", c_char_p))
StageInfo = record("StageInfo", ("flags", c_uint32), ("stage", c_uint32), ("module", c_uint64),
                   ("name", c_char_p), ("constants", c_void_p))
PipelineCreateInfo = record("PipelineCreateInfo", ("flags", c_uint32), ("stage", StageInfo),
                            ("layout", c_uint64), ("base", c_uint64), ("baseIndex", c_int32))
PipelineInfo = record("PipelineInfo", ("pipeline", c_uint64))
ExecutableInfo = record("ExecutableInfo", ("pipeline", c_uint64), ("index", c_uint32))
Statistic = record("Statistic", ("name", c_char * 256), ("description", c_char * 256),
                   ("format", c_int32), ("value", c_uint64))

# The features a device is made with, all it has: each struct's type and
# how many flags it holds, for 1.1, 1.2, 1.3 and the extension's.
FEATURES = [(1000059000, 55), (49, 12), (51, 47), (53, 15), (1000269000, 1)]
# Those whose first flag is a robust access, of buffers and of images. Maul
# RHI leaves both off, and a driver compiles other code with them.
ROBUST = (1000059000, 53)


def spirv_of(path):
    """The SPIR-V of a kernel's name, a container or a module."""
    if not os.path.exists(path):
        path = os.path.join(ROOT, "rhi", "kernels", f"{path}.container")
    with open(path, "rb") as file:
        data = file.read()
    if data[:4] != b"MRSC":
        return data
    for at in range(64, 64 + 24 * struct.unpack_from("<I", data, 48)[0], 24):
        kind, _, offset, size = struct.unpack_from("<IIQQ", data, at)
        if kind == SPIRV_SECTION:
            return data[offset:offset + size]
    sys.exit(f"{path} holds no SPIR-V")


def interface_of(code):
    """A module's entry points, its descriptors by set and binding, and
    whether it has push constants."""
    words = struct.unpack(f"<{len(code) // 4}I", code)
    entries, sets, bindings, types, pointers, variables = [], {}, {}, {}, {}, []
    at = 5
    while at < len(words):
        op, count = words[at] & 0xFFFF, words[at] >> 16
        i = words[at:at + count]
        if op == OP_ENTRY_POINT:
            entries.append(struct.pack(f"<{count - 3}I", *i[3:]).split(b"\0")[0].decode())
        elif op == OP_DECORATE and i[2] in (BINDING, DESCRIPTOR_SET):
            (bindings if i[2] == BINDING else sets)[i[1]] = i[3]
        elif op == OP_SAMPLER:
            types[i[1]] = SAMPLER
        elif op == OP_IMAGE:
            types[i[1]] = STORAGE_IMAGE if i[7] == 2 else SAMPLED_IMAGE
        elif op == OP_POINTER:
            pointers[i[1]] = i[3]
        elif op == OP_VARIABLE:
            variables.append((i[2], pointers[i[1]], i[3]))
        at += max(count, 1)
    layout = {}
    for variable, pointed, storage in variables:
        if variable in sets:
            buffer = UNIFORM_BUFFER if storage == UNIFORM else STORAGE_BUFFER
            layout.setdefault(sets[variable], {})[bindings[variable]] = types.get(pointed, buffer)
    return entries, layout, any(storage == PUSH_CONSTANT for _, _, storage in variables)


class Vulkan:
    """The driver's functions, and a device made with all it has."""

    def __init__(self, wanted):
        self.library = ctypes.CDLL("vulkan-1.dll" if os.name == "nt" else "libvulkan.so.1")
        app = ApplicationInfo(0, api=VULKAN_1_3)
        info = InstanceInfo(1, app=ctypes.addressof(app))
        instance = c_void_p()
        self.call("vkCreateInstance", byref(info), None, byref(instance))
        count = c_uint32()
        self.call("vkEnumeratePhysicalDevices", instance, byref(count), None)
        devices = (c_void_p * count.value)()
        self.call("vkEnumeratePhysicalDevices", instance, byref(count), devices)
        names = {}
        for device in devices:
            properties = ctypes.create_string_buffer(4096)
            self.library.vkGetPhysicalDeviceProperties(c_void_p(device), properties)
            names[properties.raw[20:276].split(b"\0")[0].decode()] = c_void_p(device)
        chosen = [name for name in names if wanted in name]
        if len(chosen) != 1:
            sys.exit(f"{wanted} names {len(chosen)} of these devices: {', '.join(names)}")
        self.name = chosen[0]
        self.device = self.make_device(names[self.name])

    def call(self, name, *arguments):
        result = getattr(self.library, name)(*arguments)
        if result != 0:
            sys.exit(f"{name} returned {result}")

    def extension(self, name):
        """A function of the extension, which the library does not export."""
        get = self.library.vkGetDeviceProcAddr
        get.restype = c_void_p
        kind = ctypes.CFUNCTYPE(c_int32, c_void_p, c_void_p, c_void_p, c_void_p)
        return kind(get(self.device, name))

    def make_device(self, physical):
        chain, following = [], None
        for kind, flags in reversed(FEATURES):
            features = record("Features", ("flags", c_uint32 * flags))(kind, following)
            following = ctypes.addressof(features)
            chain.append(features)
        self.library.vkGetPhysicalDeviceFeatures2(physical, byref(chain[-1]))
        for features in chain:
            if features.sType in ROBUST:
                features.flags[0] = 0
        if not chain[0].flags[0]:
            sys.exit(f"{self.name}: its driver says nothing of its pipelines")
        one = ctypes.c_float(1.0)
        queue = QueueInfo(2, count=1, priorities=ctypes.addressof(one))
        names = (c_char_p * 1)(EXTENSION)
        info = DeviceInfo(3, following, queueCount=1, queues=ctypes.addressof(queue),
                          extensionCount=1, extensions=names)
        device = c_void_p()
        self.call("vkCreateDevice", physical, byref(info), None, byref(device))
        return device

    def layout(self, descriptors, pushes):
        """A pipeline layout of descriptors by set and binding."""
        sets = (c_uint64 * (max(descriptors, default=-1) + 1))()
        for index in range(len(sets)):
            held = [Binding(binding, kind, 1, COMPUTE)
                    for binding, kind in sorted(descriptors.get(index, {}).items())]
            bindings = (Binding * len(held))(*held)
            info = SetLayoutInfo(32, count=len(held), bindings=ctypes.addressof(bindings))
            made = c_uint64()
            self.call("vkCreateDescriptorSetLayout", self.device, byref(info), None, byref(made))
            sets[index] = made.value
        pushed = PushRange(COMPUTE, 0, 128)
        info = LayoutInfo(30, setCount=len(sets), sets=ctypes.addressof(sets),
                          rangeCount=int(pushes), ranges=ctypes.addressof(pushed))
        made = c_uint64()
        self.call("vkCreatePipelineLayout", self.device, byref(info), None, byref(made))
        return made

    def statistics(self, pipeline):
        """What the driver says of a pipeline: names and numbers."""
        info, count, found = PipelineInfo(1000269001, pipeline=pipeline), c_uint32(), []
        executables = self.extension(b"vkGetPipelineExecutablePropertiesKHR")
        executables(self.device, ctypes.addressof(info), ctypes.addressof(count), None)
        ask = self.extension(b"vkGetPipelineExecutableStatisticsKHR")
        for index in range(count.value):
            info, held = ExecutableInfo(1000269003, pipeline=pipeline, index=index), c_uint32()
            ask(self.device, ctypes.addressof(info), ctypes.addressof(held), None)
            each = (Statistic * held.value)(*[Statistic(1000269004)] * held.value)
            ask(self.device, ctypes.addressof(info), ctypes.addressof(held),
                ctypes.addressof(each))
            for one in each:
                value = one.value
                if one.format == 3:
                    value = round(c_double.from_buffer_copy(c_uint64(value)).value, 3)
                found.append((one.name.decode(), value))
        return found


def main():
    if len(sys.argv) < 3:
        sys.exit("usage: kernel_registers.py DEVICE KERNEL [ENTRY ...]")
    code = spirv_of(sys.argv[2])
    entries, descriptors, pushes = interface_of(code)
    wanted = sys.argv[3:] or entries
    missing = [entry for entry in wanted if entry not in entries]
    if missing:
        sys.exit(f"{sys.argv[2]} has no entry point {', '.join(missing)}")
    vulkan = Vulkan(sys.argv[1])
    print(vulkan.name)
    layout = vulkan.layout(descriptors, pushes)
    info, module = ModuleInfo(16, size=len(code), code=code), c_uint64()
    vulkan.call("vkCreateShaderModule", vulkan.device, byref(info), None, byref(module))
    for entry in wanted:
        stage = StageInfo(18, stage=COMPUTE, module=module.value, name=entry.encode())
        info = PipelineCreateInfo(29, flags=CAPTURE_STATISTICS, stage=stage, layout=layout.value)
        pipeline, start = c_uint64(), time.perf_counter()
        vulkan.call("vkCreateComputePipelines", vulkan.device, None, 1, byref(info), None,
                    byref(pipeline))
        seconds = time.perf_counter() - start
        said = "; ".join(f"{name} {value}" for name, value in vulkan.statistics(pipeline.value))
        print(f"{entry}: {seconds:.1f} s; {said}", flush=True)


if __name__ == "__main__":
    main()
