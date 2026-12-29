# The GPU part

How `maul-vfx-rhi` ([rhi/](../../rhi)) runs a planned instance on a device, and how it stays the CPU path's equal. The user's view is [gpu.md](../user/gpu.md).

## The CPU path decides, the GPU path executes

A GPU particle system that decides its own births, deaths and randomness drifts from the CPU path, and two ports of every rule drift from each other. Here the core keeps every decision that needs the effect's logic: a planned instance ([src/planner.c](../../src/planner.c)) runs the emitter step's planning stages and writes plans ([include/maul-vfx/plan.h](../../include/maul-vfx/plan.h)) with the births owed, their serials, birth ticks and death ticks, the program's births, and the forces, colliders, kill rules, steering targets and liquid terms resolved for the step, in the CPU path's own arithmetic. Emitter views (`mvfxEffect_GetEmitterView`) expose the compiled effect: the attribute plan, baked tables, value sources. The GPU part then only executes: it never parses a def, and its kernels read the same tables the CPU path baked.

What only the device knows (whether a birth found room, how many particles are alive, whether a gas still holds anything) stays on the device. The plan says what is owed, and the kernels decide room by the same rules as the CPU path's step, in tick order where the emitter may fill.

## Kernels

The kernels are written once, in WGSL, under [rhi/kernels/](../../rhi/kernels). A line `// include: PATH.wgsl` splices a shared part in before compiling: `shared/` holds what several kernels use, a kernel's own directory the parts only it uses, split so no file passes the length limit. `tools/gen_kernels.py` compiles each kernel offline: naga to SPIR-V, whose float arithmetic it marks `NoContraction` for Vulkan and Direct3D 12. Maul RHI's tools cross that to DXIL (SPIRV-Cross and DXC) and naga's own to Metal (SPIRV-Cross). Vulkan's form loses the strides naga gives workgroup arrays, gets the calls of the entry points a kernel names put in their place ([kernels.md](../operations/kernels.md#calls-and-loops-on-vulkan)) and is checked by `spirv-val` against Vulkan 1.3. The tools then pack every form with the WGSL into a Maul RHI shader container, committed as a binary file (`rhi/kernels/*.container`) that the build writes into a C array. A build needs no shader tools, and every backend runs the same source.

naga compiles every kernel with its Restrict index policy: an index into an array, a buffer or a texture is held in range, so a kernel's result is defined on every driver for any input, as the core's is. It costs about 6% of the containers' size and no time measured on lavapipe. The policy does not cover `textureStore`: no kernel writes a texture yet, and one that does needs its coordinates clamped by hand.

The containers are large (the step kernel is most of them) and cannot be rebuilt in CI, which has none of those tools. CI runs `gen_kernels.py --check`, which needs none of them: each committed container must carry a fresh splice of its kernel's sources, byte for byte, so an edited kernel part without a rebuild fails. [kernels.md](../operations/kernels.md) describes regenerating them.

A float becomes an integer in a kernel only once its value is defined for a NaN. `u32()` and `i32()` clamp a finite value to the integer's range, but `min`, `max` and that clamp leave a NaN's result undefined, and a count or an index taken from it would be too. So a kernel holds a float the way the core's `fminf(fmaxf(v, low), high)` does, with a comparison that a NaN fails: `select(low, min(v, high), v >= low)`, which takes a NaN to `low` as C does. Or it rejects the value first with a comparison a NaN fails. A new conversion follows the same rule. Where floats become integers:

- held this way: `span` in `water.wgsl`; the lattice places in `gas.wgsl` (`sampleRange`), `liquid_gas.wgsl`, `splat.wgsl` (the cell and the sample), `shared/forces.wgsl` and `shared/gas_sample.wgsl`; the curve and gradient reads in `shared/curve.wgsl`, `shared/record_fields.wgsl` and `sim/forces.wgsl` (a NaN reads the first sample); the sample counts in `sim/collide.wgsl`; a capsule's core spans in `sim/rigid_samples.wgsl` (a NaN gives 8, as `fminf` does); a contact's tick in `sim/events.wgsl`; a particle's slice in `cover.wgsl`;
- rejected first: `corners` in `water_sample.wgsl`, the buckets in `surface_gas.wgsl`, `cellAt` in `liquid_gas.wgsl`, `locate` in `shared/grid_sample.wgsl`, the depth image's projection in `sim/collide.wgsl`, the unorm and snorm formats in `shared/formats.wgsl`, `cellOf` in `shared/cell_floor.wgsl`, `reaches` in `gas.wgsl` and the discs a cover takes (`coverDiscs` in `cover.wgsl`);
- integers by construction: the solid ids stored as floats (`gas.wgsl`, `liquid_gas.wgsl`), the beam noise's cell (`sim/beam.wgsl`, a share of the beam times a validated frequency) and the point counts summed in `ribbon_records.wgsl`.

A GPU object ([rhi/src/kernels.c](../../rhi/src/kernels.c)) creates the shaders and requests the pipelines from the device, a bounded number at a time: those of the effects a host asks for ([rhi/src/kernel_needs.c](../../rhi/src/kernel_needs.c) names an effect's kernels from its views), or all. A simulation is refused until its effect's are ready. Maul RHI answers each request later, but a native driver has built the pipeline by the time the request returns, on the calling thread, unless the host builds it on a thread of its own (`mvfxGpuDef.hostBuilds`: the object then only makes the pipelines and `mvfxGpu_TakeBuild` hands them out); a browser builds it on its own.

**Forms.** A driver compiles every call in its place, so what a kernel may run costs its compile time, whether an emitter runs it or not. Seven kernels therefore have forms, and no other kernel has any:

| Kernel | Plain | Colliding | Own |
|---|---|---|---|
| Update | `update` | `updateColliding` | `updateCarried`, a liquid gas's particles |
| Kill births | `killBirths` | `killCollidingBirths` | `killRigidBirths`; `killHullBirths`, bodies of a hull |
| Scatter births | `scatterBirths` | `scatterCollidingBirths` | `scatterRigidBirths` |
| Event write | `eventWrite` | `eventCollidingWrite` | `eventRigidWrite` |
| Units | `units` | `unitsColliding` | |
| Rigid bodies | `rigid` | | `rigidHulls`, bodies of a hull |
| Start of bodies that meet | `rigidPairStart` | | `rigidPairStartHulls`, bodies of a hull |

`mvfxFormOf` ([rhi/src/kernel_needs.c](../../rhi/src/kernel_needs.c)) alone chooses, for an effect's needs and for the pass alike, and only by what an effect's def fixes, never by an instance or a step. An emitter runs one form of each, so only an effect that mixes kinds of emitters needs more pipelines than there are kernels to run. A new form needs a measured gain in the first start of the effects that do not run what it leaves out, since each one is another entry to compile, store and test.

## A step on the device

`mvfxGpuSim_AddPasses` ([rhi/src/sim_step.c](../../rhi/src/sim_step.c)) adds a transfer pass, which uploads the step's numbers and plans, and a fixed sequence of compute passes for each emitter: births placed by a prefix sum over the plan, deaths and kills compacted by a stable scan so the pool stays in birth order, the move, collision, kill rules, events and bounds. Neighbors, contacts, units, rigid bodies and liquids add passes of their own. Passes with nothing to do are left out: those only births need in a step without any, the births' kills where nothing may kill one (`mvfxBirthsMayDie`), and all of an emitter's once it has taken a step in which nothing lived (`mvfxEmitterPlan.idle`), which leaves its counts at zero for whoever reads them. Plain emitters and those of rigid bodies (`MayJoin`), of one simulation or of all those a host steps in one call, share each kernel's pass, up to 16 a pass: nothing one of them writes is read by another, so the order of their dispatches decides nothing. Maul RHI lets dispatches of a pass overlap where they share nothing written, which those of different simulations do not. Nor do those of one simulation: an emitter without an event buffer binds a word of its own in the simulation's stand-in for one (`ownEvents`), which its kernels may write. The shared passes come first; an emitter that reads another's particles or events keeps passes of its own after them. Maul RHI's frame graph orders the passes and places every barrier from their declared accesses; the part declares, it never synchronizes by hand.

A birth's source age, which its values drawn over the emitter's age read, comes from the plan (`mvfxPlannedBirth.sourceAge`) for the emitter's own and the host's births, in the core's arithmetic. The kernels work one out only for a birth from events (`sourceAgeAt` in [rhi/kernels/sim/spawn.wgsl](../../rhi/kernels/sim/spawn.wgsl)). Such a birth is never before the emitter's start delay ends: the ticks whose events spawn start at the later of the delay and the plan's start (`mvfxEventSpawnWindow`, [src/spawn.c](../../src/spawn.c)), and `spawnsFrom` keeps only those. So `sourceAgeAt` never meets a negative count of ticks in a loop, and needs none of the core's clamp to the loop's start for a birth before the delay.

Nothing is read back within a step. Every count the step needs on the device (the live count, the room left) lives in buffers the next pass reads, and each emitter's statistics record (live count, bounds, the capacity counts) is left for the host to read back frames later. Bounds are measured as a box per block of the compacted pool, then reduced in one workgroup by a fixed tree, so the result does not depend on which thread finishes first.

An effect's covers are worked out once a frame, after its last step, whatever steps it splits into ([rhi/src/sim_cover.c](../../rhi/src/sim_cover.c)), as the CPU path does it: a transfer pass, two compute passes of `cover_cells.wgsl` that empty the maps and sum their slices, three between them of `cover.wgsl`, and one of `cover_read.wgsl`, which the covers of up to 16 simulations share. Only the last one writes the particles, in a kernel of its own, so that several covers of one emitter wait for each other there alone. The cells are integers of the CPU path's units and are drawn by atomic adds, so the order of the particles and threads does not show in them. A particle's place on the map is worked out from the instance's place in binary32. The part of a cell that the instance's place itself lies past the lattice, which is fixed in the world, comes from the plan's binary64 as a mantissa of 53 bits, so that the map keeps still far from the world's origin as the CPU path's does. The size of a cell is held from frame to frame on the device, which nothing reads back, and a clear forgets it (`mvfxEmitterPlan.clears`).

Rigid bodies that meet each other solve their pairs colour by colour in one workgroup, a substep in five kernels one after the other (the bodies' start, the search for pairs, the colours, the passes, the end), as the CPU path solves them in order. A crowd with room for at most 4,096 contacts takes five dispatches a substep, and emitters of such crowds share the pass: the same part of each comes before the next part of any ([rhi/src/sim_rigid.c](../../rhi/src/sim_rigid.c)), so that a device runs them at once. A larger crowd takes a dispatch for each round, so that none holds a device for long. One workgroup for all of an emitter's bodies keeps them equal to the CPU path, at the cost of using one compute unit. The colours are at most 32, found in at most 64 rounds, whatever the bodies: the pairs left without one, where more bodies touch one than that, are solved together with shares of the masses ([interaction.md](interaction.md)), and the values of one body's pairs are joined in a tree, so that neither the colours nor a pass takes longer for many bodies on one than for as many contacts elsewhere.

## Equal within tolerances

The device's floating-point arithmetic differs from the CPU's (fused operations, other rounding of `sqrt` and transcendental functions, other evaluation orders), so floats cannot be bit-equal. A device may also flush subnormals to zero, as WGSL allows and D3D12 does: there a subnormal angle, speed or coordinate reads as zero, which the tolerances absorb, since they are relative to each value's scale and a subnormal is below 2^-126. The part promises instead:

- **Integers are equal.** Serials, birth and death ticks, live counts and every count the plan and the step produce match the CPU path, because they come from the plan's integer arithmetic or from comparisons both paths make the same way.
- **Floats are within stated tolerances**, relative to each value's scale, which the headers state per output and the parity tests measure.
- **Reproducible on one device and driver:** the same inputs give the same bits run after run, since no kernel depends on the order threads finish.

The parity tests (`test/test_rhi_*.c` through [test/rhi_harness.c](../../test/rhi_harness.c)) step scenes on both paths side by side and compare every particle after every step, on lavapipe under the Vulkan validation layer.

## What is refused, and why

`mvfxCreateGpuSim` refuses at creation what it does not run, rather than failing at a frame:

- Host modules and scene queries run the host's code and read the host's world, which only the CPU has.
- Contacts beside anything that kills within a step: the CPU path's contacts still see particles killed in the same step, which the device's compaction has already removed. Contacts beside ribbons and beams likewise: the CPU path takes ribbon points before contacts move the births.
- Rigid particles beside anything that kills within a step, for the same reason as contacts.

Each refusal names the first emitter, gas or water surface at fault and the feature bits why (`mvfxGpuRefusal`), so a tool can tell an author what to change.

## Memory and budgets

A simulation takes all of its device memory when it is made ([rhi/src/allocator.c](../../rhi/src/allocator.c)): each emitter's buffers at its capacity, its sort and event scratch, and room for the instance's grids and meshes set aside at sizes its def gives ([rhi/src/grids.c](../../rhi/src/grids.c)). Grids are uploaded only when their serial changes. The passes and upload bytes each step takes are bounded and stated (`mvfxGpuSim_GetEmitterPasses`, `mvfxGpuSim_GetUploadBytes`), so a host can size Maul RHI's frame limits once.
