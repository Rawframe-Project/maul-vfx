// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A simulation's covers (sim_cover.c, cover.wgsl): a map for each of the
// effect's, worked out from the particles of the emitters in it after the
// frame's last step, and each particle's depth in it.

#ifndef MAUL_VFX_RHI_SRC_SIM_COVER_H
#define MAUL_VFX_RHI_SRC_SIM_COVER_H

#include "numbers.h"

#include "maul-rhi/frame.h"
#include "maul-vfx-rhi/sim.h"
#include "maul-vfx/plan.h"

typedef struct Emitter Emitter;

// The words of a cover's numbers (shared/cover_numbers.wgsl's Cover) and of its state
// before its cells (STATE_WORDS).
#define COVER_WORDS       60
#define COVER_STATE_WORDS 32

// The passes of a frame's covers, every cover's in each: the numbers'
// write, then the kernels'.
enum
{
    COVER_WRITE = 0,
    COVER_CLEAR = 1,
    COVER_DISCS = 2,
    COVER_FIT = 3,
    COVER_DRAW = 4,
    COVER_SUM = 5,
    COVER_READ = 6,
    COVER_PASSES = 7
};

// An emitter in a cover: its numbers there and its discs.
typedef struct CoverPart
{
    int32_t emitter;
    // Whether it took the frame's last step: one that holds nothing takes
    // none (mvfxEmitterPlan.idle), and hides nothing.
    bool stepped;
    mrhiBufferId numbers;
    mrhiBufferId discs;
    mrhiResourceId numbersId;
    mrhiResourceId discsId;
    // The frame's resources its particles are in.
    mrhiResourceId particles;
    mrhiResourceId statistics;
    mrhiResourceId grids;
    uint32_t words[COVER_WORDS];
} CoverPart;

// The words of a cover map's numbers (cover_map.wgsl's Ground).
#define COVER_MAP_WORDS 24

// A cover's map written into a host's buffers in the frame
// (mvfxGpuSim_AddCoverMap).
typedef struct CoverGround
{
    bool added;
    mrhiBufferId numbers;
    mrhiResourceId numbersId;
    mrhiResourceId cells;
    mrhiResourceId entries;
    mrhiPassId passes[2];
    uint32_t words[COVER_MAP_WORDS];
} CoverGround;

typedef struct SimCover
{
    int32_t size;
    int32_t slices;
    // Its state and its cells.
    mrhiBufferId map;
    mrhiResourceId mapId;
    // The emitters in it that have room; how many took the frame's last
    // step; whether the map holds nothing, with no size of cell held (not
    // when it was just made); and whether the frame's first pass empties
    // it.
    int32_t partCount;
    CoverPart parts[MVFX_MAX_EMITTERS];
    int32_t stepped;
    bool empty;
    bool begun;
    bool empties;
    // Its plan at the frame's last step, and at the last one recorded.
    mvfxCoverPlan taken;
    mvfxCoverPlan drawn;
    CoverGround ground;
} SimCover;

typedef struct SimCovers
{
    int32_t count;
    SimCover covers[MVFX_MAX_COVERS];
    // For each emitter in one: the numbers its sizes and colours over life
    // are read by, as a record pass's that writes no field.
    mrhiBufferId records[MVFX_MAX_EMITTERS];
    mrhiResourceId recordIds[MVFX_MAX_EMITTERS];
    uint32_t recordWords[MVFX_MAX_EMITTERS][MVFX_RECORD_WORDS];
    // The frame's passes, and whether it has them.
    bool added;
    mrhiPassId passes[COVER_PASSES];
} SimCovers;

// Makes the maps of an effect's covers and what its emitters need for
// them; nothing for one without.
mvfxResult mvfxCreateSimCovers(mvfxGpuSim* sim);
void mvfxDestroySimCovers(mvfxGpuSim* sim);

// Adds the frame's cover passes of simulations after their last steps', the
// one at work in *at, and records them with the maps for the ground.
mvfxResult mvfxAddSimCovers(mvfxGpuSim* const* sims, int32_t count, int32_t* at);
MVFX_NODISCARD bool mvfxRecordSimCovers(mvfxGpuSim* const* sims, int32_t count);

// The records its passes take in the frame's commands at most.
int64_t mvfxSimCoverRecords(const mvfxGpuSim* sim);

#endif
