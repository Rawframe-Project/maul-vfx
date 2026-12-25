// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A simulation's state, which its files share (sim.c, sim_records.c,
// sim_spawn.c, sim_mesh.c, sim_events.c, sim_grid.c, sim_contacts.c,
// sim_plexus.c, sim_self.c): an emitter's buffers, passes and numbers, and the
// simulation's own.

#ifndef MAUL_VFX_RHI_SRC_SIM_STATE_H
#define MAUL_VFX_RHI_SRC_SIM_STATE_H

#include "allocator.h"
#include "grids.h"
#include "kernels.h"
#include "numbers.h"
#include "record.h"
#include "records.h"
#include "refusal.h"
#include "sim_cover.h"
#include "sim_gas.h"
#include "sim_water.h"

#include "maul-rhi/frame.h"
#include "maul-vfx-rhi/sim.h"

// A split effect's lanes (sim_lanes.c).
typedef struct SimLanes SimLanes;

// The buffers of the step an emitter has: its numbers, its births, its
// particles in the buffer they are in and the other, its statistics
// record, which births have room, the scan's blocks with their boxes and
// growths, the grids its forces read, its events.
enum
{
    BUFFER_STEP = 0,
    BUFFER_BIRTHS = 1,
    BUFFER_CURRENT = 2,
    BUFFER_OTHER = 3,
    BUFFER_STATISTICS = 4,
    BUFFER_ACCEPTED = 5,
    BUFFER_BLOCKS = 6,
    BUFFER_GRIDS = 7,
    BUFFER_EVENTS = 8,
    BUFFER_COUNT = 9
};

// The passes of an emitter's step: the plan's bytes, then the kernels.
enum
{
    PASS_WRITE = 0,
    PASS_ROOM = 1,
    PASS_UPDATE = 2,
    PASS_KILL = 3,
    // Its units moved by substeps and its births of units killed whole
    // (sim/units.wgsl), when it has units; or its rigid particles moved by
    // substeps (sim/rigid.wgsl).
    PASS_UNITS = 4,
    PASS_REDUCE = 5,
    PASS_OFFSETS = 6,
    // Its kept births spawned, before the scatter places the rest.
    PASS_SCATTER_BIRTHS = 7,
    PASS_SCATTER = 8,
    // Its blocks' boxes taken again, when its contacts moved its particles.
    PASS_REBOX = 9,
    // Its births' ribbons, when it has ribbons.
    PASS_RIBBONS = 10,
    // Its points placed, when it is a beam.
    PASS_BEAM = 11,
    PASS_MEASURE = 12,
    // An emitter's events, when it writes any.
    PASS_EVENT_COUNT = 13,
    PASS_EVENT_OFFSETS = 14,
    PASS_EVENT_WRITE = 15,
    PASS_EVENT_VALUES = 16,
    // Its births from events, when it spawns from them, after the plan's
    // bytes: the source's events copied in, then the kernels.
    PASS_SPAWN_COPY = 17,
    PASS_SPAWN_COUNT = 18,
    PASS_SPAWN_SORT = 19,
    PASS_SPAWN_SCAN = 20,
    PASS_SPAWN_MERGE = 21,
    PASS_COUNT = 22
};

// The passes of an emitter's neighbor grid (sim_grid.c), after its room
// pass: its numbers' write, its keys, the sort's four radix passes
// (offsets and scatter each), its values, the query.
#define GRID_PASSES 12

// The words a rigid body takes in the blocks' buffer when its emitter's
// bodies meet each other (sim/rigid_pairs.wgsl): its fate over the step,
// its solve, its contacts with the world and its info beside them
// (FATE_WORDS, SOLID_WORDS, WORLD_WORDS, INFO_WORDS).
#define MVFX_RIGID_BODY_WORDS (16u + 28u + 1u + 8u * 18u + 12u)

// The words of a pair contact in the pool (sim/rigid_pairs.wgsl's
// PAIR_WORDS).
#define MVFX_RIGID_PAIR_WORDS 18u
// What a substep's parts hand on and the colours' first places
// (pairStateAt); a body's turns (turnAt) and what a run moves its two bodies
// by (moveAt).
#define MVFX_RIGID_STATE_WORDS (8u + 33u)
#define MVFX_RIGID_TURN_WORDS  5u
#define MVFX_RIGID_MOVE_WORDS  11u
// What a dispatch of the rigid pairs' search does (FIND_* in
// sim/rigid_pairs.wgsl), and the bodies it finds the pairs of at most.
#define MVFX_RIGID_COUNT       0u
#define MVFX_RIGID_PLACES      1u
#define MVFX_RIGID_WRITE       2u
#define MVFX_RIGID_FIND_ALL    3u
#define MVFX_RIGID_PART_BODIES 4096
// Which rounds a dispatch of the passes runs (PASS_*): one, or for an
// emitter whose bodies have room for at most MVFX_RIGID_FEW_CONTACTS
// contacts all of them.
#define MVFX_RIGID_PASS_ONE     0u
#define MVFX_RIGID_PASS_ALL     1u
#define MVFX_RIGID_FEW_CONTACTS 4096
// The parts of a substep that are one dispatch each (the start, the places,
// the colours, the 15 passes and the end), and how often a substep changes
// its kernel.
#define MVFX_RIGID_PARTS    19
#define MVFX_RIGID_SWITCHES 5

// How far apart the words lie that the step binds for the events of
// emitters that write none: the most a device asks of an offset.
#define MVFX_OWN_EVENTS_STRIDE 256u

// The passes of an emitter's particle contacts (sim_contacts.c), after
// its scatter: its numbers' write, its radii, its keys, the sort's four
// radix passes, a projection and its commit for each of the most
// iterations, its impulses and its kick.
#define CONTACT_PASSES (11 + 2 * MVFX_MAX_CONTACT_ITERATIONS + 2)

// The words of an emitter's contact numbers (contacts.wgsl's Contacts).
#define CONTACT_WORDS 12

// The buffers its contact passes bind (with its particles, statistics and
// grids): its record numbers (for its sizes over life), its contact
// numbers, its scratch words, its keys and indices, its digit counts and
// its counts.
enum
{
    CONTACT_RECORD = 0,
    CONTACT_NUMBERS = 1,
    CONTACT_SCRATCH = 2,
    CONTACT_SORT = 3,
    CONTACT_DIGITS = 4,
    CONTACT_COUNT = 5,
    CONTACT_BUFFERS = 6
};

// The passes of an emitter's plexus links (sim_plexus.c), after its
// bounds: its numbers' write (at the first step), its keys, the sort's
// four radix passes, its counts, its slots and its links.
#define PLEXUS_PASSES 13

// The words of an emitter's plexus numbers (plexus.wgsl's Plexus).
#define PLEXUS_WORDS 12

// The buffers its plexus passes bind (with its particles and statistics):
// its numbers, its keys and indices, its digit counts, its counts and
// slots, its links.
enum
{
    PLEXUS_NUMBERS = 0,
    PLEXUS_SORT = 1,
    PLEXUS_DIGITS = 2,
    PLEXUS_COUNTS = 3,
    PLEXUS_LINKS = 4,
    PLEXUS_BUFFERS = 5
};

// The passes of an emitter's units' self-collision (sim_self.c), in
// place of its unit pass: its numbers' write, its reach, its keys, the
// sort's four radix passes, its gather; then for each of the most
// substeps the unit pass's first half, the part, the commit and the unit
// pass's rest.
#define SELF_FIRST_PASSES 12
#define SELF_PASSES       (SELF_FIRST_PASSES + 4 * MVFX_MAX_SUBSTEPS)

// The buffers its self-collision passes bind (with its particles and
// statistics): its numbers, its scratch words, its keys and indices, its
// digit counts and its counts.
enum
{
    SELF_NUMBERS = 0,
    SELF_SCRATCH = 1,
    SELF_SORT = 2,
    SELF_DIGITS = 3,
    SELF_COUNT = 4,
    SELF_BUFFERS = 5
};

// The buffers of an emitter's particle liquid (sim_liquid.c): its
// numbers (liquid.wgsl's Liquid, MVFX_LIQUID_WORDS of them), its words
// (the sort's keys and indices, the multipliers, the scratch velocities
// and the curls) and its digit counts.
#define MVFX_LIQUID_WORDS 28
enum
{
    LIQUID_NUMBERS = 0,
    LIQUID_WORDS = 1,
    LIQUID_DIGITS = 2,
    LIQUID_BUFFERS = 3
};

// The buffers of an emitter's grid the grid passes bind (with its
// particles and statistics after the numbers): its numbers, its words,
// digit counts and count, its source's words and count.
enum
{
    GRID_NUMBERS = 0,
    GRID_WORDS = 1,
    GRID_DIGITS = 2,
    GRID_COUNT = 3,
    GRID_SOURCE_WORDS = 4,
    GRID_SOURCE_COUNT = 5,
    GRID_BUFFERS = 6
};

typedef struct Emitter
{
    // Its capacity, and how many particles its host queue holds; the
    // emitter whose events it spawns from (-1 for none), and the host
    // records its births buffer holds (its host queue's and its event
    // births').
    int32_t capacity;
    int32_t hostCapacity;
    int32_t spawnSource;
    int32_t hostRecords;
    // The words a particle takes: its arrays and the GPU's own.
    int32_t particleWords;
    mrhiBufferId particles[2];
    mrhiBufferId births;
    mrhiBufferId step;
    mrhiBufferId statistics;
    mrhiBufferId accepted;
    mrhiBufferId blocks;
    mrhiBufferId grids;
    // Its events' buffer, when it writes any, spawns from another's
    // (whose spawn region follows its own events) or is coupled to a water
    // surface; whether it writes any, whether its events' passes run (it
    // writes events or lists its crossings of a surface), and the numbers
    // the records kernel gives their values over life by (a record pass's),
    // with the frame's ids of what that pass binds beside the step's.
    mrhiBufferId events;
    bool writesEvents;
    bool scansEvents;
    // For units that tear and write tear events, the first word of their
    // tears' facts in the events buffer (after its spawn region); else 0.
    uint32_t tearFacts;
    // Whether its births join ribbons (the ribbons pass, and its words
    // after the births' marks), and whether they pin a head (its words in
    // the record).
    bool ribbons;
    bool pinsHead;
    // Whether its units tear (MVFX_GPU_TEAR_COUNT).
    bool tears;
    // Whether it is a beam, its points placed after the step.
    bool beam;
    // Its neighbor grid (sim_grid.c): its mask (0 for none: no emitter
    // queries it), what it does with one (MVFX_GRID_*, 0 for nothing) and
    // the emitter whose grid it queries; the grid's numbers, its keys and
    // indices with the values after them, its digit counts and the count
    // it holds; whether its numbers were all written and its count
    // emptied; the frame's ids of what its passes bind, its numbers, its
    // passes.
    uint32_t gridMask;
    uint32_t gridFlags;
    int32_t gridSource;
    mrhiBufferId gridNumbers;
    mrhiBufferId gridWords;
    mrhiBufferId gridDigits;
    mrhiBufferId gridCount;
    bool gridNumbersWritten;
    bool gridEmptied;
    mrhiResourceId gridResources[GRID_BUFFERS];
    uint32_t gridNumberWords[MVFX_GRID_WORDS];
    mrhiPassId gridPasses[GRID_PASSES];
    // Its particle contacts (sim_contacts.c): whether it has them and its
    // projections a step; its buffers; whether its numbers were all
    // written; the frame's ids of its buffers, its numbers, its passes.
    // Whether its particles are units (sim/units.wgsl), and the unit
    // pass's workgroups.
    bool units;
    uint32_t unitGroups;
    // Whether its particles are rigid bodies (sim/rigid.wgsl); whether
    // they meet each other (sim/rigid_pairs.wgsl), and the words their
    // arrays take in the blocks' buffer after the blocks'.
    bool rigid;
    bool rigidPairs;
    uint64_t rigidPairWords;
    bool contacts;
    int32_t contactIterations;
    mrhiBufferId contactBuffers[CONTACT_BUFFERS];
    bool contactWritten;
    mrhiResourceId contactResources[CONTACT_BUFFERS];
    uint32_t contactRecordWords[MVFX_RECORD_WORDS];
    uint32_t contactWords[CONTACT_WORDS];
    mrhiPassId contactPasses[CONTACT_PASSES];
    // Its units' self-collision (sim_self.c): whether it has it, its
    // substeps and the step's ticks; its buffers; the frame's ids of its
    // buffers, its numbers (written every step), its passes.
    // Its particle liquid (sim_liquid.c): whether it has one, its passes
    // a step (the numbers' write, then each substep's) and the frame's
    // ids of them, its buffers and the frame's ids of them, its numbers,
    // the step's ticks.
    bool liquid;
    int32_t liquidPassCount;
    mrhiPassId* liquidPasses;
    mrhiBufferId liquidBuffers[LIQUID_BUFFERS];
    mrhiResourceId liquidResources[LIQUID_BUFFERS];
    uint32_t liquidWords[MVFX_LIQUID_WORDS];
    int64_t liquidTicks;
    bool selfCollides;
    int32_t selfSubsteps;
    int64_t selfTicks;
    mrhiBufferId selfBuffers[SELF_BUFFERS];
    mrhiResourceId selfResources[SELF_BUFFERS];
    uint32_t selfWords[MVFX_SELF_WORDS];
    mrhiPassId selfPasses[SELF_PASSES];
    // Its plexus links (sim_plexus.c): whether it has them; its buffers;
    // whether its numbers were written, and whether this step writes
    // them; the frame's ids of its buffers, its numbers, its passes.
    bool plexus;
    mrhiBufferId plexusBuffers[PLEXUS_BUFFERS];
    bool plexusWritten;
    bool plexusWriting;
    mrhiResourceId plexusResources[PLEXUS_BUFFERS];
    uint32_t plexusWords[PLEXUS_WORDS];
    mrhiPassId plexusPasses[PLEXUS_PASSES];
    mrhiBufferId eventNumbers;
    uint32_t eventWords[MVFX_RECORD_WORDS];
    // Whether all its event numbers were written: after, only the words a
    // plan changes are.
    bool eventNumbersWritten;
    mrhiResourceId eventResources[4];
    mvfxGpuGrids gridLayout;
    // The particle buffer the last recorded step left them in.
    int32_t current;
    // The step added and not yet recorded: its passes, the buffers as the
    // frame has them, its numbers, its map for the record and the plan's
    // births.
    bool added;
    mrhiPassId passes[PASS_COUNT];
    mrhiResourceId resources[BUFFER_COUNT];
    uint32_t words[MVFX_STEP_WORDS];
    mvfxStepSpans spans;
    // Where the baked tables are in the grids buffer, and whether the
    // sources' block is uploaded.
    mvfxStepTables tables;
    bool sourcesWritten;
    uint32_t map[MVFX_RECORD_MAP_WORDS];
    uint32_t head[MVFX_RECORD_HEAD_WORDS];
    const mvfxPlannedBirth* plannedBirths;
    int32_t birthCount;
    // Its record passes of the frame open, and its sort's keys and indices
    // and digit counts when it sorts by place.
    mvfxRecordPasses records;
    mrhiBufferId sort;
    mrhiBufferId digits;
    // A mesh shape's region: its room in the grids buffer in bytes, the
    // host's copy the region is written from, the serial of the mesh
    // written there (0 for none yet), and the serial and bytes of one to
    // write at the next record (0 for none).
    uint32_t meshBytes;
    uint32_t* meshImage;
    uint64_t meshSerial;
    uint64_t meshPending;
    uint32_t meshPendingBytes;
    // A rigid hull's faces as words (mvfxStepTables' hullFaces), and how
    // many; none for other shapes.
    uint32_t* hullFaces;
    uint32_t hullFaceWords;
    // Its host births in the kernels' form, room for its host queue's.
    uint32_t* hostWords;
    int32_t hostCount;
    // For units held to the host's frames, the frames in the kernels' form
    // (room for the unit's attachFrameCapacity), how many the step has,
    // and their first byte in the births buffer.
    uint32_t* frameWords;
    int32_t frameCapacity;
    int32_t frameCount;
    uint64_t framesAt;
    // For units held to a source's particles, the source's capacity of
    // particles copied after the births (its live count, serials, places
    // and, where it stores them, orientations) and whether it turns.
    int32_t sourceCopy;
    bool sourceTurned;
    // Whether the step's plan cleared the instance; whether the step is a
    // frame's first while no frame has been recorded, which writes the
    // whole statistics record (mvfxWriteSimRecord); whether one has.
    bool cleared;
    bool first;
    bool zeroed;
    // The anchor its particles on the device are offsets from, once a step
    // has been recorded (placed), and the step's, which they are after it.
    double anchor[3];
    double anchorAfter[3];
    bool placed;
    // Whether nothing lives in it over the step (mvfxEmitterPlan.idle), and
    // whether the last step recorded was such a one: its buffers then hold
    // nothing and its record says so, and its passes are left out.
    bool idle;
    bool settled;
    // Whether the step may give births, and whether anything may kill one
    // on its way (mvfxBirthsMayDie): the passes only births need.
    bool bears;
    bool birthsMayDie;
    // Whether the step's passes are shared with other plain emitters.
    bool joined;
    // The gases its forces follow: each one's region in the grids buffer
    // that its current faces are copied to (UINT32_MAX for a gas it does
    // not follow), and for the step the first float of the faces copied
    // (UINT32_MAX to clear the region).
    uint32_t gasRooms[MVFX_MAX_GASES];
    uint32_t gasSources[MVFX_MAX_GASES];
    // The water surface it is coupled to (-1 for none), the region of the
    // grids buffer its current fields are copied to, and for the step the
    // first float of each field copied (UINT32_MAX to clear the region).
    int32_t water;
    uint32_t waterRoom;
    uint32_t waterSources[WATER_COPIES];
    // The first words of its crossings' facts and of their list in its
    // events buffer (UINT32_MAX for none: it is coupled to no surface).
    uint32_t crossingFacts;
    uint32_t crossingList;
} Emitter;

struct mvfxGpuSim
{
    mvfxAllocator allocator;
    mvfxGpu* gpu;
    // The kernels its effect needs (kernel_needs.h).
    bool needs[MVFX_KERNEL_COUNT];
    mrhiDevice* device;
    const mvfxContext* context;
    mvfxInstanceId instance;
    int32_t emitterCount;
    mvfxEmitterView views[MVFX_MAX_EMITTERS];
    // The order its emitters step in: each after the one it spawns from.
    int32_t order[MVFX_MAX_EMITTERS];
    Emitter emitters[MVFX_MAX_EMITTERS];
    // Its own 1-pixel depth and normal textures, bound where the host
    // gives none; the host's for the frame open (null ids for none); the
    // frame's ids of the two the step binds.
    mrhiTextureId ownDepth;
    mrhiTextureId ownNormals;
    mrhiResourceId hostDepth;
    mrhiResourceId hostNormals;
    mrhiResourceId bound[2];
    // The sRGB steps records write bytes by, and a word of its own a
    // record pass's count goes to where the host asks for none; words of
    // its own a record pass binds for the sort of an emitter that does
    // not sort.
    float srgb[MVFX_SRGB_STEPS];
    mrhiBufferId ownCount;
    mrhiBufferId ownSort;
    mrhiBufferId ownDigits;
    // Words of its own the step binds for the events of an emitter that
    // writes none, one an emitter MVFX_OWN_EVENTS_STRIDE bytes apart, so that
    // the dispatches of two share nothing written and may overlap; a grid's
    // three of its own the grid passes bind for an emitter that builds none.
    mrhiBufferId ownEvents;
    mrhiBufferId ownGrid[3];
    // Its gases, stepped after every emitter.
    int32_t gasCount;
    SimGas gases[MVFX_MAX_GASES];
    // Its water surfaces, stepped after every gas.
    int32_t waterCount;
    SimWater waters[MVFX_MAX_WATERS];
    // Its covers, worked out after the frame's last step (NULL for an effect
    // without).
    SimCovers* covers;
    // An effect that splits its steps (one with a liquid gas): its
    // emitters', gases' and surfaces' lanes of each step (sim_lanes.c), NULL for
    // another; the steps of the frame added and the one added or
    // recorded now (the last after them, the first before any).
    SimLanes* lanes;
    int32_t steps;
    int32_t step;
    // The clears the last step recorded had taken (mvfxEmitterPlan.clears),
    // and those of the frame's.
    uint32_t clears;
    uint32_t clearsAdded;
    // The bytes the last mvfxGpuSim_Record uploaded.
    uint64_t uploaded;
    // Whether it is being destroyed: its changing calls from its
    // allocator meanwhile are refused with mvfx_errorBusy.
    bool ending;
    // Whether a list of simulations being checked has named it.
    bool listed;
    // The device's first refusal to make an object while the simulation
    // is made (mvfxRhiRefusal); mvfx_success for none.
    mvfxResult refused;
};

// Whether the device made an object; its first refusal kept in the
// simulation's refused.
MVFX_NODISCARD static inline bool mvfxSimMade(mvfxGpuSim* sim, mrhiResult result)
{
    if (result != mrhi_success && sim->refused == mvfx_success)
    {
        sim->refused = mvfxRhiRefusal(result);
    }
    return result == mrhi_success;
}

// Why a part of the simulation was not made: the device's refusal, or
// else the allocator's failure.
static inline mvfxResult mvfxSimRefusal(const mvfxGpuSim* sim)
{
    return sim->refused != mvfx_success ? sim->refused : mvfx_errorCapacity;
}

// An effect's steps of a frame that splits (sim_lanes.c): its lanes made
// after its emitters and gases, and released before them; a dropped
// frame's undone before a frame is added; each step after the first
// entered while adding (the step before kept), false without lanes; the
// last kept before recording, each recalled to record it, and the
// simulation's own arrays back after.
MVFX_NODISCARD bool mvfxCreateSimLanes(mvfxGpuSim* sim);
void mvfxDestroySimLanes(mvfxGpuSim* sim);
void mvfxBeginSimSteps(mvfxGpuSim* sim);
MVFX_NODISCARD bool mvfxEnterSimStep(mvfxGpuSim* sim, int32_t step);
void mvfxStoreSimSteps(mvfxGpuSim* sim, int32_t steps);
void mvfxRecallSimStep(mvfxGpuSim* sim, int32_t step);
void mvfxEndSimSteps(mvfxGpuSim* sim);

// Prepares a frame before its steps (sim_frame.c): every emitter's grids
// of the instance's colliders and its mesh placed, the passes a dropped
// frame left cleared; the depth and normal textures bound.
mvfxResult mvfxPrepareSimFrame(mvfxGpuSim* sim);

// An emitter's plan, a gas's and a surface's, of the step the simulation
// adds (sim_lanes.c): the instance's plan of that step, or of its last
// when it holds fewer.
mvfxResult mvfxSimEmitterPlan(const mvfxGpuSim* sim, int32_t e, mvfxEmitterPlan* plan);
mvfxResult mvfxSimGasPlan(const mvfxGpuSim* sim, int32_t g, mvfxGasPlan* plan);
mvfxResult mvfxSimWaterPlan(const mvfxGpuSim* sim, int32_t w, mvfxWaterPlan* plan);

// A simulation's pipeline for a kernel; a null id, which every pass
// refuses, for one its effect's needs do not name, whatever other effects
// had built. So a kernel missing from kernel_needs.c fails the first frame
// that records it.
static inline mrhiComputePipelineId mvfxSimPipeline(const mvfxGpuSim* sim, mvfxKernel kernel)
{
    return sim->needs[kernel] ? mvfxGpuPipeline(sim->gpu, kernel) : (mrhiComputePipelineId){0};
}

// The bytes of an emitter's births; of the host records its births buffer
// holds after them; and the first byte of the plan's births staged after
// those for an emitter that spawns from events (its births are merged with
// the event births into the births' room).
static inline uint64_t mvfxSimBirthBytes(const Emitter* emitter)
{
    return 2u * (uint64_t)emitter->capacity * sizeof(mvfxPlannedBirth);
}

static inline uint64_t mvfxSimHostRecordBytes(const Emitter* emitter)
{
    return (uint64_t)emitter->hostRecords * MVFX_HOST_BIRTH_WORDS * 4u;
}

static inline uint64_t mvfxSimStagedBirths(const Emitter* emitter)
{
    return mvfxSimBirthBytes(emitter) + mvfxSimHostRecordBytes(emitter);
}

// Records a kernel's pass p over an emitter's buffers (sim_step.c), its root
// block 0; or a kernel in a pass of its own with these root words.
MVFX_NODISCARD bool mvfxRecordSimKernel(mvfxGpuSim* sim, const Emitter* emitter, int32_t p,
                                        mvfxKernel kernel, uint32_t groups);
MVFX_NODISCARD bool mvfxRecordSimDispatch(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                                          mvfxKernel kernel, uint32_t groups,
                                          const uint32_t root[4]);

// Sets a kernel over the emitter's buffers in a pass that has begun; records
// a dispatch of the pass's kernel with these root words (sim_step.c).
MVFX_NODISCARD bool mvfxSetSimKernel(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass,
                                     mvfxKernel kernel);
MVFX_NODISCARD bool mvfxDispatchSim(mvfxGpuSim* sim, mrhiPassId pass, uint32_t groups,
                                    const uint32_t root[4]);

// Whether an emitter's bodies that meet each other are few: a substep in
// five dispatches, which other emitters' may run beside.
MVFX_NODISCARD bool mvfxRigidFew(const mvfxEmitterView* view, int32_t capacity);

// Records the rigid pass of an emitter, groups for bodies alone; or in a pass
// that has begun those of several emitters whose bodies are few, the same
// part of each side by side (sim_rigid.c).
MVFX_NODISCARD bool mvfxRecordSimRigid(mvfxGpuSim* sim, const Emitter* emitter, uint32_t groups);
MVFX_NODISCARD bool mvfxRecordSimCrowds(mvfxGpuSim* const* sims, Emitter* const* emitters,
                                        int32_t count, mrhiPassId pass);

// The emitters' step order, each after the one it spawns from
// (sim_spawn.c); the pass copying a spawning emitter's source's events
// into its spawn region, added and recorded; its births from events
// recorded; its numbers for them written beside its step's.
void mvfxOrderSimEmitters(mvfxGpuSim* sim);
MVFX_NODISCARD bool mvfxAddSpawnCopyPass(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxRecordSpawn(mvfxGpuSim* sim, const Emitter* emitter, uint32_t groups);
mvfxResult mvfxSpawnStepNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);

// An emitter's units held to frames (sim_attach.c): the frames sized (the
// host's, or a source's particles copied); the bytes they take in the
// births buffer; the step's host frames staged and the frames' numbers
// written for a plan; the host frames' upload in the write pass; the copy
// of a source's particles recorded in the spawn copy pass.
mvfxResult mvfxSizeSimFrames(mvfxGpuSim* sim, const mvfxGpuSimDef* def, int32_t e,
                             int32_t capacity);
uint64_t mvfxSimFrameBytes(const Emitter* emitter);
void mvfxSimFrameNumbers(mvfxGpuSim* sim, Emitter* emitter, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxUploadSimFrames(mvfxGpuSim* sim, Emitter* emitter, mrhiPassId pass);
MVFX_NODISCARD bool mvfxRecordSourceCopy(mvfxGpuSim* sim, const Emitter* emitter, mrhiPassId pass);

// Records the writes of an emitter's statistics record (sim_records.c):
// its map and head, or after a clear and at the simulation's first step
// the whole record, every count 0, in one upload; false when the device
// refuses an upload.
MVFX_NODISCARD bool mvfxWriteSimRecord(mvfxGpuSim* sim, mrhiPassId pass, Emitter* emitter);
// The buffers of an emitter a host reads (sim_records.c), zeroed at the
// simulation's first step so nothing past their counts holds what the
// library did not write: both particle buffers and its events buffer.
// Their accesses appended to a write pass's at that step, and their
// clears recorded; false when the device refuses a clear.
void mvfxClearedSimBuffers(const Emitter* emitter, mrhiAccess* accesses, int32_t* count);
MVFX_NODISCARD bool mvfxClearSimBuffers(mvfxGpuSim* sim, mrhiPassId pass, const Emitter* emitter);

// An emitter's events (sim_events.c): its events buffer and numbers made
// at the simulation's creation (false when the device refuses); the
// numbers of their values over life written for a step's plan; what the
// pass giving them binds beside
// the step's buffers imported; that pass added; its numbers' writes
// recorded into the step's write pass; its kernels recorded, when it
// writes events.
MVFX_NODISCARD bool mvfxCreateSimEvents(mvfxGpuSim* sim, int32_t e);
void mvfxSimEventNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxImportEventValues(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxAddEventValuesPass(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxWriteEventNumbers(mvfxGpuSim* sim, mrhiPassId pass, Emitter* emitter);
MVFX_NODISCARD bool mvfxRecordSimEvents(mvfxGpuSim* sim, const Emitter* emitter, uint32_t blocks);

// An emitter's neighbor grid (sim_grid.c): what it does and its buffers
// made at the simulation's creation (false when the device refuses), and
// destroyed; its numbers written for a step's plan; its passes added
// after its room pass, the source's grid's ids taken from the source,
// which stepped first; recorded.
MVFX_NODISCARD bool mvfxCreateSimGrid(mvfxGpuSim* sim, int32_t e);
void mvfxDestroySimGrid(mvfxGpuSim* sim, Emitter* emitter);
void mvfxSimGridNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxAddSimGridPasses(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxRecordSimGrid(mvfxGpuSim* sim, Emitter* emitter);

// An emitter's particle contacts (sim_contacts.c): its buffers made at
// the simulation's creation (false when the device refuses), and
// destroyed; its numbers written for a step's plan; its passes added
// after its scatter; recorded.
MVFX_NODISCARD bool mvfxCreateSimContacts(mvfxGpuSim* sim, int32_t e);
void mvfxDestroySimContacts(mvfxGpuSim* sim, Emitter* emitter);
void mvfxSimContactNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxAddSimContactPasses(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxRecordSimContacts(mvfxGpuSim* sim, Emitter* emitter);

// An emitter's units' self-collision (sim_self.c): its buffers made at
// the simulation's creation (false when the device refuses), and
// destroyed; its numbers written for a step's plan; its passes added in
// place of the unit pass's, those of the unit pass's halves with the
// step's accesses (used, count of them); recorded.
MVFX_NODISCARD bool mvfxCreateSimSelf(mvfxGpuSim* sim, int32_t e);
void mvfxDestroySimSelf(mvfxGpuSim* sim, Emitter* emitter);
void mvfxSimSelfNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxAddSimSelfPasses(mvfxGpuSim* sim, Emitter* emitter, const mrhiAccess* used,
                                         int32_t count);
MVFX_NODISCARD bool mvfxRecordSimSelf(mvfxGpuSim* sim, Emitter* emitter);

// An emitter's plexus links (sim_plexus.c): its buffers made at the
// simulation's creation (false when the device refuses), and destroyed;
// its numbers taken from its plan; its passes added after its bounds;
// recorded.
MVFX_NODISCARD bool mvfxCreateSimPlexus(mvfxGpuSim* sim, int32_t e);
void mvfxDestroySimPlexus(mvfxGpuSim* sim, Emitter* emitter);
void mvfxSimPlexusNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxAddSimPlexusPasses(mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxRecordSimPlexus(mvfxGpuSim* sim, Emitter* emitter);

// An emitter's baked tables (sim_tables.c): its rigid hull's faces held as
// words (mvfx_errorCapacity when the allocator fails; none for another
// shape), then its tables placed after its grids.
mvfxResult mvfxHoldSimHullFaces(mvfxGpuSim* sim, const mvfxEmitterView* view, Emitter* emitter);
void mvfxLaySimTables(const mvfxEmitterView* view, Emitter* emitter);

// A particle liquid (sim_liquid.c): the passes an emitter's liquid takes
// a step at most (0 for none); made with its emitter (false when the
// device or the allocator refuses) and destroyed; its numbers for a plan;
// its passes added after the kill pass, the sim kernel's with the step's
// accesses, then recorded.
int32_t mvfxSimLiquidPasses(const mvfxEmitterView* view);
MVFX_NODISCARD bool mvfxCreateSimLiquid(mvfxGpuSim* sim, int32_t e);
void mvfxDestroySimLiquid(mvfxGpuSim* sim, Emitter* emitter);
void mvfxSimLiquidNumbers(mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan);
MVFX_NODISCARD bool mvfxAddSimLiquidPasses(mvfxGpuSim* sim, Emitter* emitter,
                                           const mrhiAccess* used, int32_t count);
MVFX_NODISCARD bool mvfxRecordSimLiquid(mvfxGpuSim* sim, Emitter* emitter);

// A mesh shape's region (sim_mesh.c): laid out after emitter e's tables,
// with the host's copy, at the simulation's creation (mvfx_errorStale for
// a mesh gone, mvfx_errorCapacity past MVFX_GPU_MESH_BYTES or when the
// allocator fails); readied for a step, written into the copy when the
// mesh's serial is not the region's (mvfx_errorCapacity past the room);
// its upload recorded into the step's write pass.
mvfxResult mvfxLaySimMesh(mvfxGpuSim* sim, const mvfxGpuSimDef* def, int32_t e);
mvfxResult mvfxPlaceSimMesh(mvfxGpuSim* sim, int32_t e);
MVFX_NODISCARD bool mvfxWriteSimMesh(mvfxGpuSim* sim, mrhiPassId pass, Emitter* emitter);

// Emitters following gases and water surfaces (sim_follow.c): a region of
// emitter e's grids for each gas its forces follow and for the surface it
// is coupled to, laid out after its tables; its gas
// forces' grid words, the region and the gas's cells; its coupling's
// words for a step's plan (sim.wgsl's water on); for a step, each gas's
// faces and the surface's fields as their last steps left them, none
// after a clear, taken before the gases' and surfaces' steps are added;
// the coupling's words uploaded into the step's numbers each step; their
// fields brought into the frame, each an access of the step's write pass;
// and the copies, or the regions cleared, recorded into that pass.
void mvfxLaySimFollow(mvfxGpuSim* sim, int32_t e);
void mvfxSimFollowGrids(const mvfxGpuSim* sim, int32_t e, uint32_t forceGrids[][5]);
void mvfxSimFollowWater(const mvfxGpuSim* sim, int32_t e, const mvfxEmitterPlan* plan,
                        uint32_t words[MVFX_WATER_COUPLING]);
void mvfxSimFollowSources(const mvfxGpuSim* sim, Emitter* emitter);
MVFX_NODISCARD bool mvfxWriteSimFollow(mvfxGpuSim* sim, mrhiPassId pass, mrhiResourceId step,
                                       const Emitter* emitter);
MVFX_NODISCARD bool mvfxImportSimFollow(mvfxGpuSim* sim, const Emitter* emitter,
                                        mrhiAccess* accesses, int32_t* count);
MVFX_NODISCARD bool mvfxCopySimFollow(mvfxGpuSim* sim, mrhiPassId pass, const Emitter* emitter);

#endif
