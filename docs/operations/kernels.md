# Kernel containers

The GPU part's kernels are WGSL sources under `rhi/kernels/` (and the test-only ones under `test/kernels/`), compiled offline into Maul RHI shader containers that are committed as binary files (`<name>.container`). A build of the library needs no shader tools; changing a kernel does. This page says how to rebuild them and what CI checks. [gpu.md](../internals/gpu.md) explains why the kernels are built this way.

## What CI checks

The jobs of a pull request have none of the shader tools, so they cannot rebuild a container. `python3 tools/gen_kernels.py --check` needs none of them: each committed container must carry, byte for byte, a fresh splice of its kernel's WGSL sources (the container keeps the WGSL beside the compiled forms). A kernel part edited without a rebuild fails the check. The check also refuses `atomicStore`, which the pinned SPIRV-Cross crosses into HLSL that DXC refuses; kernels write `_ = atomicExchange(&a, v);` instead. It refuses a kernel that calls `cross`, `dot`, `length`, `normalize`, `distance`, `mix` or `inverseSqrt` (see below). And it refuses a container with an entry whose MSL does not start by turning contraction off (`#pragma clang fp contract(off)`, which Maul RHI's `tools/mrhi_msl.py` writes from 0.38.2): Metal's compiler otherwise fuses a multiply and an add into one rounding, even in the safe math mode Maul RHI compiles in, where SPIR-V, DXIL and the core round each.

Each directory of containers has a stamp, `containers.stamp`: the Maul RHI release whose tools cooked them, the flags their DXIL was compiled with, the pass run on naga's SPIR-V, and each container's SHA-256. The container format has no place for these, and nothing in DXIL's bytes tells whether DXC compiled it with `-Gis`. Without it, DXC marks every float operation fast and folds the math, so a kernel on D3D12 would compute other than its source and the other APIs. The check refuses:

- a stamp of another release than `MAUL_VFX_RHI_VERSION` in `cmake/Rhi.cmake`;
- a stamp whose flags lack `-Gis`;
- a stamp of other passes over the SPIR-V than `gen_kernels.py` runs, or of another `shared/device_exact.wgsl` (see below);
- a container that is missing, not in its stamp or not the bytes stamped;
- a stamped name that no kernel gives.

A container cooked again with a stale Maul RHI tree, or edited by hand, fails it even where its WGSL is current.

Maul RHI's container tools check the Metal code's text only, and no build cell makes the GPU part on macOS, so the `msl` job compiles each container's MSL with Xcode's `metal` on a macOS runner: `python3 tools/check_msl.py` (or `tools/check_msl.py sim splat` for some), which needs Xcode and no device. Run it on a Mac after cooking. A container whose MSL Metal refuses fails the pipelines made from it: the effects that need them are `mvfx_gpuFailed` with `mvfx_errorPlatform`.

## Rebuilding

Needs, on the path:

- `naga` (the WGSL compiler of the wgpu project; the committed containers were built with naga 30.0.1),
- `spirv-cross` and `dxc` at the pins of the Maul RHI release the build uses, whose `tools/mrhi_dxil.py` and `tools/mrhi_msl.py` refuse any other (`python3 tools/mrhi_container.py --tools` in its tree prints them; for 0.53.1, those of Vulkan SDK 1.4.341.1, which its `tools/fetch_shader_tools.py` fetches); with DXC's validator `libdxil` beside it the DXIL is signed,
- `spirv-val`, `spirv-opt` and `spirv-link` of that same SDK. naga gives workgroup arrays an `ArrayStride`, which Vulkan forbids there and this `spirv-val` refuses, so the cook takes it off Vulkan's module first with Maul RHI's `tools/spirv_layouts.py`,

and a source tree of Maul RHI at the version the build uses (`MAUL_VFX_RHI_VERSION` in `cmake/Rhi.cmake`), for its container tools (`tools/mrhi_container.py`, `mrhi_dxil.py`, `mrhi_msl.py`, `mrhi_inline.py`).

```sh
git clone --depth 1 --branch v<version> https://github.com/Rawframe-Project/maul-rhi.git ../maul-rhi
python3 tools/gen_kernels.py ../maul-rhi            # every kernel
python3 tools/gen_kernels.py ../maul-rhi sim gas    # some, by name
```

The script refuses a tree of another release than the pin, and one whose `tools/mrhi_dxil.py` passes DXC no `-Gis`. Cooking some kernels by name needs a stamp of the same release, flags and SPIR-V pass; after a move of Maul RHI, cook every kernel. The script then writes both stamps again: the digests of the containers it cooked, and the old stamp's for the rest, so a cook by name never vouches for a container it did not make.

For each kernel the script splices its sources, compiles them to SPIR-V with naga under its Restrict index policy (every index held in range, [gpu.md](../internals/gpu.md#kernels)), validates them for Vulkan 1.3, crosses them to DXIL and to Metal with Maul RHI's tools, and writes the container with the WGSL beside the compiled forms into `<name>.container`. Each kernel's bindings are described by `<name>.json` beside it.

The build turns each container into the C array the GPU part compiles: `cmake/KernelContainer.cmake` writes `kernels/<name>_container.h` under the build tree's `mvfx-kernels/`, on the host's CMake, so cross builds take the same step. The array is `s_<name in camel case>Container`, aligned to 8. C23's `#embed` would need no such step, but MSVC lacks it.

**On a runner.** The `cook` workflow does the same with the same tools and writes the same bytes, so a PC need not spend its cores on it. Push the changed sources to a branch whose name starts with `cook/`, which the pre-push check lets through with containers that are older, and take the containers back:

```sh
git push origin HEAD:refs/heads/cook/<topic>
gh workflow run cook --ref cook/<topic> -f kernels="sim" -f suites='["rhi_rigid"]'
gh run download <run> --name containers --dir .
git push origin --delete cook/<topic>
```

`suites` may be left out. Each one named runs on lavapipe with the new containers, on a runner of its own, and `-f kernels=none` runs them with the branch's own.

Commit the sources, the containers and the stamps together, then run the GPU part's suites on lavapipe (`ctest --preset linux-rhi-lavapipe`, see [development.md](development.md#the-gpu-parts-tests)): CI runs them only at night.

## Splicing

A line `// include: PATH.wgsl` in a kernel is replaced by `rhi/kernels/PATH.wgsl` before naga reads it, each file once. `shared/` holds what several kernels splice (functions with no bindings); a kernel's own directory (`sim/`, `gas/`) holds the parts only it splices, cut at their top-level declarations so no file passes the family's length limit. `rhi/kernels/shared/marching_words.wgsl` is written by `tools/gen_marching_cubes.py`, not by hand.

## Calls and loops on Vulkan

The Vulkan drivers of NVIDIA and AMD run a kernel's function calls as calls, where DXC and Metal's compiler put them in their place. On an RTX 5080 a frame of 256 sheets of cloth took 29 ms with Vulkan and 2.8 with Direct3D 12 ([#472](https://github.com/Rawframe-Project/maul-vfx/issues/472)). A line `// inline: NAME, NAME` in a kernel's part names entry points, and the cook hands Vulkan's module to Maul RHI's `tools/mrhi_inline.py`, which puts every call of theirs in its place and takes the counter naga adds out of each of their loops that surely ends.

- **Name only what gains, by a measurement of its frames and its first compile on both cards.** Each named entry carries its own copy of all it calls, which adds megabytes to the container, and births of rigid bodies and hulls on a sphere got 22 and 28 % slower. An integrated Radeon (driver 24.10.24) took 40 s to compile `units` where it took 8, and 100 to 160 s for `rigidPairStart` where it took 32. Cloth is worth it, 3.6 times as fast a frame there too. What such an entry calls from two places is compiled twice, so `units` samples the forces in one, and what units may collide with has its own entry, `unitsColliding`: 11 s for cloth that meets nothing and 23 for cloth that does, where one entry for both took 30 ([#486](https://github.com/Rawframe-Project/maul-vfx/issues/486)). To keep a large function as a call within such an entry is no way out: `spirv-opt` still puts all it calls in its place, and the compile took longer on both cards. Of the kernels of bodies that meet only `rigidPairPass` is named: it brings all their gain on an RTX 5080, for at most two seconds more of compile on the Radeon.
- **Keep a loop's bound still.** Its counter goes only where the bound cannot change in the loop: a constant, a `let` from before the loop, a member of a uniform. `i <= n` keeps it, since `n` might be the largest number.
- **Run the suites on the card again,** since the driver compiles other code. With the calls in place it gave a load the value from before a store of the same invocation to the same word, so a kernel named here keeps what it stores in a variable and does not read it back before a barrier, as `frameTarget` in `sim/unit_frames.wgsl` and `solvePair` in `sim/rigid_pair_solve.wgsl` do.

## Loops a compiler writes out

A driver's compiler may write a loop whose count it knows out, once a turn, with all the loop calls and the known loops in it. On an integrated Radeon with Direct3D 12 (driver 32.0.11024.2) `eventWrite`, four births in a loop of four, ran out of 8 GB, and a dozen other kernels took 3 to 6 GB and up to a minute ([#416](https://github.com/Rawframe-Project/maul-vfx/issues/416)). With the counts hidden none took more than 2.4 GB (31 December 2026).

- **A loop with much in it takes its count from `turns(count)`,** which adds a word of the constant buffer that is always 0, in a `let` before the loop (its bound stays still, see above). The turns are the same.
- **`tools/check_kernel_loops.py` refuses one that does not:** it counts the statements each loop of up to 16 turns comes to written out, and `--list` shows the largest. One that may stay as it is says why on the line before it (`// written out: <why>`).
- **What it cannot see is measured:** make each kernel alone on the card, in a process of its own held to some memory, and note its time and its peak. A driver keeps what it has made once, so a second run tells nothing.

## Registers

NVIDIA's Vulkan driver gives every thread of a pipeline the registers of its dearest place, and the more a thread holds the fewer run at once. So a kernel slows down by code that never runs: a longer bounce took `units` from 128 registers to 173, and cloth 1.7 times as long with no collider in reach ([#495](https://github.com/Rawframe-Project/maul-vfx/pull/495)). The driver tells the number, with the size of the code and the seconds of the compile, and nothing runs on the device:

```sh
python3 tools/kernel_registers.py 5080 sim units liquidMove    # DEVICE KERNEL [ENTRY ...]
```

Compare an entry point's count before and after a change to it or to what it calls; a rise is a reason to time its frames, not a verdict. Code that is needed by few and holds much goes into a loop or an entry point of its own.

## Large arrays and pointers

HLSL has no pointers: a `ptr<function, T>` parameter becomes `inout`, which is a copy in and a copy out at every call. DXC removes the copies it can show to be needless, and with a large array whose places are chosen by a variable it did not. The depth search of two hulls took Direct3D 12 six times as long for a polytope of 950 words handed around so ([#474](https://github.com/Rawframe-Project/maul-vfx/issues/474)). So such an array is one of these:

- a local variable of the one function that uses it, cleared each time that function runs;
- a `var<private>` that every function names, cleared once for each invocation, whether it is used or not. Only something nearly every invocation needs belongs there, such as a body's contacts.

## WGSL that crosses to Metal

naga gives every struct explicit offsets, and spirv-cross then writes a struct's array members as C arrays but every other array as its own `spvUnsafeArray`, with no conversion between them. Where SPIR-V takes an array member of a struct value whole, the MSL assigns one to the other and Metal refuses it. A kernel never takes an array member of a struct value (a `let`, a parameter, a call's result) whole:

- to index it with a variable, hold the struct in a `var` or pass it by pointer: `var near = nearest(...)` then `near.at[c]`, not `let near`;
- to hand its entries to a function, pass the struct and read them there by constant indices, not the array;
- to read an array of a uniform with a variable index, index through the uniform (`params.words.custom[i / 4u]`), not a `let` copy of it.

`tools/check_msl.py` catches what this misses.

Metal's vector built-ins round otherwise than their written forms, though contraction is off and Maul RHI asks for its precise functions ([#393](https://github.com/Rawframe-Project/maul-vfx/issues/393)). Its `cross` was apart from the written one on about one normal input in six. Box pairs' frames, turned by a `rotate` that called it, were apart from the core's in 64510 of 65536 pairs and none once it was written out. So a kernel calls none of `cross`, `dot`, `length`, `normalize`, `distance` and `mix`: `shared/vector.wgsl` writes `dot3`, `dot4` and `cross3` out in the core's order, a length is `sqrt(dot3(v, v))`, and a unit vector is `v / sqrt(dot3(v, v))`, as is `inverseSqrt`'s use, since Metal's precise `sqrt` and division round correctly. `gen_kernels.py --check` refuses those calls.

SPIR-V lets a Vulkan driver fuse a multiply and an add into one rounding unless the instruction is decorated `NoContraction`, and naga decorates none. NVIDIA's driver on an RTX 5080 fused the gas lift's (324 of 8196 inputs apart from the core's, none once decorated), where lavapipe fuses none. So `gen_kernels.py` decorates every float arithmetic result of the SPIR-V the container carries and of the one its DXIL is crossed from, where spirv-cross writes it as `precise`. The MSL is crossed from naga's own module: its pragma already turns contraction off, and spirv-cross would write a decorated product as `fma(a, b, 0)`, which gives +0 where the product is -0.

NVIDIA's Vulkan driver may also compile unchanged code otherwise when the kernel around it changes. A change to one search of the rigid bodies moved last bits in scenes that never run it, though 621 of the module's 622 functions stayed the same ([#475](https://github.com/Rawframe-Project/maul-vfx/pull/475)). So there a change's numbers are held to the suites' bounds; on Metal, and with Direct3D 12 on the RTX 5080, unchanged code has given the same numbers to the digit.

Vulkan rounds neither `sqrt` nor a division correctly, so on such a driver a length may be a unit in the last place from the core's. The NVIDIA and AMD drivers also compute `v * a * t` as `v * (a * t)`, though `NoContraction` forbids it. Making both exact everywhere doubled the largest kernels and the time a driver takes for them ([#415](https://github.com/Rawframe-Project/maul-vfx/issues/415)), so the kernels do it only where a unit in the last place decides something ([#429](https://github.com/Rawframe-Project/maul-vfx/issues/429)):

- **Exact are** a birth's place on its shape and its direction, how it moves by the velocity modules and turns, and which cells a push, a sinking body and a pour reach in water. Three of these functions also run each step for what is alive: `moveByModules` for particles, units and bodies with velocity modules, `turnBy` for particles with an orientation and for bodies of one moment about every axis (balls, cubes), `normalized` in the solver of bodies that meet.
- **The device's own stay** in the search for contacts, in the free turn of a body of unequal moments, in the length a push goes by, in the bounce and in what kills on the way: exact ones in the search made lone rigid bodies take an RTX 5080 half as long again a frame, in the free turn 5 to 19 % longer, and they mend only scenes at the edge of what the suites try. They stay as well in `limitSpeed` and the drag's `factors`, which every live particle with a limit or a drag runs; in the forces, `waterDrag` and `waterLift`, which run in a birth's first step too, but each step for every live particle they reach; in `placeAt` and `planShare`, whose twins on the CPU path work in binary64, and in `hostVelocity`, which divides a place by the scale `placeAt` gives; and in `waterMeet` and what it calls, which every particle by the water runs from a place the device moved, whose last bits need not be the core's.

A line `// exact: NAME, NAME` in a kernel's part names the functions, `// exact: every function` all of a kernel's, and the cook makes each `/` and `sqrt` in them a call of `shared/device_exact.wgsl`, some forty instructions a call, in the SPIR-V and the DXIL. The MSL keeps its own, which are exact. A browser is handed the WGSL itself and keeps the device's own. `quotient` and `divide` (`shared/exact.wgsl`) are the same by hand, for a kernel's code that no such line covers; births, deaths and a contact's loss of life go by them, so whole ticks are the same on every device.

The same driver drops the last two components of a `vec4` in a function's local array when a loop writes them one at a time (`frame[1][k] = ...`): they keep what they held. A kernel builds such a vector whole and writes it in one store, as `sourceFrame` in `sim/unit_frames.wgsl` does.

SPIRV-Cross writes a load where its value is used, so a copy read inside a loop that stores what it copied would be read too late. Maul RHI's cook copies such loads itself from 0.39.1 (`tools/spirv_loads.py` there), so a kernel may keep one in a `let`.

## Size

The containers are large (`sim.container` alone is over 10 MB) because each carries SPIR-V, DXIL, Metal and WGSL for every entry point. They are committed as bytes, not as C text, which would take six times the room and bring `sim` near GitHub's 100 MB file limit. Git treats them as binary (the family's `.gitattributes` detects their zero bytes), so their diffs are not shown; a change to a kernel rewrites its container whole. They are kept in the repository rather than fetched, because a build must not need the shader tools or the network.
