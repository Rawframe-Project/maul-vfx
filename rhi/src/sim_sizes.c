// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a host asks a simulation: an emitter's buffers, and what it sizes
// its device and its simulation by: the passes an emitter's step adds at
// most (its own, sim_step.c's PASS_*, then those of each part it has), the
// bytes a step's commands take at most, those a frame uploaded and those
// the instance's colliders' grids take.

#include "grids.h"
#include "sim_state.h"

int32_t mvfxGpuSim_GetEmitterPasses(const mvfxGpuSim* sim, int32_t emitter)
{
    if (sim == nullptr || emitter < 0 || emitter >= sim->emitterCount)
    {
        return 0;
    }
    const Emitter* e = &sim->emitters[emitter];
    if (e->capacity == 0)
    {
        return 0;
    }
    return PASS_COUNT + (e->gridFlags != 0 ? GRID_PASSES : 0) + (e->contacts ? CONTACT_PASSES : 0) +
           (e->plexus ? PLEXUS_PASSES : 0) + (e->selfCollides ? SELF_PASSES : 0) +
           (e->writesEvents ? 1 : 0) + e->liquidPassCount;
}

// Maul RHI's pieces of a pass's commands, their bytes and the records of
// a piece surely used: 127, less the one a root block's two may leave.
#define PIECE_BYTES   4096
#define PIECE_RECORDS 126
// The records a pass begins with, its pipeline and its bindings, and those
// a dispatch takes, its root block's two and its own.
#define PASS_RECORDS     (BUFFER_COUNT + 4)
#define DISPATCH_RECORDS 3

// The records of an emitter's rigid pass past those a pass begins with
// (sim_rigid.c).
static int64_t RigidRecords(const mvfxGpuSim* sim, const Emitter* e)
{
    if (!e->rigidPairs)
    {
        return DISPATCH_RECORDS;
    }
    const mvfxEmitterView* view = &sim->views[e - sim->emitters];
    int64_t ranges = ((int64_t)e->capacity + MVFX_RIGID_PART_BODIES - 1) / MVFX_RIGID_PART_BODIES;
    if (mvfxRigidFew(view, e->capacity))
    {
        return view->rigid.substeps * MVFX_RIGID_SWITCHES * (PASS_RECORDS + DISPATCH_RECORDS);
    }
    return view->rigid.substeps *
           (DISPATCH_RECORDS * (MVFX_RIGID_PARTS + 2 * ranges) + MVFX_RIGID_SWITCHES);
}

mvfxResult mvfxGpuSim_GetCommandBytes(const mvfxGpuSim* sim, int64_t* bytesOut)
{
    if (bytesOut != nullptr)
    {
        *bytesOut = 0;
    }
    if (sim == nullptr || bytesOut == nullptr)
    {
        return mvfx_errorInvalid;
    }
    // A piece for each pass counted, and those the rigid pass takes past its
    // first. A write pass can take a piece or two more at a first step, and a
    // crowd's bindings, set again for each part, leave the end of a piece
    // empty where they do not fit, but some
    // of the passes counted are never added in one step (the counts are
    // the most of each kind), which leaves more room than that. The suites
    // hold every step they record to it (rhi_harness.c).
    int64_t pieces = 0;
    for (int32_t e = 0; e < sim->emitterCount; ++e)
    {
        int64_t records = PASS_RECORDS + RigidRecords(sim, &sim->emitters[e]);
        pieces += mvfxGpuSim_GetEmitterPasses(sim, e) + (records - 1) / PIECE_RECORDS;
    }
    for (int32_t g = 0; g < sim->gasCount; ++g)
    {
        pieces += mvfxGpuSim_GetGasPasses(sim, g);
    }
    for (int32_t w = 0; w < sim->waterCount; ++w)
    {
        pieces += mvfxGpuSim_GetWaterPasses(sim, w);
    }
    // Every dispatch of the covers takes its own bindings.
    pieces +=
        (int64_t)mvfxGpuSim_GetCoverPasses(sim) * (1 + mvfxSimCoverRecords(sim) / PIECE_RECORDS);
    *bytesOut = PIECE_BYTES * pieces;
    return mvfx_success;
}

mvfxResult mvfxContext_GetGpuHostGridBytes(const mvfxContext* context,
                                           const mvfxCollider* colliders, int32_t count,
                                           int64_t* bytesOut)
{
    if (bytesOut != nullptr)
    {
        *bytesOut = 0;
    }
    if (context == nullptr || bytesOut == nullptr || count < 0 ||
        (colliders == nullptr && count > 0))
    {
        return mvfx_errorInvalid;
    }
    if (count > MVFX_MAX_COLLIDERS)
    {
        return mvfx_errorLimit;
    }
    return mvfxHostGridBytes(context, colliders, count, bytesOut) ? mvfx_success : mvfx_errorStale;
}

mvfxResult mvfxGpuSim_GetParticles(const mvfxGpuSim* sim, int32_t emitter,
                                   mvfxGpuParticles* particlesOut)
{
    if (particlesOut != nullptr)
    {
        *particlesOut = (mvfxGpuParticles){0};
    }
    if (sim == nullptr || particlesOut == nullptr || emitter < 0 || emitter >= sim->emitterCount)
    {
        return mvfx_errorInvalid;
    }
    const Emitter* e = &sim->emitters[emitter];
    *particlesOut = (mvfxGpuParticles){
        .particles = e->particles[e->current],
        .statistics = e->statistics,
        .capacity = e->capacity,
        .words = e->particleWords,
        .events = e->writesEvents ? e->events : (mrhiBufferId){0},
        .eventFirst = e->writesEvents ? mvfxEventFirst(e->capacity) : 0,
        .eventCapacity = e->writesEvents ? sim->views[emitter].eventCapacity : 0,
        .links = e->plexus ? e->plexusBuffers[PLEXUS_LINKS] : (mrhiBufferId){0},
        .linkCapacity = e->plexus ? sim->views[emitter].plexus.maxLinks : 0,
    };
    return mvfx_success;
}

mvfxResult mvfxGpuSim_GetUploadBytes(const mvfxGpuSim* sim, int64_t* bytesOut)
{
    if (bytesOut != nullptr)
    {
        *bytesOut = 0;
    }
    if (sim == nullptr || bytesOut == nullptr)
    {
        return mvfx_errorInvalid;
    }
    *bytesOut = (int64_t)sim->uploaded;
    return mvfx_success;
}
