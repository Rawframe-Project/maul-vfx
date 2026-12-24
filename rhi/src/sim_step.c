// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A simulation's step: the numbers each emitter's kernels read, written
// from the plan and the emitter's view, and the passes of the step
// (sim.wgsl), added to the host's frame and recorded once it is compiled.

#include "grids.h"
#include "kernel_needs.h"
#include "kernels.h"
#include "numbers.h"
#include "record.h"
#include "records.h"
#include "sim_state.h"
#include "upload.h"

#include "maul-rhi/encoder.h"
#include "maul-rhi/frame.h"
#include "maul-vfx-rhi/sim.h"

// The parts of the depth and normal textures the kernels read.
static const mrhiTextureRange TEXTURE_RANGES[2] = {
    {.mipCount = 1, .layerCount = 1, .aspect = mrhi_aspectDepthOnly},
    {.mipCount = 1, .layerCount = 1, .aspect = mrhi_aspectAll}};

// An emitter's events buffer, or the simulation's word for one that
// writes none.
static mrhiBufferId EventsOf(const mvfxGpuSim* sim, const Emitter* emitter)
{
    return emitter->events.index1 != 0 ? emitter->events : sim->ownEvents;
}

// The passes an emitter's step adds, in order: the plan's bytes, its
// births from events when it spawns from them, its kernels, its events'
// when it writes any.
static int32_t PassOrder(const Emitter* emitter, int32_t order[PASS_COUNT])
{
    int32_t count = 0;
    order[count++] = PASS_WRITE;
    for (int32_t p = PASS_SPAWN_COPY; emitter->spawnSource >= 0 && p <= PASS_SPAWN_MERGE; ++p)
    {
        order[count++] = p;
    }
    for (int32_t p = PASS_ROOM; p < (emitter->scansEvents ? PASS_EVENT_VALUES : PASS_EVENT_COUNT);
         ++p)
    {
        if ((p != PASS_RIBBONS || emitter->ribbons) && (p != PASS_BEAM || emitter->beam) &&
            (p != PASS_REBOX || emitter->contacts) &&
            (p != PASS_UNITS || (emitter->units && !emitter->selfCollides) || emitter->rigid))
        {
            order[count++] = p;
        }
    }
    return count;
}

// Adds the passes an emitter's pass p is followed by: the neighbor grid's
// after room's, which tells them whether the births fit; units'
// self-collision's in place of the unit pass, after the kills', the unit
// pass's halves with the step's accesses (used); the particle contacts'
// after the scatter, on the pool it leaves; the plexus links' after the
// bounds, of the places at the step's end.
MVFX_NODISCARD static bool AddPassesAfter(mvfxGpuSim* sim, Emitter* emitter, int32_t p,
                                          const mrhiAccess* used)
{
    return (p != PASS_ROOM || mvfxAddSimGridPasses(sim, emitter)) &&
           (p != PASS_KILL || !emitter->liquid ||
            mvfxAddSimLiquidPasses(sim, emitter, used, BUFFER_COUNT + 2)) &&
           (p != PASS_KILL || !emitter->selfCollides ||
            mvfxAddSimSelfPasses(sim, emitter, used, BUFFER_COUNT + 2)) &&
           (p != PASS_SCATTER || mvfxAddSimContactPasses(sim, emitter)) &&
           (p != PASS_MEASURE || mvfxAddSimPlexusPasses(sim, emitter));
}

// Whether an emitter's step runs its pass p: room and the births' scatter
// where it may take births, their kills where anything may kill one too.
MVFX_NODISCARD static bool RunsPass(const Emitter* emitter, int32_t p)
{
    bool ofBirths = p == PASS_ROOM || p == PASS_KILL || p == PASS_SCATTER_BIRTHS;
    return !ofBirths || (emitter->bears && (p != PASS_KILL || emitter->birthsMayDie));
}

// Adds an emitter's passes: one writing the plan's bytes, one a kernel;
// none for a step that would find it as empty as the step before left it,
// its buffers known to the frame all the same, since others read them.
MVFX_NODISCARD static bool AddEmitterPasses(mvfxGpuSim* sim, Emitter* emitter)
{
    const mrhiBufferId buffers[BUFFER_COUNT] = {emitter->step,
                                                emitter->births,
                                                emitter->particles[emitter->current],
                                                emitter->particles[1 - emitter->current],
                                                emitter->statistics,
                                                emitter->accepted,
                                                emitter->blocks,
                                                emitter->grids,
                                                EventsOf(sim, emitter)};
    for (int32_t b = 0; b < BUFFER_COUNT; ++b)
    {
        if (mrhiImportBuffer(sim->device, buffers[b], &emitter->resources[b]) != mrhi_success)
        {
            return false;
        }
    }
    bool events = emitter->writesEvents;
    if (events && !mvfxImportEventValues(sim, emitter))
    {
        return false;
    }
    if (emitter->idle && emitter->settled)
    {
        return true;
    }
    const mrhiResourceId* r = emitter->resources;
    mrhiAccess written[9 + MVFX_MAX_GASES] = {
        {.resource = r[BUFFER_STEP], .kind = mrhi_accessCopyDestination},
        {.resource = r[BUFFER_BIRTHS], .kind = mrhi_accessCopyDestination},
        {.resource = r[BUFFER_STATISTICS], .kind = mrhi_accessCopyDestination},
        {.resource = r[BUFFER_GRIDS], .kind = mrhi_accessCopyDestination},
        {.resource = emitter->eventResources[0], .kind = mrhi_accessCopyDestination}};
    int32_t writes = events ? 5 : 4;
    if (!mvfxImportSimFollow(sim, emitter, written, &writes))
    {
        return false;
    }
    mvfxClearedSimBuffers(emitter, written, &writes);
    const mrhiAccess used[BUFFER_COUNT + 2] = {
        {.resource = r[BUFFER_STEP], .kind = mrhi_accessUniform},
        {.resource = r[BUFFER_BIRTHS], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_CURRENT], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_OTHER], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_STATISTICS], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_ACCEPTED], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_BLOCKS], .kind = mrhi_accessStorageReadWrite},
        {.resource = r[BUFFER_GRIDS], .kind = mrhi_accessStorageRead},
        {.resource = r[BUFFER_EVENTS], .kind = mrhi_accessStorageReadWrite},
        {.resource = sim->bound[0], .kind = mrhi_accessSampled, .range = TEXTURE_RANGES[0]},
        {.resource = sim->bound[1], .kind = mrhi_accessSampled, .range = TEXTURE_RANGES[1]}};
    int32_t order[PASS_COUNT];
    int32_t count = PassOrder(emitter, order);
    for (int32_t n = 0; n < count; ++n)
    {
        int32_t p = order[n];
        mrhiPassDef def = mrhiDefaultPassDef();
        def.passClass = p == PASS_WRITE ? mrhi_passTransfer : mrhi_passGraphics;
        def.accesses = p == PASS_WRITE ? written : used;
        def.accessCount = p == PASS_WRITE ? writes : BUFFER_COUNT + 2;
        // Its writes outlive the frame, read by the next step or the host.
        def.neverCull = true;
        bool added = !RunsPass(emitter, p) ||
                     (p == PASS_SPAWN_COPY
                          ? mvfxAddSpawnCopyPass(sim, emitter)
                          : mrhiAddPass(sim->device, &def, &emitter->passes[p]) == mrhi_success);
        added = added && AddPassesAfter(sim, emitter, p, used);
        if (!added)
        {
            return false;
        }
    }
    return !events || mvfxAddEventValuesPass(sim, emitter);
}

// Writes an emitter's numbers for its plan's step, with each grid where its
// layout has it.
static void StepNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan)
{
    Emitter* emitter = &sim->emitters[e];
    uint32_t forceGrids[MVFX_MAX_FORCES][5];
    for (int32_t f = 0; f < MVFX_MAX_FORCES; ++f)
    {
        mvfxForceGridWords(&emitter->gridLayout, f, forceGrids[f]);
    }
    mvfxSimFollowGrids(sim, e, forceGrids);
    uint32_t colliderGrids[2 * MVFX_MAX_COLLIDERS][5];
    for (int32_t c = 0; c < plan->colliderCount; ++c)
    {
        mvfxColliderGridWords(&emitter->gridLayout, plan->colliders, plan->ownColliderCount, c,
                              colliderGrids[c]);
    }
    mvfxStepNumbers(&sim->views[e], plan, e, (const uint32_t (*)[5])forceGrids,
                    (const uint32_t (*)[5])colliderGrids, sim->hostNormals.index1 != 0,
                    &emitter->tables, emitter->words);
    mvfxSimFollowWater(sim, e, plan, emitter->words + MVFX_WATER_HEAD);
}

// Adds an emitter's step: its numbers, map and births from its plan, and
// its passes.
static mvfxResult AddStep(mvfxGpuSim* sim, int32_t e)
{
    Emitter* emitter = &sim->emitters[e];
    mvfxEmitterPlan plan;
    mvfxResult result = mvfxSimEmitterPlan(sim, e, &plan);
    sim->clearsAdded = result == mvfx_success ? plan.clears : sim->clearsAdded;
    if (result != mvfx_success || emitter->capacity == 0)
    {
        return result;
    }
    StepNumbers(sim, e, &plan);
    emitter->words[MVFX_UNIT_TEARS + 1] = emitter->tearFacts;
    result = mvfxSpawnStepNumbers(sim, e, &plan);
    if (result != mvfx_success)
    {
        return result;
    }
    emitter->spans = mvfxStepSpansOf(&plan, emitter->beam);
    mvfxRecordMap(&sim->views[e], &plan, emitter->map);
    mvfxRecordHead(&plan, emitter->head);
    mvfxSimEventNumbers(sim, e, &plan);
    mvfxSimGridNumbers(sim, e, &plan);
    mvfxSimContactNumbers(sim, e, &plan);
    mvfxSimSelfNumbers(sim, e, &plan);
    mvfxSimLiquidNumbers(sim, e, &plan);
    mvfxSimPlexusNumbers(sim, e, &plan);
    emitter->plannedBirths = plan.births;
    emitter->birthCount = plan.birthCount;
    emitter->hostCount = plan.hostBirthCount;
    if (plan.hostBirthCount > 0)
    {
        mvfxHostBirthWords(&sim->views[e], &plan, emitter->hostWords);
    }
    mvfxSimFrameNumbers(sim, emitter, &plan);
    emitter->cleared = plan.cleared;
    memcpy(emitter->anchorAfter, plan.anchorAfter, sizeof emitter->anchorAfter);
    // A beam and a liquid keep more than their particles.
    emitter->idle = plan.idle && !plan.cleared && !emitter->beam && !emitter->liquid;
    emitter->settled = emitter->settled && emitter->idle;
    emitter->bears = plan.birthCount > 0 || plan.hostBirthCount > 0 || emitter->spawnSource >= 0;
    emitter->birthsMayDie = mvfxBirthsMayDie(&sim->views[e], emitter->words);
    // Only a frame's first step: a split frame's lanes are recalled while
    // it is recorded, each as it was added.
    emitter->first = sim->step == 0 && !emitter->zeroed;
    mvfxSimFollowSources(sim, emitter);
    if (!AddEmitterPasses(sim, emitter))
    {
        return mvfx_errorState;
    }
    emitter->added = !emitter->settled;
    return mvfx_success;
}

mvfxResult mvfxGpuSim_AddPasses(mvfxGpuSim* sim)
{
    if (sim == nullptr)
    {
        return mvfx_errorInvalid;
    }
    if (sim->ending)
    {
        return mvfx_errorBusy;
    }
    // The plans' steps, each a lane of every emitter, gas and surface when
    // there are more (sim_lanes.c).
    mvfxBeginSimSteps(sim);
    sim->step = 0;
    sim->steps = 0;
    int32_t steps = 0;
    mvfxResult result = mvfxInstance_GetPlanSteps(sim->context, sim->instance, &steps);
    result = result == mvfx_success ? mvfxPrepareSimFrame(sim) : result;
    for (int32_t s = 0; result == mvfx_success && s < steps; ++s)
    {
        if (s > 0 && !mvfxEnterSimStep(sim, s))
        {
            return mvfx_errorState;
        }
        sim->step = s;
        // In step order: an emitter's source's passes before its own; the
        // gases after them all, then the surfaces.
        for (int32_t n = 0; result == mvfx_success && n < sim->emitterCount; ++n)
        {
            result = AddStep(sim, sim->order[n]);
        }
        for (int32_t g = 0; result == mvfx_success && g < sim->gasCount; ++g)
        {
            result = mvfxAddSimGasPasses(sim, g);
        }
        for (int32_t w = 0; result == mvfx_success && w < sim->waterCount; ++w)
        {
            result = mvfxAddSimWaterPasses(sim, w);
        }
    }
    sim->steps = result == mvfx_success ? steps : 0;
    return result;
}

// Records the writes of the step's numbers its kernels read.
MVFX_NODISCARD static bool WriteNumbers(mvfxGpuSim* sim, mrhiPassId pass, mrhiResourceId step,
                                        Emitter* emitter)
{
    bool written = true;
    for (int32_t s = 0; written && s < 4; ++s)
    {
        uint32_t first = emitter->spans.first[s];
        written = mvfxUpload(sim->device, &sim->uploaded, pass, step, (uint64_t)first * 4u,
                             emitter->words + first, (uint64_t)emitter->spans.count[s] * 4u);
    }
    // The sources' block, unchanged from step to step, at the first.
    if (written && !emitter->sourcesWritten)
    {
        written = mvfxUpload(sim->device, &sim->uploaded, pass, step, MVFX_SOURCES_FIRST * 4u,
                             emitter->words + MVFX_SOURCES_FIRST,
                             (MVFX_STEP_WORDS - MVFX_SOURCES_FIRST) * 4u);
        emitter->sourcesWritten = written;
    }
    // The units' frames, which the host's frames change from step to step.
    if (written && emitter->frameCapacity > 0)
    {
        written = mvfxUpload(sim->device, &sim->uploaded, pass, step, MVFX_UNIT_FRAMES * 4u,
                             emitter->words + MVFX_UNIT_FRAMES, 4u * 4u);
    }
    return written && mvfxWriteSimFollow(sim, pass, step, emitter);
}

// Records the pass writing the plan's bytes: the buffers a host reads
// zeroed at the first step, its numbers, its births and its host births
// after the births' room, the record's map (the whole record after a
// clear and at the first step), the grids changed and the gases' faces.
MVFX_NODISCARD static bool RecordWrites(mvfxGpuSim* sim, Emitter* emitter)
{
    mrhiPassId pass = emitter->passes[PASS_WRITE];
    const mrhiResourceId* r = emitter->resources;
    bool spawns = emitter->spawnSource >= 0;
    bool recorded = mrhiPass_Begin(sim->device, pass) == mrhi_success &&
                    (!emitter->first || mvfxClearSimBuffers(sim, pass, emitter)) &&
                    WriteNumbers(sim, pass, r[BUFFER_STEP], emitter) &&
                    (emitter->birthCount == 0 ||
                     mvfxUpload(sim->device, &sim->uploaded, pass, r[BUFFER_BIRTHS],
                                spawns ? mvfxSimStagedBirths(emitter) : 0, emitter->plannedBirths,
                                (uint64_t)emitter->birthCount * sizeof(mvfxPlannedBirth))) &&
                    (emitter->hostCount == 0 ||
                     mvfxUpload(sim->device, &sim->uploaded, pass, r[BUFFER_BIRTHS],
                                mvfxSimBirthBytes(emitter), emitter->hostWords,
                                (uint64_t)emitter->hostCount * MVFX_HOST_BIRTH_WORDS * 4u)) &&
                    mvfxUploadSimFrames(sim, emitter, pass) &&
                    mvfxWriteSimRecord(sim, pass, emitter) &&
                    mvfxWriteGrids(sim->device, &sim->uploaded, pass, r[BUFFER_GRIDS], sim->context,
                                   &emitter->gridLayout) &&
                    mvfxWriteSimMesh(sim, pass, emitter) && mvfxCopySimFollow(sim, pass, emitter) &&
                    (!emitter->writesEvents || mvfxWriteEventNumbers(sim, pass, emitter));
    return mrhiPass_End(sim->device, pass) == mrhi_success && recorded;
}

// Begins a pass of a kernel over the emitter's buffers.
MVFX_NODISCARD static bool BeginKernel(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                                       mvfxKernel kernel)
{
    mrhiBinding bindings[BUFFER_COUNT + 2];
    for (int32_t b = 0; b < BUFFER_COUNT; ++b)
    {
        bindings[b] = (mrhiBinding){
            .slot = (uint32_t)b, .resource = emitter->resources[b], .size = MRHI_WHOLE_SIZE};
    }
    for (int32_t t = 0; t < 2; ++t)
    {
        bindings[BUFFER_COUNT + t] = (mrhiBinding){.slot = (uint32_t)(BUFFER_COUNT + t),
                                                   .resource = sim->bound[t],
                                                   .viewKind = mrhi_texture2d,
                                                   .range = TEXTURE_RANGES[t]};
    }
    return mrhiPass_Begin(sim->device, pass) == mrhi_success &&
           mrhiPass_SetComputePipeline(sim->device, pass, mvfxSimPipeline(sim, kernel)) ==
               mrhi_success &&
           mrhiPass_SetBindings(sim->device, pass, 0, bindings, BUFFER_COUNT + 2) == mrhi_success;
}

// Records a dispatch of the pass's kernel with these root words.
MVFX_NODISCARD static bool Dispatch(mvfxGpuSim* sim, mrhiPassId pass, uint32_t groups,
                                    const uint32_t root[4])
{
    return mrhiPass_SetRootBlock(sim->device, pass, 0, root, 4 * sizeof(uint32_t)) ==
               mrhi_success &&
           mrhiPass_Dispatch(sim->device, pass, groups, 1, 1) == mrhi_success;
}

bool mvfxRecordSimKernel(mvfxGpuSim* sim, const Emitter* emitter, int32_t p, mvfxKernel kernel,
                         uint32_t groups)
{
    static const uint32_t none[4] = {0};
    return mvfxRecordSimDispatch(sim, emitter, emitter->passes[p],
                                 mvfxFormOf(&sim->views[emitter - sim->emitters], kernel), groups,
                                 none);
}

bool mvfxRecordSimDispatch(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                           mvfxKernel kernel, uint32_t groups, const uint32_t root[4])
{
    bool recorded = BeginKernel(sim, emitter, pass, kernel) && Dispatch(sim, pass, groups, root);
    return mrhiPass_End(sim->device, pass) == mrhi_success && recorded;
}

// Records a part of a substep for all the emitter's bodies, so many a
// dispatch.
MVFX_NODISCARD static bool DispatchBodies(mvfxGpuSim* sim, mrhiPassId pass, uint32_t part,
                                          uint32_t substep, uint32_t capacity)
{
    bool recorded = true;
    for (uint32_t first = 0; recorded && first < capacity; first += MVFX_RIGID_PART_BODIES)
    {
        const uint32_t root[4] = {part, substep, first, first + MVFX_RIGID_PART_BODIES};
        recorded = Dispatch(sim, pass, 1, root);
    }
    return recorded;
}

// Records a substep of bodies that meet each other part by part.
MVFX_NODISCARD static bool DispatchParts(mvfxGpuSim* sim, mrhiPassId pass, uint32_t substep,
                                         uint32_t capacity)
{
    // The rounds of each stage (sim/rigid_pairs.wgsl).
    static const uint32_t rounds[4] = {3, 3, 1, 8};
    const uint32_t start[4] = {MVFX_RIGID_START, substep, 0, 0};
    const uint32_t places[4] = {MVFX_RIGID_PLACES, substep, 0, 0};
    const uint32_t colour[4] = {MVFX_RIGID_COLOUR, substep, 0, 0};
    const uint32_t end[4] = {MVFX_RIGID_END, substep, 0, 0};
    bool recorded = Dispatch(sim, pass, 1, start) &&
                    DispatchBodies(sim, pass, MVFX_RIGID_COUNT, substep, capacity) &&
                    Dispatch(sim, pass, 1, places) &&
                    DispatchBodies(sim, pass, MVFX_RIGID_WRITE, substep, capacity) &&
                    Dispatch(sim, pass, 1, colour);
    for (uint32_t stage = 0; stage < 4; ++stage)
    {
        for (uint32_t round = 0; recorded && round < rounds[stage]; ++round)
        {
            const uint32_t root[4] = {MVFX_RIGID_PASS, substep, stage, round};
            recorded = Dispatch(sim, pass, 1, root);
        }
    }
    return recorded && Dispatch(sim, pass, 1, end);
}

bool mvfxRigidWhole(const mvfxEmitterView* view, int32_t capacity)
{
    return (int64_t)capacity * view->rigid.maxBodyContacts <= MVFX_RIGID_WHOLE_CONTACTS;
}

// Records an emitter's rigid pass: its bodies that meet each other in one
// workgroup, a dispatch a substep, or a part of one where they may be
// many: a dispatch that holds a device for long resets its driver.
MVFX_NODISCARD static bool RecordRigid(mvfxGpuSim* sim, const Emitter* emitter, uint32_t groups)
{
    if (!emitter->rigidPairs)
    {
        return mvfxRecordSimKernel(sim, emitter, PASS_UNITS, mvfx_kernelRigid, groups);
    }
    const mvfxEmitterView* view = &sim->views[emitter - sim->emitters];
    mrhiPassId pass = emitter->passes[PASS_UNITS];
    uint32_t capacity = (uint32_t)emitter->capacity;
    bool whole = mvfxRigidWhole(view, emitter->capacity);
    bool recorded = BeginKernel(sim, emitter, pass, mvfxFormOf(view, mvfx_kernelRigidPairs));
    for (uint32_t s = 0; recorded && s < (uint32_t)view->rigid.substeps; ++s)
    {
        const uint32_t root[4] = {MVFX_RIGID_WHOLE, s, 0, 0};
        recorded = whole ? Dispatch(sim, pass, 1, root) : DispatchParts(sim, pass, s, capacity);
    }
    return mrhiPass_End(sim->device, pass) == mrhi_success && recorded;
}

// Records an emitter's step passes, if added: the plan's writes and the
// kernels; its particles are in the other buffer after.
MVFX_NODISCARD static bool RecordStep(mvfxGpuSim* sim, Emitter* emitter)
{
    if (!emitter->added)
    {
        return true;
    }
    emitter->added = false;
    uint32_t groups = mvfxUpdateGroups(emitter->capacity);
    uint32_t blocks = mvfxScanBlocks(emitter->capacity);
    bool recorded =
        RecordWrites(sim, emitter) && mvfxRecordSpawn(sim, emitter, groups) &&
        (!RunsPass(emitter, PASS_ROOM) ||
         mvfxRecordSimKernel(sim, emitter, PASS_ROOM, mvfx_kernelRoom, 1)) &&
        mvfxRecordSimGrid(sim, emitter) &&
        mvfxRecordSimKernel(sim, emitter, PASS_UPDATE, mvfx_kernelUpdate, groups) &&
        (!RunsPass(emitter, PASS_KILL) ||
         mvfxRecordSimKernel(sim, emitter, PASS_KILL, mvfx_kernelKillBirths, groups)) &&
        (!emitter->rigid || RecordRigid(sim, emitter, groups)) &&
        (!emitter->liquid || mvfxRecordSimLiquid(sim, emitter)) &&
        (!emitter->units ||
         (emitter->selfCollides ? mvfxRecordSimSelf(sim, emitter)
                                : mvfxRecordSimKernel(sim, emitter, PASS_UNITS, mvfx_kernelUnits,
                                                      emitter->unitGroups))) &&
        mvfxRecordSimKernel(sim, emitter, PASS_REDUCE, mvfx_kernelReduce, blocks) &&
        mvfxRecordSimKernel(sim, emitter, PASS_OFFSETS, mvfx_kernelOffsets, 1) &&
        (!RunsPass(emitter, PASS_SCATTER_BIRTHS) ||
         mvfxRecordSimKernel(sim, emitter, PASS_SCATTER_BIRTHS, mvfx_kernelScatterBirths,
                             blocks)) &&
        mvfxRecordSimKernel(sim, emitter, PASS_SCATTER, mvfx_kernelScatter, blocks) &&
        mvfxRecordSimContacts(sim, emitter) &&
        (!emitter->contacts ||
         mvfxRecordSimKernel(sim, emitter, PASS_REBOX, mvfx_kernelRebox, blocks)) &&
        (!emitter->ribbons ||
         mvfxRecordSimKernel(sim, emitter, PASS_RIBBONS, mvfx_kernelRibbons, 1)) &&
        (!emitter->beam || mvfxRecordSimKernel(sim, emitter, PASS_BEAM, mvfx_kernelBeam, 1)) &&
        mvfxRecordSimKernel(sim, emitter, PASS_MEASURE, mvfx_kernelMeasure, 1) &&
        mvfxRecordSimPlexus(sim, emitter) && mvfxRecordSimEvents(sim, emitter, blocks);
    emitter->current = recorded ? 1 - emitter->current : emitter->current;
    emitter->settled = recorded && emitter->idle;
    return recorded;
}

// Records a step's emitters' passes, then its gases', then its surfaces'.
MVFX_NODISCARD static bool RecordSteps(mvfxGpuSim* sim)
{
    bool recorded = true;
    for (int32_t n = 0; recorded && n < sim->emitterCount; ++n)
    {
        recorded = RecordStep(sim, &sim->emitters[sim->order[n]]);
    }
    for (int32_t g = 0; recorded && g < sim->gasCount; ++g)
    {
        recorded = mvfxRecordSimGas(sim, &sim->gases[g]);
    }
    for (int32_t w = 0; recorded && w < sim->waterCount; ++w)
    {
        recorded = mvfxRecordSimWater(sim, &sim->waters[w]);
    }
    return recorded;
}

mvfxResult mvfxGpuSim_Record(mvfxGpuSim* sim)
{
    if (sim == nullptr)
    {
        return mvfx_errorInvalid;
    }
    if (sim->ending)
    {
        return mvfx_errorBusy;
    }
    sim->uploaded = 0;
    const mvfxRecordPipelines pipelines = {
        .records = mvfxSimPipeline(sim, mvfx_kernelRecords),
        .keys = mvfxSimPipeline(sim, mvfx_kernelKeys),
        .offsets = mvfxSimPipeline(sim, mvfx_kernelSortOffsets),
        .scatter = mvfxSimPipeline(sim, mvfx_kernelSortScatter),
        .ribbonKeys = mvfxSimPipeline(sim, mvfx_kernelRibbonKeys),
        .ribbonChains = mvfxSimPipeline(sim, mvfx_kernelRibbonChains),
        .ribbonPoints = mvfxSimPipeline(sim, mvfx_kernelRibbonPoints),
        .ribbonPieces = mvfxSimPipeline(sim, mvfx_kernelRibbonPieces),
        .lightCount = mvfxSimPipeline(sim, mvfx_kernelLightCount),
        .lightOffsets = mvfxSimPipeline(sim, mvfx_kernelLightOffsets),
        .lightWrite = mvfxSimPipeline(sim, mvfx_kernelLightWrite),
        .spriteQuads = mvfxSimPipeline(sim, mvfx_kernelSpriteQuads),
        .sheetFit = mvfxSimPipeline(sim, mvfx_kernelSheetFit),
        .sheetPoints = mvfxSimPipeline(sim, mvfx_kernelSheetPoints)};
    // Each step's emitters and gases, the last step's record passes after
    // them; a split frame's steps recalled in turn (sim_lanes.c).
    bool split = sim->steps > 1;
    if (split)
    {
        mvfxStoreSimSteps(sim, sim->steps);
    }
    bool recorded = true;
    int32_t added = sim->step;
    for (int32_t s = 0; recorded && s < (split ? sim->steps : 1); ++s)
    {
        if (split)
        {
            mvfxRecallSimStep(sim, s);
        }
        sim->step = s;
        recorded = RecordSteps(sim);
    }
    sim->step = added;
    for (int32_t n = 0; recorded && n < sim->emitterCount; ++n)
    {
        recorded = mvfxRecordRecordPasses(sim->device, &sim->uploaded, &pipelines,
                                          &sim->emitters[sim->order[n]].records);
    }
    mvfxEndSimSteps(sim);
    bool took = recorded && sim->steps > 0;
    sim->steps = 0;
    if (!recorded)
    {
        return mvfx_errorState;
    }
    // What the device holds from here on, for the next step it is given.
    sim->clears = took ? sim->clearsAdded : sim->clears;
    for (int32_t e = 0; took && e < sim->emitterCount; ++e)
    {
        Emitter* emitter = &sim->emitters[e];
        memcpy(emitter->anchor, emitter->anchorAfter, sizeof emitter->anchor);
        emitter->placed = true;
    }
    // The host's textures were the frame's.
    sim->hostDepth = (mrhiResourceId){0};
    sim->hostNormals = (mrhiResourceId){0};
    return mvfx_success;
}
