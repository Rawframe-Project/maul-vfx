// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The part's kernels: the containers that hold them, each kernel's entry,
// and the object's pipeline for it, which the part's passes and its tests
// set.

#ifndef MAUL_VFX_RHI_SRC_KERNELS_H
#define MAUL_VFX_RHI_SRC_KERNELS_H

#include "maul-rhi/pipeline.h"
#include "maul-vfx-rhi/gpu.h"

// The containers, a shader each.
typedef enum mvfxContainer
{
    mvfx_containerHash = 0,
    mvfx_containerSim = 1,
    mvfx_containerRecords = 2,
    mvfx_containerSort = 3,
    mvfx_containerRibbonRecords = 4,
    mvfx_containerGrid = 5,
    mvfx_containerContacts = 6,
    mvfx_containerPlexus = 7,
    mvfx_containerSelf = 8,
    mvfx_containerGas = 9,
    mvfx_containerGasRead = 10,
    mvfx_containerSplat = 11,
    mvfx_containerLiquid = 12,
    mvfx_containerLiquidGas = 13,
    mvfx_containerWater = 14,
    mvfx_containerWaterRead = 15,
    mvfx_containerSurfaceGas = 16,
    mvfx_containerWaterSample = 17,
    mvfx_containerGasSample = 18,
    mvfx_containerSurfaceMesh = 19,
    mvfx_containerCover = 20,
    mvfx_containerCoverMap = 21,
    mvfx_containerCoverRead = 22,
    mvfx_containerCoverCells = 23,
    MVFX_CONTAINER_COUNT
} mvfxContainer;

// The kernels, a pipeline each.
typedef enum mvfxKernel
{
    // The hash of each index, the words the CPU's must equal.
    mvfx_kernelHash = 0,
    // An emitter's step (sim.wgsl): its live particles moved; which of
    // the plan's births have room, as the CPU path's full step decides;
    // the survivors and the births kept in order by a scan in three
    // passes; their box measured.
    mvfx_kernelUpdate = 1,
    mvfx_kernelRoom = 2,
    mvfx_kernelReduce = 3,
    mvfx_kernelOffsets = 4,
    mvfx_kernelScatter = 5,
    mvfx_kernelMeasure = 6,
    // Which births with room an attractor kills in their first step.
    mvfx_kernelKillBirths = 7,
    // An emitter's records in a layout of the host's (records.wgsl).
    mvfx_kernelRecords = 8,
    // A sort by place: each live particle's key (records.wgsl), then a
    // radix pass's offsets and scatter (sort.wgsl).
    mvfx_kernelKeys = 9,
    mvfx_kernelSortOffsets = 10,
    mvfx_kernelSortScatter = 11,
    // An emitter's events (sim.wgsl): each block's count of each group's,
    // their places, the events written.
    mvfx_kernelEventCount = 12,
    mvfx_kernelEventOffsets = 13,
    mvfx_kernelEventWrite = 14,
    // The events' colours and sizes with the values over life
    // (records.wgsl).
    mvfx_kernelEventValues = 15,
    // An emitter's births from another's events (sim.wgsl): the events
    // that spawn kept, sorted by tick, their births placed and bounded,
    // merged with the plan's.
    mvfx_kernelSpawnCount = 16,
    mvfx_kernelSpawnSort = 17,
    mvfx_kernelSpawnScan = 18,
    mvfx_kernelSpawnMerge = 19,
    // Which ribbon each birth joins and its distance along it.
    mvfx_kernelRibbons = 20,
    // An emitter's ribbons in a layout of the host's
    // (ribbon_records.wgsl): each live particle's ribbon id as a key for
    // the radix passes, the chains and their list, a record a point.
    mvfx_kernelRibbonKeys = 21,
    mvfx_kernelRibbonChains = 22,
    mvfx_kernelRibbonPoints = 23,
    // Each segment of ribbons of more pieces than one cut into pieces.
    mvfx_kernelRibbonPieces = 24,
    // A beam's points placed (sim.wgsl).
    mvfx_kernelBeam = 25,
    // An emitter's lights (records.wgsl): each block's carriers counted,
    // the counts scanned, the lights written.
    mvfx_kernelLightCount = 26,
    mvfx_kernelLightOffsets = 27,
    mvfx_kernelLightWrite = 28,
    // An emitter's particles expanded into quads (ribbon_records.wgsl).
    mvfx_kernelSpriteQuads = 29,
    // An emitter's neighbor grid (grid.wgsl): its keys, their values in
    // its order after sort.wgsl's passes, and its particles' neighbors.
    mvfx_kernelGridKeys = 30,
    mvfx_kernelGridValues = 31,
    mvfx_kernelNeighbors = 32,
    // An emitter's particle contacts (contacts.wgsl): their radii, keys
    // before sort.wgsl's passes, projections and their commits, impulses
    // and their kick.
    mvfx_kernelContactRadii = 33,
    mvfx_kernelContactKeys = 34,
    mvfx_kernelContactProject = 35,
    mvfx_kernelContactCommit = 36,
    mvfx_kernelContactImpulses = 37,
    mvfx_kernelContactKick = 38,
    // An emitter's blocks' boxes taken again after its contacts (sim.wgsl).
    mvfx_kernelRebox = 39,
    // An emitter's plexus links (plexus.wgsl): their keys before
    // sort.wgsl's passes, each particle's count, the slots, the links.
    mvfx_kernelPlexusKeys = 40,
    mvfx_kernelPlexusCount = 41,
    mvfx_kernelPlexusOffsets = 42,
    mvfx_kernelPlexusWrite = 43,
    // An emitter's units moved by substeps (sim.wgsl).
    mvfx_kernelUnits = 44,
    // An emitter's sheets expanded into meshes (ribbon_records.wgsl): the
    // sheets that fit and their quads' places, then their vertices and
    // indices.
    mvfx_kernelSheetFit = 45,
    mvfx_kernelSheetPoints = 46,
    // An emitter's units' self-collision (self.wgsl): the reach and the
    // first start places, the keys before sort.wgsl's passes, the
    // candidates, and each substep's moves and their commit.
    mvfx_kernelSelfReach = 47,
    mvfx_kernelSelfKeys = 48,
    mvfx_kernelSelfGather = 49,
    mvfx_kernelSelfPart = 50,
    mvfx_kernelSelfCommit = 51,
    // An emitter's rigid particles moved by substeps (sim.wgsl), and
    // those that meet each other, in one workgroup, a substep's parts.
    mvfx_kernelRigid = 52,
    mvfx_kernelRigidPairStart = 53,
    mvfx_kernelRigidPairFind = 54,
    mvfx_kernelRigidPairColour = 55,
    mvfx_kernelRigidPairPass = 56,
    mvfx_kernelRigidPairEnd = 57,
    // A smoke gas's step (gas.wgsl): its levels' areas and coefficients
    // once; each substep's sources, faces, confinement, carries, burn and
    // expansion's mean; the projection's divergence, sweeps,
    // restrictions, prolongations and tail; the correction; the holds at
    // the step's end; the obstacles' solids marked, emptied and moving.
    mvfx_kernelGasAreas = 58,
    mvfx_kernelGasCoefficients = 59,
    mvfx_kernelGasPourCells = 60,
    mvfx_kernelGasFaces = 61,
    mvfx_kernelGasCurl = 62,
    mvfx_kernelGasConfine = 63,
    mvfx_kernelGasCarry = 64,
    mvfx_kernelGasCarryCells = 65,
    mvfx_kernelGasBurn = 66,
    mvfx_kernelGasMean = 67,
    mvfx_kernelGasDivergence = 68,
    mvfx_kernelGasJacobi = 69,
    mvfx_kernelGasRestrict = 70,
    mvfx_kernelGasProlong = 71,
    mvfx_kernelGasTail = 72,
    mvfx_kernelGasCorrect = 73,
    mvfx_kernelGasHolds = 74,
    mvfx_kernelGasMark = 75,
    mvfx_kernelGasEmpty = 76,
    mvfx_kernelGasMove = 77,
    // A smoke gas's field written in a host's format (gas_read.wgsl).
    mvfx_kernelGasRead = 78,
    // An emitter splatting into a smoke gas (splat.wgsl): its particles
    // mapped into the box and keyed by cell, each cell's run in the sorted
    // order, then each substep the gather into the cells and the faces.
    mvfx_kernelSplatKeys = 79,
    mvfx_kernelSplatRuns = 80,
    mvfx_kernelSplatCells = 81,
    mvfx_kernelSplatFaces = 82,
    // A particle liquid's sim kernel passes (sim/liquid.wgsl): each
    // substep's move, each iteration's slide along the colliders.
    mvfx_kernelLiquidMove = 83,
    mvfx_kernelLiquidSlide = 84,
    // A particle liquid's own passes (liquid.wgsl): the grid's keys, each
    // iteration's multipliers and corrections, the velocities' gain,
    // viscosity, the curls, confinement and the scratch velocities kept.
    mvfx_kernelLiquidKeys = 85,
    mvfx_kernelLiquidMultipliers = 86,
    mvfx_kernelLiquidCorrections = 87,
    mvfx_kernelLiquidGain = 88,
    mvfx_kernelLiquidViscosity = 89,
    mvfx_kernelLiquidCurls = 90,
    mvfx_kernelLiquidConfine = 91,
    mvfx_kernelLiquidKeep = 92,
    // A liquid gas's own passes about the projection (liquid_gas.wgsl):
    // its particles keyed by cell and their runs, the cells marked (the
    // finest, then a coarse level a pass), the faces gathered, those of
    // liquid kept, a layer of the extension, the walls, the read back.
    mvfx_kernelLiquidGasKeys = 93,
    mvfx_kernelLiquidGasRuns = 94,
    mvfx_kernelLiquidGasMark = 95,
    mvfx_kernelLiquidGasCoarse = 96,
    mvfx_kernelLiquidGasGather = 97,
    mvfx_kernelLiquidGasKeep = 98,
    mvfx_kernelLiquidGasExtend = 99,
    mvfx_kernelLiquidGasWalls = 100,
    mvfx_kernelLiquidGasRead = 101,
    // A waves surface's step (water.wgsl): the pushes' sinks and the even
    // lift, a substep whole, the settle into the statistics record.
    mvfx_kernelWaterSink = 102,
    mvfx_kernelWaterSubstep = 103,
    mvfx_kernelWaterSettle = 104,
    // A surface's field written into a host's buffer (water_read.wgsl).
    mvfx_kernelWaterRead = 105,
    // A shallow surface's step (water.wgsl): its ground, fill and sources,
    // its pushes, a substep's faces, givers' scales and depths, its
    // settle.
    mvfx_kernelShallowStart = 106,
    mvfx_kernelShallowSpill = 107,
    mvfx_kernelShallowFaces = 108,
    mvfx_kernelShallowGiving = 109,
    mvfx_kernelShallowDepths = 110,
    mvfx_kernelShallowSettle = 111,
    // What a surface of waves' crossings sink, summed for the even lift
    // (water.wgsl).
    mvfx_kernelWaterCrossSum = 112,
    // A surface gas's passes (surface_gas.wgsl): its particles keyed by
    // bucket and their runs, each cell's distance, a smoothing pass.
    mvfx_kernelSurfaceKeys = 113,
    mvfx_kernelSurfaceRuns = 114,
    mvfx_kernelSurfaceField = 115,
    mvfx_kernelSurfaceSmooth = 116,
    // A surface sampled at a host's points (water_sample.wgsl).
    mvfx_kernelWaterSample = 117,
    // A gas's field sampled at a host's points (gas_sample.wgsl).
    mvfx_kernelGasSample = 118,
    // A surface's mesh (surface_mesh.wgsl): each block's counts, their
    // offsets, the vertices, the first refusal, the indices.
    mvfx_kernelMeshCount = 119,
    mvfx_kernelMeshOffsets = 120,
    mvfx_kernelMeshVertices = 121,
    mvfx_kernelMeshRefuse = 122,
    mvfx_kernelMeshIndices = 123,
    // An emitter's kept births spawned, the pass before its scatter
    // (sim.wgsl).
    mvfx_kernelScatterBirths = 124,
    // Kill births, scatter's births and event write for a rigid emitter
    // (sim.wgsl): apart, since a birth of theirs compiles a whole rigid
    // substep that no other emitter runs.
    mvfx_kernelKillRigidBirths = 125,
    mvfx_kernelScatterRigidBirths = 126,
    mvfx_kernelEventRigidWrite = 127,
    // Update for the particles a liquid gas carries (sim.wgsl).
    mvfx_kernelUpdateCarried = 128,
    // Update, kill births, scatter's births and event write for an emitter
    // whose particles collide (sim.wgsl).
    mvfx_kernelUpdateColliding = 129,
    mvfx_kernelKillCollidingBirths = 130,
    mvfx_kernelScatterCollidingBirths = 131,
    mvfx_kernelEventCollidingWrite = 132,
    // A cover's map: emptied (cover_cells.wgsl), its emitters' discs, its
    // frame, the discs drawn (cover.wgsl), its slices summed
    // (cover_cells.wgsl), the particles' depths read (cover_read.wgsl), and
    // the map written into a host's buffer (cover_map.wgsl).
    mvfx_kernelCoverClear = 133,
    mvfx_kernelCoverDiscs = 134,
    mvfx_kernelCoverFit = 135,
    mvfx_kernelCoverDraw = 136,
    mvfx_kernelCoverSum = 137,
    mvfx_kernelCoverRead = 138,
    mvfx_kernelCoverMap = 139,
    // Units for an emitter whose points collide (sim.wgsl).
    mvfx_kernelUnitsColliding = 140,
    // Rigid, the start of bodies that meet and kill births, for bodies of a
    // hull (sim.wgsl).
    mvfx_kernelRigidHulls = 141,
    mvfx_kernelRigidPairStartHulls = 142,
    mvfx_kernelKillHullBirths = 143,
    MVFX_KERNEL_COUNT
} mvfxKernel;

// The device an object runs on.
mrhiDevice* mvfxGpuDevice(const mvfxGpu* gpu);

// An object's pipeline for a kernel; a simulation takes its own through
// mvfxSimPipeline (sim_state.h).
mrhiComputePipelineId mvfxGpuPipeline(const mvfxGpu* gpu, mvfxKernel kernel);

// Marks the kernels an effect needs for its simulation: mvfx_success when
// all are built, mvfx_errorState while one is not, or why one failed.
mvfxResult mvfxTakeKernels(const mvfxGpu* gpu, const mvfxContext* context, mvfxEffectId effect,
                           bool needs[MVFX_KERNEL_COUNT]);

#endif
