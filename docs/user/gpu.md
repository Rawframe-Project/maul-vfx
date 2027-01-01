# The GPU part

`maul-vfx-rhi` runs effects on the GPU through [Maul RHI](https://github.com/Rawframe-Project/maul-rhi), on any device Maul RHI opens: Vulkan, Direct3D 12, Metal or WebGPU. It is a separate static library, built with `-DMAUL_VFX_RHI=ON` and linked as `maul-vfx-rhi::maul-vfx-rhi`; it finds Maul RHI installed or fetches its release. It takes the Maul RHI version pinned in `cmake/Rhi.cmake` (`MAUL_VFX_RHI_VERSION`), and a host that uses Maul RHI itself builds against that version, as it hands the GPU part its own device. Its kernels come compiled for every backend, so a build needs no shader tools. The core never depends on it.

## Contents

- [How it fits](#how-it-fits)
- [What matches the CPU path](#what-matches-the-cpu-path)
- [What it does not run](#what-it-does-not-run)
- [Budgets](#budgets)
- [Shade on the GPU](#shade-on-the-gpu)
- [Depth and meshes](#depth-and-meshes)
- [License texts to pass on](#license-texts-to-pass-on)

## How it fits

The CPU path stays in charge of what happens: a **planned** instance (`mvfxInstanceDef.planned`) steps in its context like any other, but holds no particles. Each step it writes plans (`maul-vfx/plan.h`): the births the step owes with their serials and ticks, the program's births, the forces, colliders and moves resolved for the step, from the same arithmetic as the CPU path. A **simulation** (`mvfxGpuSim`) holds the instance's particles, gases and water surfaces in device buffers and runs each plan in compute passes.

The program builds each frame as it does for its own rendering:

1. `mvfxContext_StepTicks` steps the context, planned instances included.
2. After `mrhiDevice_BeginFrame`, `mvfxGpuSim_AddPasses` adds the step's passes to the frame, and the output passes the program asks for follow (records, lights, ribbons, sprites, gas and water reads and samples, surface meshes). An emitter in which nothing lives adds no passes, so an effect that waits between bursts costs the device nothing. A program with many effects gives all their simulations to one `mvfxGpu_AddSimPasses` and one `mvfxGpu_RecordSims` instead: most emitters then share passes, which takes about half the processor time of adding and recording them one by one, and lets the device run them side by side.
3. After `mrhiDevice_CompileFrame`, `mvfxGpuSim_Record` records them.

Nothing is read back within a step. Each emitter keeps a statistics record (its live count, its bounds and its capacity counts) on the device, which the program reads back as late as its frames lag; `mvfxGpuSim_GetBounds` maps it to bounds in the world. A program reading an emitter's buffers directly (`mvfxGpuSim_GetParticles`) reads only what the record counts: the first live count of the particles, and the events and links the record says were written; the slots and entries past those counts are undefined, and so is every buffer until the simulation's first step has run. Gases and water surfaces have records too, which the program hands back (`mvfxGpuSim_ReportGas`, `mvfxGpuSim_ReportWater`) so the instance knows when it has finished.

A GPU object (`mvfxCreateGpu`) holds the part's kernels for one device. `mvfxGpu_RequestEffect` asks for the pipelines an effect needs; the program then passes the device's notifications to `mvfxGpu_Notify` while `mvfxGpu_GetEffectReadiness` says they are building. `mvfxCreateGpuSim` takes the effect once it says ready, and refuses it with `mvfx_errorState` before. Its def is a root, as the context's is: `mvfxDefaultGpuDef` is built into the program from the headers it includes and stamps their ABI version, so `mvfxCreateGpu` refuses a program built against another release with `mvfx_errorVersion`.

**Pipelines take time.** A driver without a cache takes from a fraction of a second to many seconds for a pipeline ([#415](https://github.com/Rawframe-Project/maul-vfx/issues/415)). So the object builds only those of the effects a program requests, and those two effects share only once. Four kernels, the one that moves particles and the three that make births, come in three forms each, so that a plain sprite does not wait for colliders or rigid bodies. The part chooses the form from the effect's def, and a host never names one. A native driver builds a pipeline inside the call that requests it: `mvfxGpu_RequestEffect` builds up to 32, and each answer `mvfxGpu_Notify` takes builds the next, on the calling thread. In a browser they build while the page runs, so the program polls once a frame. Request an effect behind a loading screen and not in the frame loop, and keep the device's pipeline cache between runs: write what `mrhiDevice_GetPipelineCache` gives once `mvfxGpu_GetReadiness` says that all that was requested is ready, and hand it to the next run's device in `mrhiDeviceDef.pipelineCache`. A new driver starts without it. On Direct3D 12 Maul RHI gives an empty cache today ([maul-rhi#708](https://github.com/Rawframe-Project/maul-rhi/issues/708)), so a later start there depends on the driver's own. A program that does not know its effects ahead sets `allKernels` in the def and waits for every pipeline.

**Building on another thread.** With `hostBuilds` in the def a request compiles nothing, and the frame loop goes on. `mvfxGpu_TakeBuild` hands out the pipelines one by one; the program gives each to a thread of its own, which calls `mrhiComputePipeline_Build`, and takes more after each answer:

```c
mrhiComputePipelineId pipeline;
while (mvfxGpu_TakeBuild(kernels, &pipeline))
{
    PushBuild(jobs, device, pipeline);
}
```

One thread is enough, and a second or a third shortens the wait where the machine has the memory: a driver may take gigabytes for the largest kernels. A build cannot be stopped, so end them before the device is destroyed.

**What to show meanwhile.** Until an effect is ready its instances can play on the CPU path, without `planned`; the particles are the same within the GPU part's tolerances. Or leave the effect out, or keep it for a moment that can wait, such as a loading screen. New instances then start on the device once the effect is ready. `mvfxGpu_CountEffectPipelines` tells a loading screen how many of an effect's pipelines are built and how many it needs. They do not take equally long, and one that failed never counts as built, so show the numbers and wait by the readiness.

**A new effect in the middle of a game.** Without `hostBuilds`, `mvfxGpu_RequestEffect` stops the calling thread on a native driver for each pipeline that is missing, and for none already built, so a game asks for its effects ahead: a level's while it loads. `mvfxGpu_GetEffectReadiness` says whether an effect needs that at all. In a browser, and with `hostBuilds`, the request does not wait.

**When a pipeline fails.** A driver may fail to build one, and a device may refuse one, for instance past its pipeline budget. `mvfxGpu_GetEffectReadiness` then says failed and gives the reason, so a program waits only while it says building, and plays that effect on the CPU path. Only the effects that need that pipeline fail. After mending the reason, the program requests the effect again: what failed is built anew, and nothing else. `mvfx_errorCapacity` means that room ran out: the device's budget, or the memory of the card or the PC, which building a large kernel can take gigabytes of. Free some of it, or build fewer at a time, and ask again. On Metal and in a browser the system does not say why a pipeline failed, so one that found no memory is `mvfx_errorPlatform` there. `mvfxCreateGpuSim` gives the same status when the card has no memory left for its buffers.

The fountain of [getting started](getting-started.md) on the device, with a device and a GPU object (`kernels`) in hand:

```c
mvfxContextDef contextDef = mvfxDefaultContextDef();
mvfxContext* context = NULL;
if (mvfxCreateContext(&contextDef, &context) != mvfx_success)
{
    return false;
}
mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
emitter.capacity = 128;
emitter.rate = 50.0f;
emitter.lifetime = mvfxMakeRangeSource(2.0f, 2.0f);
emitter.velocity = (mvfxVelocity){.mode = mvfx_directionCone,
                                  .direction = {0.0f, 1.0f, 0.0f},
                                  .coneAngle = 0.2f,
                                  .speed = mvfxMakeRangeSource(3.0f, 4.0f)};
emitter.motion.gravity[1] = -9.8f;
mvfxEffectDef effectDef = mvfxDefaultEffectDef();
effectDef.emitters = &emitter;
effectDef.emitterCount = 1;
mvfxEffectId effect = {0};
mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
mvfxInstanceId instance = {0};
bool made = mvfxCreateEffect(context, &effectDef, &effect, NULL) == mvfx_success;
// Planned: the context plans its steps, the simulation runs them.
instanceDef.effect = effect;
instanceDef.planned = true;
made = made && mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success;
// Its pipelines, requested where the program may wait and built once the
// device has answered for each.
made = made && mvfxGpu_RequestEffect(kernels, context, effect) == mvfx_success;
mrhiDeviceNotification built;
while (mrhiDevice_TakeNotification(device, &built) == mrhi_success)
{
    (void)mvfxGpu_Notify(kernels, &built);
}
mvfxResult failure = mvfx_success;
made = made && mvfxGpu_GetEffectReadiness(kernels, context, effect, &failure) == mvfx_gpuReady;
mvfxGpuSimDef simDef = mvfxDefaultGpuSimDef();
simDef.gpu = kernels;
simDef.context = context;
simDef.effect = effect;
simDef.instance = instance;
mvfxGpuSim* sim = NULL;
mvfxGpuRefusal refusal;
made = made && mvfxCreateGpuSim(&simDef, &sim, &refusal) == mvfx_success;

// A second of frames: the context steps, the simulation adds its passes
// to the frame and records them once it is compiled.
for (int32_t step = 0; made && step < 60; ++step)
{
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mrhiRequestId submitted = {0};
    made = mvfxContext_StepTicks(context, MVFX_TICKS_PER_SECOND / 60) == mvfx_success &&
           mrhiDevice_BeginFrame(device, &frame) == mrhi_success &&
           mvfxGpuSim_AddPasses(sim) == mvfx_success &&
           mrhiDevice_CompileFrame(device) == mrhi_success &&
           mvfxGpuSim_Record(sim) == mvfx_success &&
           mrhiDevice_SubmitFrame(device, &submitted) == mrhi_success &&
           mrhiRequest_WaitFrame(device, submitted, UINT64_C(10000000000)) == mrhi_success;
    if (!made)
    {
        (void)mrhiDevice_DropFrame(device); // a frame left open by a failure
    }
    mrhiDeviceNotification note;
    while (mrhiDevice_TakeNotification(device, &note) == mrhi_success)
    {
        (void)mvfxGpu_Notify(kernels, &note);
    }
}

// The statistics record read back in a frame of its own (a host reads it
// in a later frame's pass, as late as its frames lag).
mvfxGpuParticles particles;
mrhiFrameDef frame = mrhiDefaultFrameDef();
mrhiResourceId statistics = {0};
mrhiPassId pass = {0};
mrhiRequestId read = {0};
mrhiRequestId submitted = {0};
made = made && mvfxGpuSim_GetParticles(sim, 0, &particles) == mvfx_success &&
       mrhiDevice_BeginFrame(device, &frame) == mrhi_success &&
       mrhiImportBuffer(device, particles.statistics, &statistics) == mrhi_success;
const mrhiAccess reading = {.resource = statistics, .kind = mrhi_accessCopySource};
mrhiPassDef passDef = mrhiDefaultPassDef();
passDef.passClass = mrhi_passTransfer;
passDef.accesses = &reading;
passDef.accessCount = 1;
passDef.neverCull = true;
static uint32_t record[MVFX_GPU_STATISTICS_WORDS];
made = made && mrhiAddPass(device, &passDef, &pass) == mrhi_success &&
       mrhiDevice_CompileFrame(device) == mrhi_success &&
       mrhiPass_Begin(device, pass) == mrhi_success &&
       mrhiPass_ReadBuffer(device, pass, statistics, 0, sizeof record, &read) == mrhi_success &&
       mrhiPass_End(device, pass) == mrhi_success &&
       mrhiDevice_SubmitFrame(device, &submitted) == mrhi_success &&
       mrhiRequest_WaitFrame(device, submitted, UINT64_C(10000000000)) == mrhi_success;
if (!made)
{
    (void)mrhiDevice_DropFrame(device);
}
mrhiDeviceNotification note;
while (mrhiDevice_TakeNotification(device, &note) == mrhi_success)
{
    (void)mvfxGpu_Notify(kernels, &note);
}
size_t taken = 0;
made = made &&
       mrhiRequest_TakeReadback(device, read, record, sizeof record, &taken) == mrhi_success;

// About 50 live, as on the CPU, and their bounds above the ground.
mvfxBounds bounds;
made = made && record[0] >= 45 && record[0] <= 55 &&
       mvfxGpuSim_GetBounds(sim, 0, record, &bounds) == mvfx_success && bounds.max[1] > 1.0;
mvfxDestroyGpuSim(sim);
mvfxDestroyContext(context);
return made;
```

## What matches the CPU path

The simulation numbers, draws and ends its particles as the CPU path does: its integer outputs (counts, serials, birth and death ticks) are the CPU path's. Floating-point results are the CPU path's within stated tolerances, since the device's arithmetic is not the CPU's; the headers state each output's tolerance. A device may flush subnormals to zero, as WGSL allows, so there a subnormal value, an angle for one, reads as zero. On one device and driver the GPU path gives the same bits run after run.

Its searches of two convex shapes, a rigid hull and a box or a sphere, run in binary32, so a hull reaches at most `MVFX_MAX_HULL_REACH` (2^28) from its center in the particles' space ([limits](effects.md#limits-of-what-particles-show)). Both paths kill one born past it, and the statistics record counts it in `MVFX_GPU_VALUE_KILL_COUNT`, the CPU path's `valueKillCount`. That is the one exception to the integer outputs above: the GPU part takes a hull's reach with the device's square root, which may round differently, and in a browser with products and sums it may fuse, so a hull born within a few units in the last place of the bound may live on one path and die on the other, and the counts, serials and ticks part from there.

For the same reason a box collider's half sizes and a sphere's radius that an emitter of rigid hulls is kept out of stay within `MVFX_MAX_PLANNED_COLLIDER` (2^28) in the particles' space, the collider's own lengths times the map's scale: a world collider of a local emitter is over the instance's scale, so a large one under a small instance passes it. `mvfxGpuSim_AddPasses` refuses such a step with `mvfx_errorLimit`, checked at every step before it adds any of the instance's passes, so none of that instance's emitters steps on the GPU that step; the CPU path steps it as ever, and a collider bodies are kept inside is not held to the bound. A simulation of such an instance is still made, so one can be made again after a device is lost. Within the bound the search's products stay finite near a contact. Both paths search a box clipped to the body's neighbourhood, in the particles' space where it does not turn the box and in the box's frame where it does, so the box's size does not set the search's tolerances: hulls 0.1 to 0.5 across resting on a box of half size 1e6, turned or not, agree within the tolerances on lavapipe. A turned box's clip turns back in binary64 on the CPU path; on the GPU part the plan writes the box's faces' offsets in binary64 and the clip is made about the body from them, so on both paths only lengths near the body are rounded: hulls on a box of half size 1e4 tilted 0.1 agree too. Against a sphere, a hull's vertices meet it at their signed distances, which the CPU path takes in binary64 and the GPU part from the origin's square distance from the center less the radius's square, one word the plan writes in binary64, so a sphere's radius does not round the gap near the body: hulls resting on spheres of radius 1e3 and 1e6 agree within the tolerances on lavapipe. On a sphere of radius below 1,000 of the hull's reaches the hull meets it at its point nearest the center instead, which the GPU part's binary32 search holds to about 1e-4 of the reach there.

## What it does not run

`mvfxCreateGpuSim` refuses an effect it cannot run, with the first emitter, gas or water surface at fault and the features why (`mvfxGpuRefusal`, the `MVFX_FEATURE_*` bits of `plan.h`):

- **Host modules and scene queries**, which are the program's code and its scene, on the CPU.
- **Contacts beside anything that kills within a step** (kill rules, colliders that kill, an attractor's kill radius), and **contacts beside ribbons and beams**, whose order the CPU path's contacts depend on.
- **Rigid particles beside anything that kills within a step.**

Rigid bodies that meet each other step in one workgroup, a dispatch for each part of a substep, as the CPU path solves them in order, so an emitter of them uses one compute unit of the device.

**Step many small crowds in one call.** Give all simulations to `mvfxGpu_AddSimPasses` and `mvfxGpu_RecordSims`, and the emitters run side by side, each on a compute unit of its own. Stepped one by one with `mvfxGpuSim_AddPasses`, each waits for the one before while the rest of the device stands idle. 20 emitters of 16 boxes at 4 substeps took an RTX 5080 9 ms a frame in one call and 62 one by one, with Vulkan as with Direct3D 12. A crowd with room for more than 4,096 contacts (`capacity` times `maxBodyContacts`) shares nothing.

**Count on hundreds of such bodies on the GPU, not on thousands.** The time of a frame grows with the bodies and their contacts. Boxes at four substeps took an Apple M5 Pro 14 ms a frame for 100 in a heap, 26 ms for 400 and 76 ms for 1,000. How many lie on one body matters little: 400 on one large box of their emitter took 56 ms. For more, let them sleep (`mvfxRigidDef.sleepSpeed`) or step the effect on the CPU.

**Do not give birth to hundreds of them at one place.** Boxes that all overlap took an integrated Radeon 132 ms a frame for 100, and an RTX 5080 87 ms for 200 and 190 ms for 400; more were not run. The time about doubles with their number, so a thousand on an integrated GPU, or some thousands on a large one, may come near the two seconds after which Windows resets the graphics driver for every program. With sleeping on, a long row of touching bodies that wakes from one end adds to that, up to a round of the search for each body ([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)).

## Budgets

A GPU object holds shaders and pipelines of its device's budgets (`mrhiDeviceBudgets`' `shaders` and `pipelines`) from its creation to its destruction. A pipeline that a thread of the program still builds when the object is destroyed keeps its place until that build has ended and the program has begun a frame or taken a notification. `mvfxGetGpuBudgets` gives how many, for the library the program runs with, so a device that holds one beside the program's own objects is given that much more of each.

A simulation keeps its memory on the device from its creation: each emitter's buffers at its capacity, room for the instance's grids (`hostGridBytes`, sized with `mvfxContext_GetGpuHostGridBytes`) and meshes (`hostMeshBytes`, `mvfxMesh_GetGpuBytes`). A mesh or a grid too large for that room is refused when it is set, not every step after.

An emitter's step adds a few passes, more with neighbors, contacts, units and liquids; a liquid of many substeps and iterations can add thousands. `mvfxGpuSim_GetEmitterPasses`, `mvfxGpuSim_GetGasPasses`, `mvfxGpuSim_GetWaterPasses` and `mvfxGpuSim_GetCoverPasses` give the most each adds, and `mvfxGpuSim_GetUploadBytes` the bytes a frame uploads, and `mvfxGpuSim_GetCommandBytes` those its commands take at most, so a program can size Maul RHI's frame limits (`framePasses`, `frameUploadBytes`, `frameCommandBytes`) to its effects. Commands take 4 KiB a pass, those of the record, ribbon, read, sample and mesh calls beside that number (up to 13 passes a call, the header lists them), but the pass of rigid bodies that meet each other up to 12 KiB at 4 substeps, 24 KiB at 8 and 84 KiB at 32, however few the bodies, and more past 4,096 of them. With the other passes seven such emitters at 32 substeps, or eleven at 4, pass Maul RHI's default of 1 MiB, and `mvfxGpuSim_Record` then fails each frame.

## Shade on the GPU

An effect's covers ([output](output.md#shade-within-a-body-and-under-it)) are worked out once a frame, after its last step, with nothing read back. Each particle's depth is in its words, so the record field `cover` works in every output of the GPU part.

`mvfxGpuSim_AddCoverMap` writes a cover's map for the shadow on the ground into the program's own buffers, each at an offset the program names: a word a cell, the two values that `mvfxInstance_ReadCover` gives as two half floats, and in a second buffer one entry of 64 bytes with the map's corner and edges. So the maps of many bodies can lie in one buffer and their entries in another, and a shader reads them all through two bindings. A program hands the call a place near the view (`origin`), from which the corner is told.

What a cover holds is known before it is made: `size` x `size` x `slices` words of GPU memory, 512 KiB by default, and 20 bytes for each particle of the emitters in it, at their capacities.

**Do not stack particles as wide as their whole body by the hundred thousand.** A cover's time grows with the cells its particles lie over. In the worst case, all at one place and each as wide as the map, 20,000 particles took an integrated Radeon 111 ms a frame and 40,000 took 223 ms, at the default size. Counted from that, some 350,000 would hold it for two seconds, after which Windows resets the graphics driver for every program. Clouds of particles smaller than their body are far from this. Where you need many wide ones, give the cover fewer cells: at 32 a side a disc has a quarter of them.

A light that turns works in a step of no length too, for a world that stands still. A direction of length 0 turns a cover off: its map is emptied, and its particles' depths are 0.

## Depth and meshes

An emitter that collides with the depth image reads the depth texture the program rendered, given each frame with `mvfxGpuSim_SetDepthTextures`; the planned instance's depth image then needs no pixels. A mesh shape's mesh is uploaded with the simulation and replaced with `mvfxGpuSim_SetEmitterMesh`.

## License texts to pass on

A program with the GPU part holds Maul RHI too, and in it the allocator that follows Matt Conte's TLSF, under the BSD 3-Clause license. Pass on with the program, beside this library's `LICENSE`:

- Maul RHI's `LICENSE`,
- `LICENSES/BSD-3-Clause-tlsf.txt` of Maul RHI.

A build that fetches Maul RHI has both in `_deps/maul-rhi-src/` under the build directory; an installed Maul RHI has them in `share/licenses/maul-rhi/`. A program that links the core alone passes on this library's `LICENSE` only.
