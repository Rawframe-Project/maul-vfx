// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Which kernels a simulation of an effect may run (kernel_needs.h). The
// passes that record them are in sim.c and the sim_*.c of their feature; a
// kernel recorded and not marked here has no pipeline, and its frame is
// refused.

#include "kernel_needs.h"

#include "numbers.h"

#include <stdint.h>

// A run of kernels, both ends included.
static void Mark(bool* needs, mvfxKernel first, mvfxKernel last)
{
    for (int32_t k = (int32_t)first; k <= (int32_t)last; ++k)
    {
        needs[k] = true;
    }
}

bool mvfxMeetsBodies(const mvfxEmitterView* view)
{
    return (view->features & MVFX_FEATURE_COLLISION) != 0 && view->rigid.maxBodyContacts > 0;
}

static void MarkSort(bool* needs)
{
    Mark(needs, mvfx_kernelSortOffsets, mvfx_kernelSortScatter);
}

// What an emitter's bodies, units and liquid run.
static void MarkSolvers(bool* needs, const mvfxEmitterView* view)
{
    if (view->rigid.enable)
    {
        // One pass for all where bodies meet each other, else one a body.
        needs[mvfxMeetsBodies(view) ? mvfx_kernelRigidPairs : mvfx_kernelRigid] = true;
    }
    if (view->unitPoints > 1)
    {
        needs[mvfx_kernelUnits] = true;
        if (view->unit.selfThickness > 0.0f)
        {
            Mark(needs, mvfx_kernelSelfReach, mvfx_kernelSelfCommit);
            MarkSort(needs);
        }
    }
    if (view->liquid.enable && view->liquid.solver == mvfx_liquidParticles)
    {
        Mark(needs, mvfx_kernelLiquidMove, mvfx_kernelLiquidKeep);
        MarkSort(needs);
    }
}

// What an emitter's particles run on each other.
static void MarkNeighbors(bool* needs, const mvfxEmitterView* view)
{
    if (mvfxGridFlags(view, false) != 0)
    {
        Mark(needs, mvfx_kernelGridKeys, mvfx_kernelNeighbors);
        MarkSort(needs);
    }
    if (view->contacts.enable)
    {
        Mark(needs, mvfx_kernelContactRadii, mvfx_kernelContactKick);
        needs[mvfx_kernelRebox] = true;
        MarkSort(needs);
    }
    if (view->plexus.enable)
    {
        Mark(needs, mvfx_kernelPlexusKeys, mvfx_kernelPlexusWrite);
        MarkSort(needs);
    }
}

// What an emitter's records run: which of them is the host's layout's to
// say, so each it may ask for.
static void MarkRecords(bool* needs, const mvfxEmitterView* view)
{
    needs[mvfx_kernelRecords] = true;
    needs[mvfx_kernelKeys] = true;
    needs[mvfx_kernelSpriteQuads] = true;
    MarkSort(needs);
    bool ribbons = view->ribbon.ids != mvfx_ribbonNone;
    needs[mvfx_kernelRibbons] = needs[mvfx_kernelRibbons] || ribbons;
    needs[mvfx_kernelBeam] = needs[mvfx_kernelBeam] || view->beam.enable;
    if (ribbons || view->beam.enable || view->plexus.enable || view->unitPoints > 1)
    {
        Mark(needs, mvfx_kernelRibbonKeys, mvfx_kernelRibbonPieces);
    }
    if (view->unitPoints > 1 && view->unit.kind == mvfx_unitSheet)
    {
        Mark(needs, mvfx_kernelSheetFit, mvfx_kernelSheetPoints);
    }
    if (view->light.enable)
    {
        Mark(needs, mvfx_kernelLightCount, mvfx_kernelLightWrite);
    }
}

static void MarkEmitter(bool* needs, const mvfxEmitterView* view)
{
    Mark(needs, mvfx_kernelUpdate, mvfx_kernelKillBirths);
    needs[mvfx_kernelScatterBirths] = true;
    if (view->eventSpawn.enable)
    {
        Mark(needs, mvfx_kernelSpawnCount, mvfx_kernelSpawnMerge);
    }
    // Events, and an emitter coupled to a surface lists its crossings.
    if (view->events != 0 || view->water.enable)
    {
        Mark(needs, mvfx_kernelEventCount, mvfx_kernelEventWrite);
    }
    needs[mvfx_kernelEventValues] = needs[mvfx_kernelEventValues] || view->events != 0;
    MarkSolvers(needs, view);
    MarkNeighbors(needs, view);
    MarkRecords(needs, view);
    if (view->splatGas >= 0)
    {
        Mark(needs, mvfx_kernelSplatKeys, mvfx_kernelSplatFaces);
        MarkSort(needs);
    }
}

static void MarkGas(bool* needs, const mvfxGasView* view)
{
    needs[mvfx_kernelGasRead] = true;
    needs[mvfx_kernelGasSample] = true;
    if (view->def.kind == mvfx_gasSurface)
    {
        Mark(needs, mvfx_kernelGasAreas, mvfx_kernelGasCoefficients);
        needs[mvfx_kernelGasMark] = true;
        Mark(needs, mvfx_kernelSurfaceKeys, mvfx_kernelSurfaceSmooth);
        Mark(needs, mvfx_kernelMeshCount, mvfx_kernelMeshIndices);
        MarkSort(needs);
        return;
    }
    Mark(needs, mvfx_kernelGasAreas, mvfx_kernelGasMove);
    if (view->def.kind == mvfx_gasLiquid)
    {
        Mark(needs, mvfx_kernelLiquidGasKeys, mvfx_kernelLiquidGasRead);
        MarkSort(needs);
    }
}

static void MarkWater(bool* needs, const mvfxWaterView* view)
{
    needs[mvfx_kernelWaterRead] = true;
    needs[mvfx_kernelWaterSample] = true;
    if (view->def.model == mvfx_waterShallow)
    {
        Mark(needs, mvfx_kernelShallowStart, mvfx_kernelShallowSettle);
        return;
    }
    Mark(needs, mvfx_kernelWaterSink, mvfx_kernelWaterSettle);
    needs[mvfx_kernelWaterCrossSum] = true;
}

mvfxResult mvfxAddKernelNeeds(const mvfxContext* context, mvfxEffectId effect,
                              bool needs[MVFX_KERNEL_COUNT])
{
    // Past an effect's last, a view is refused as invalid.
    mvfxResult result = mvfx_success;
    for (int32_t e = 0; result == mvfx_success && e < MVFX_MAX_EMITTERS; ++e)
    {
        mvfxEmitterView view;
        result = mvfxEffect_GetEmitterView(context, effect, e, &view);
        if (result == mvfx_success)
        {
            MarkEmitter(needs, &view);
        }
    }
    result = result == mvfx_errorInvalid ? mvfx_success : result;
    for (int32_t g = 0; result == mvfx_success && g < MVFX_MAX_GASES; ++g)
    {
        mvfxGasView view;
        result = mvfxEffect_GetGasView(context, effect, g, &view);
        if (result == mvfx_success)
        {
            MarkGas(needs, &view);
        }
    }
    result = result == mvfx_errorInvalid ? mvfx_success : result;
    for (int32_t w = 0; result == mvfx_success && w < MVFX_MAX_WATERS; ++w)
    {
        mvfxWaterView view;
        result = mvfxEffect_GetWaterView(context, effect, w, &view);
        if (result == mvfx_success)
        {
            MarkWater(needs, &view);
        }
    }
    return result == mvfx_errorInvalid ? mvfx_success : result;
}
