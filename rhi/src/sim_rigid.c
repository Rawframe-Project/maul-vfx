// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Records an emitter's rigid pass: a body alone in one kernel (rigid.wgsl);
// bodies that meet each other in one workgroup, a substep part by part
// (rigid_pairs.wgsl), since a dispatch that holds a device for long resets
// its driver.

#include "kernel_needs.h"
#include "kernels.h"
#include "sim_state.h"

// Changes to another kernel of a substep's parts, the emitter's buffers
// staying bound: they are all of one container and take the same ones.
MVFX_NODISCARD static bool SetPart(mvfxGpuSim* sim, mrhiPassId pass, mvfxKernel kernel)
{
    return mrhiPass_SetComputePipeline(sim->device, pass, mvfxSimPipeline(sim, kernel)) ==
           mrhi_success;
}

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
            const uint32_t root[4] = {MVFX_RIGID_PASS_ONE, substep, stage, round};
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
    mvfxKernel start = mvfxFormOf(&sim->views[emitter - sim->emitters], mvfx_kernelRigidPairStart);
    return SetPart(sim, pass, start) && mvfxDispatchSim(sim, pass, 1, root) &&
           SetPart(sim, pass, mvfx_kernelRigidPairFind) &&
           DispatchBodies(sim, pass, MVFX_RIGID_COUNT, substep, capacity) &&
           mvfxDispatchSim(sim, pass, 1, places) &&
           DispatchBodies(sim, pass, MVFX_RIGID_WRITE, substep, capacity) &&
           SetPart(sim, pass, mvfx_kernelRigidPairColour) && mvfxDispatchSim(sim, pass, 1, root) &&
           SetPart(sim, pass, mvfx_kernelRigidPairPass) && DispatchPasses(sim, pass, substep) &&
           SetPart(sim, pass, mvfx_kernelRigidPairEnd) && mvfxDispatchSim(sim, pass, 1, root);
}

bool mvfxRigidFew(const mvfxEmitterView* view, int32_t capacity)
{
    return (int64_t)capacity * view->rigid.maxBodyContacts <= MVFX_RIGID_FEW_CONTACTS;
}

// Records part k of the substeps of an emitter whose bodies are few, five
// parts a substep; nothing past its last.
MVFX_NODISCARD static bool RecordCrowdPart(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                                           int32_t k)
{
    static const mvfxKernel parts[MVFX_RIGID_SWITCHES] = {
        mvfx_kernelRigidPairStart, mvfx_kernelRigidPairFind, mvfx_kernelRigidPairColour,
        mvfx_kernelRigidPairPass, mvfx_kernelRigidPairEnd};
    int32_t substep = k / MVFX_RIGID_SWITCHES;
    if (!emitter->rigidPairs || substep >= sim->views[emitter - sim->emitters].rigid.substeps)
    {
        return true;
    }
    mvfxKernel part = parts[k % MVFX_RIGID_SWITCHES];
    uint32_t phase = part == mvfx_kernelRigidPairFind   ? MVFX_RIGID_FIND_ALL
                     : part == mvfx_kernelRigidPairPass ? MVFX_RIGID_PASS_ALL
                                                        : 0u;
    const uint32_t root[4] = {phase, (uint32_t)substep, 0u, (uint32_t)emitter->capacity};
    return mvfxSetSimKernel(sim, emitter, pass,
                            mvfxFormOf(&sim->views[emitter - sim->emitters], part)) &&
           mvfxDispatchSim(sim, pass, 1, root);
}

bool mvfxRecordSimCrowds(mvfxGpuSim* const* sims, Emitter* const* emitters, int32_t count,
                         mrhiPassId pass)
{
    // The same part of every emitter before the next part of any: they write
    // nothing in common, so a device runs them at once.
    bool recorded = true;
    for (int32_t k = 0; recorded && k < MVFX_RIGID_SWITCHES * MVFX_MAX_SUBSTEPS; ++k)
    {
        for (int32_t n = 0; recorded && n < count; ++n)
        {
            recorded = RecordCrowdPart(sims[n], emitters[n], pass, k);
        }
    }
    return recorded;
}

bool mvfxRecordSimRigid(mvfxGpuSim* sim, const Emitter* emitter, uint32_t groups)
{
    if (!emitter->rigidPairs)
    {
        return mvfxRecordSimKernel(sim, emitter, PASS_UNITS, mvfx_kernelRigid, groups);
    }
    mrhiPassId pass = emitter->passes[PASS_UNITS];
    if (mvfxRigidFew(&sim->views[emitter - sim->emitters], emitter->capacity))
    {
        Emitter* one = &sim->emitters[emitter - sim->emitters];
        bool few = mrhiPass_Begin(sim->device, pass) == mrhi_success &&
                   mvfxRecordSimCrowds(&sim, &one, 1, pass);
        return mrhiPass_End(sim->device, pass) == mrhi_success && few;
    }
    bool recorded = mrhiPass_Begin(sim->device, pass) == mrhi_success &&
                    mvfxSetSimKernel(sim, emitter, pass,
                                     mvfxFormOf(&sim->views[emitter - sim->emitters],
                                                mvfx_kernelRigidPairStart));
    uint32_t substeps = (uint32_t)sim->views[emitter - sim->emitters].rigid.substeps;
    for (uint32_t s = 0; recorded && s < substeps; ++s)
    {
        recorded = RecordPairs(sim, emitter, pass, s);
    }
    return mrhiPass_End(sim->device, pass) == mrhi_success && recorded;
}
