// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Records an emitter's rigid pass: a body alone in one kernel (rigid.wgsl);
// bodies that meet each other in one workgroup, a substep part by part
// (rigid_pairs.wgsl), since a dispatch that holds a device for long resets
// its driver.

#include "kernels.h"
#include "sim_state.h"

// Records the search's part for all the emitter's bodies, so many a
// dispatch.
MVFX_NODISCARD static bool DispatchBodies(mvfxGpuSim* sim, mrhiPassId pass, uint32_t part,
                                          uint32_t substep, uint32_t capacity)
{
    bool recorded = true;
    for (uint32_t first = 0; recorded && first < capacity; first += MVFX_RIGID_PART_BODIES)
    {
        const uint32_t root[4] = {part, substep, first, first + MVFX_RIGID_PART_BODIES};
        recorded = mvfxDispatchSim(sim, pass, 1, root);
    }
    return recorded;
}

// Records a substep's passes over the pairs and the world, a dispatch a
// round of each stage (rigidPairPass).
MVFX_NODISCARD static bool DispatchPasses(mvfxGpuSim* sim, mrhiPassId pass, uint32_t substep)
{
    static const uint32_t rounds[4] = {3, 3, 1, 8};
    bool recorded = true;
    for (uint32_t stage = 0; stage < 4; ++stage)
    {
        for (uint32_t round = 0; recorded && round < rounds[stage]; ++round)
        {
            const uint32_t root[4] = {0, substep, stage, round};
            recorded = mvfxDispatchSim(sim, pass, 1, root);
        }
    }
    return recorded;
}

// Records a substep of bodies that meet each other, part by part.
MVFX_NODISCARD static bool RecordPairs(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                                       uint32_t substep)
{
    uint32_t capacity = (uint32_t)emitter->capacity;
    const uint32_t root[4] = {0, substep, 0, 0};
    const uint32_t places[4] = {MVFX_RIGID_PLACES, substep, 0, 0};
    return mvfxSetSimKernel(sim, emitter, pass, mvfx_kernelRigidPairStart) &&
           mvfxDispatchSim(sim, pass, 1, root) &&
           mvfxSetSimKernel(sim, emitter, pass, mvfx_kernelRigidPairFind) &&
           DispatchBodies(sim, pass, MVFX_RIGID_COUNT, substep, capacity) &&
           mvfxDispatchSim(sim, pass, 1, places) &&
           DispatchBodies(sim, pass, MVFX_RIGID_WRITE, substep, capacity) &&
           mvfxSetSimKernel(sim, emitter, pass, mvfx_kernelRigidPairColour) &&
           mvfxDispatchSim(sim, pass, 1, root) &&
           mvfxSetSimKernel(sim, emitter, pass, mvfx_kernelRigidPairPass) &&
           DispatchPasses(sim, pass, substep) &&
           mvfxSetSimKernel(sim, emitter, pass, mvfx_kernelRigidPairEnd) &&
           mvfxDispatchSim(sim, pass, 1, root);
}

bool mvfxRecordSimRigid(mvfxGpuSim* sim, const Emitter* emitter, uint32_t groups)
{
    if (!emitter->rigidPairs)
    {
        return mvfxRecordSimKernel(sim, emitter, PASS_UNITS, mvfx_kernelRigid, groups);
    }
    mrhiPassId pass = emitter->passes[PASS_UNITS];
    bool recorded = mrhiPass_Begin(sim->device, pass) == mrhi_success;
    uint32_t substeps = (uint32_t)sim->views[emitter - sim->emitters].rigid.substeps;
    for (uint32_t s = 0; recorded && s < substeps; ++s)
    {
        recorded = RecordPairs(sim, emitter, pass, s);
    }
    return mrhiPass_End(sim->device, pass) == mrhi_success && recorded;
}
