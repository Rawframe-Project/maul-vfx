// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A planned instance on the GPU: what a simulation is made of, each
// emitter's buffers and what its steps read, and its end. Its steps are
// sim_step.c's.

#include "maul-vfx-rhi/sim.h"

#include "allocator.h"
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

#include <math.h>
#include <stdalign.h>
#include <string.h>

mvfxGpuSimDef mvfxDefaultGpuSimDef(void)
{
    return (mvfxGpuSimDef){.cookie = MVFX_GPU_SIM_DEF_COOKIE};
}

// The features the part runs (values over life are applied where
// particles are read, but for the rotation's speed, which it runs), the
// kinds of force (constant, wind, attractor, vortex, turbulence, vector
// field, gas, and the host's wind, which its plans hand over as a wind) and
// of collider (plane, sphere, box, heightfield, distance grid).
#define RUN_FEATURES                                                                               \
    (MVFX_FEATURE_INHERIT_VELOCITY | MVFX_FEATURE_FORCES | MVFX_FEATURE_COLLISION |                \
     MVFX_FEATURE_SIZE | MVFX_FEATURE_COLOR | MVFX_FEATURE_CUSTOM | MVFX_FEATURE_FRAME |           \
     MVFX_FEATURE_MESH_INDEX | MVFX_FEATURE_OVER_LIFE | MVFX_FEATURE_ANGLE |                       \
     MVFX_FEATURE_ORIENTATION | MVFX_FEATURE_DRAG_SCALE | MVFX_FEATURE_VELOCITY_MODULES |          \
     MVFX_FEATURE_KILL_RULES | MVFX_FEATURE_RATE_CURVE | MVFX_FEATURE_DISTANCE |                   \
     MVFX_FEATURE_HOST_SPAWN | MVFX_FEATURE_SORT | MVFX_FEATURE_EVENTS |                           \
     MVFX_FEATURE_EVENT_SPAWN | MVFX_FEATURE_RIBBON | MVFX_FEATURE_BEAM | MVFX_FEATURE_LIGHT |     \
     MVFX_FEATURE_NEIGHBORS | MVFX_FEATURE_STEERING | MVFX_FEATURE_PAIR_FORCE |                    \
     MVFX_FEATURE_CONTACTS | MVFX_FEATURE_PLEXUS | MVFX_FEATURE_UNITS | MVFX_FEATURE_RIGID |       \
     MVFX_FEATURE_GAS_SPLAT | MVFX_FEATURE_LIQUID | MVFX_FEATURE_WATER | MVFX_FEATURE_COVER)
#define RUN_FORCES    0xFFu
#define RUN_COLLIDERS 0x1Fu

// The least power of two at least n.
static uint64_t PowerAbove(uint64_t n)
{
    uint64_t p = 1u;
    while (p < n)
    {
        p <<= 1u;
    }
    return p;
}

// The words an emitter's rigid pairs take in the blocks' buffer after the
// blocks' (sim/rigid_pairs.wgsl): its bodies' words and the grid's sorted
// entries, the pool's room, the runs' four arrays and their two sorted
// lists, what a substep's parts hand on, the bodies' turns and the runs'
// moves; none for an emitter whose bodies do not meet each other.
static uint64_t RigidPairWords(const mvfxEmitterView* view, int32_t capacity)
{
    if (!view->rigid.enable || capacity <= 0 || !mvfxMeetsBodies(view))
    {
        return 0u;
    }
    uint64_t c = (uint64_t)capacity;
    uint64_t room = (uint64_t)view->rigid.maxBodyContacts * c;
    return MVFX_RIGID_BODY_WORDS * c + 2u * PowerAbove(c) + MVFX_RIGID_PAIR_WORDS * room +
           4u * room + 2u * PowerAbove(2u * room) + 2u * PowerAbove(room) + MVFX_RIGID_STATE_WORDS +
           MVFX_RIGID_TURN_WORDS * c + 2u * MVFX_RIGID_MOVE_WORDS * room;
}

// Whether the part runs an emitter; what it does not, in refusal.
MVFX_NODISCARD static bool Runs(const mvfxEmitterView* view, mvfxGpuRefusal* refusal)
{
    *refusal = (mvfxGpuRefusal){
        .gas = -1,
        .water = -1,
        .features =
            (view->features & ~RUN_FEATURES) |
            ((view->forceKinds & ~RUN_FORCES) != 0 ? MVFX_FEATURE_FORCES : 0) |
            ((view->colliderKinds & ~RUN_COLLIDERS) != 0 || view->enableSceneQueries
                 ? MVFX_FEATURE_COLLISION
                 : 0) |
            // Contacts see the particles a step kills, and move births
            // after ribbons and beams take their places.
            ((view->features & MVFX_FEATURE_CONTACTS) != 0 &&
                     (view->kills ||
                      (view->features & (MVFX_FEATURE_RIBBON | MVFX_FEATURE_BEAM)) != 0)
                 ? MVFX_FEATURE_CONTACTS
                 : 0) |
            // Rigid particles are killed by their strikes' life
            // alone.
            ((view->features & MVFX_FEATURE_RIGID) != 0 && view->kills ? MVFX_FEATURE_RIGID : 0),
    };
    return refusal->features == 0;
}

// Reads the effect's emitters' views; false with a status when one is
// gone or not run.
static mvfxResult ReadViews(mvfxGpuSim* sim, mvfxEffectId effect, mvfxGpuRefusal* refusal)
{
    for (int32_t e = 0; e < MVFX_MAX_EMITTERS; ++e)
    {
        mvfxResult result = mvfxEffect_GetEmitterView(sim->context, effect, e, &sim->views[e]);
        if (result == mvfx_errorInvalid)
        {
            break;
        }
        if (result != mvfx_success)
        {
            return result;
        }
        sim->emitterCount = e + 1;
        if (!Runs(&sim->views[e], refusal))
        {
            refusal->emitter = e;
            return mvfx_errorUnsupported;
        }
    }
    *refusal = (mvfxGpuRefusal){.emitter = -1, .gas = -1, .water = -1};
    mvfxOrderSimEmitters(sim);
    return mvfx_success;
}

// Creates a buffer of size bytes and usages; false when the device refuses.
MVFX_NODISCARD static bool CreateBuffer(mvfxGpuSim* sim, uint64_t size, mrhiBufferUsage usage,
                                        mrhiBufferId* out)
{
    mrhiBufferDef def = mrhiDefaultBufferDef();
    def.size = size;
    def.usage = usage;
    return mvfxSimMade(sim, mrhiCreateBuffer(sim->device, &def, out));
}

// The bytes of an emitter's host queue's particles.
static uint64_t HostBytes(const Emitter* emitter)
{
    return (uint64_t)emitter->hostCapacity * MVFX_HOST_BIRTH_WORDS * 4u;
}

// The words of an emitter's births' marks (two a particle slot), and for
// one whose births join ribbons the ribbons pass's words after them
// (rhi/kernels/sim/ribbons.wgsl): where each birth went, its two places
// (six words a birth), eight arrays over the appended, a word of head and
// a window of 256. For rigid bodies then each birth as its pass moved it
// (newbornAt in rhi/kernels/sim/births.wgsl).
static uint64_t AcceptedWords(const Emitter* emitter, const mvfxEmitterView* view)
{
    uint64_t c = (uint64_t)emitter->capacity;
    uint64_t strike = (view->events & mvfx_eventMaskCollision) != 0 ? 10u : 0u;
    uint64_t newborns = emitter->rigid ? 2u * c * (19u + strike) : 0u;
    return (emitter->ribbons ? 24u * c + 1u + 256u : 2u * c) + newborns;
}

// Creates an emitter's buffers for its capacity.
MVFX_NODISCARD static bool CreateBuffers(mvfxGpuSim* sim, Emitter* emitter)
{
    uint64_t c = (uint64_t)emitter->capacity;
    mrhiBufferUsage particles =
        mrhi_bufferStorage | mrhi_bufferCopySource | mrhi_bufferCopyDestination;
    mrhiBufferUsage written = mrhi_bufferStorage | mrhi_bufferCopyDestination;
    uint64_t words = (uint64_t)emitter->particleWords;
    return CreateBuffer(sim, c * words * 4u, particles, &emitter->particles[0]) &&
           CreateBuffer(sim, c * words * 4u, particles, &emitter->particles[1]) &&
           CreateBuffer(sim, emitter->framesAt + mvfxSimFrameBytes(emitter), written,
                        &emitter->births) &&
           CreateBuffer(sim, MVFX_STEP_WORDS * 4u, mrhi_bufferUniform | mrhi_bufferCopyDestination,
                        &emitter->step) &&
           CreateBuffer(sim, MVFX_GPU_STATISTICS_WORDS * 4u, written | mrhi_bufferCopySource,
                        &emitter->statistics) &&
           CreateBuffer(
               sim, AcceptedWords(emitter, &sim->views[emitter - sim->emitters]) * sizeof(uint32_t),
               mrhi_bufferStorage, &emitter->accepted) &&
           CreateBuffer(sim,
                        (8u * mvfxScanBlocks(emitter->capacity) + emitter->rigidPairWords) *
                            sizeof(uint32_t),
                        mrhi_bufferStorage, &emitter->blocks) &&
           CreateBuffer(sim, 4u * (emitter->gridLayout.words > 0 ? emitter->gridLayout.words : 1u),
                        written, &emitter->grids);
}

// Creates an emitter's sort buffers when it sorts by place or is drawn
// as ribbons: keys and indices twice over its blocks (and for ribbons the
// chains' words after them), and two sets of digit counts. One that
// carries lights alone takes digit counts of two words a block (its
// lights' counts and offsets); one of sheets alone a sort buffer of two
// words a particle and one (ribbon_records/sheets.wgsl's quads' places
// and sheets' offsets, the sheets that fit).
MVFX_NODISCARD static bool CreateSortBuffers(mvfxGpuSim* sim, const mvfxEmitterView* view,
                                             Emitter* emitter)
{
    bool ribbons = view->ribbon.ids != mvfx_ribbonNone;
    bool sheets = view->unitPoints > 1 && view->unit.kind == mvfx_unitSheet;
    uint64_t blocks = mvfxSortBlocks(emitter->capacity);
    if (mvfxRecordOrder(view) != MVFX_ORDER_SORTED && !ribbons)
    {
        return (!view->light.enable || CreateBuffer(sim, 2u * (blocks > 0 ? blocks : 1u) * 4u,
                                                    mrhi_bufferStorage, &emitter->digits)) &&
               (!sheets || CreateBuffer(sim, 4u * (2u * (uint64_t)emitter->capacity + 1u),
                                        mrhi_bufferStorage, &emitter->sort));
    }
    uint64_t words = ribbons ? MVFX_RIBBON_SORT_WORDS : 4u;
    return CreateBuffer(sim, 4u * words * blocks * MVFX_SORT_BLOCK, mrhi_bufferStorage,
                        &emitter->sort) &&
           CreateBuffer(sim, 2u * 256u * blocks * 4u, mrhi_bufferStorage, &emitter->digits);
}

// Creates the simulation's own 1-pixel textures.
MVFX_NODISCARD static bool CreateTextures(mvfxGpuSim* sim)
{
    mrhiTextureDef def = mrhiDefaultTextureDef();
    def.width = 1;
    def.height = 1;
    def.usage = mrhi_textureSampled;
    def.format = mrhi_formatDepth32Float;
    bool made = mvfxSimMade(sim, mrhiCreateTexture(sim->device, &def, &sim->ownDepth));
    def.format = mrhi_formatRgba32Float;
    return made && mvfxSimMade(sim, mrhiCreateTexture(sim->device, &def, &sim->ownNormals));
}

static_assert(MVFX_GPU_EVENT_WORDS == MVFX_EVENT_WORDS, "an event's words, as the kernel's");
static_assert(MVFX_GPU_EVENTS_WRITTEN == MVFX_RECORD_EVENTS, "the events' count, as the record's");
static_assert(MVFX_GPU_EVENT_SERIALS == MVFX_RECORD_EVENT_SERIALS,
              "the event births' serials, as the record's");

// Allocates an emitter's staging of its host births and its host's
// frames, as many as it holds.
static mvfxResult AllocateStaging(mvfxGpuSim* sim, Emitter* emitter)
{
    if (emitter->hostCapacity > 0)
    {
        emitter->hostWords = mvfxRhiAllocate(&sim->allocator, HostBytes(emitter), 4);
    }
    if (emitter->frameCapacity > 0)
    {
        emitter->frameWords = mvfxRhiAllocate(&sim->allocator, mvfxSimFrameBytes(emitter), 4);
    }
    bool held = (emitter->hostCapacity == 0 || emitter->hostWords != nullptr) &&
                (emitter->frameCapacity == 0 || emitter->frameWords != nullptr);
    return held ? mvfx_success : mvfx_errorCapacity;
}

// Sizes an emitter's memory by its plan and makes it: the host's
// particles' words, the grids and tables laid out, the buffers.
static mvfxResult PrepareEmitter(mvfxGpuSim* sim, const mvfxGpuSimDef* def, int32_t e)
{
    Emitter* emitter = &sim->emitters[e];
    mvfxEmitterPlan plan;
    mvfxResult result = mvfxInstance_GetEmitterStepPlan(def->context, def->instance, e, 0, &plan);
    emitter->capacity = plan.capacity;
    emitter->hostCapacity = plan.capacity > 0 ? sim->views[e].hostSpawnCapacity : 0;
    const mvfxEventSpawn* spawn = &sim->views[e].eventSpawn;
    emitter->spawnSource = spawn->enable ? spawn->source : -1;
    // Event births past the births' room are never written.
    int32_t room = 2 * plan.capacity;
    emitter->hostRecords = emitter->hostCapacity +
                           (spawn->enable ? (spawn->capacity < room ? spawn->capacity : room) : 0);
    // The host's frames after the births, the host records and a spawning
    // emitter's staged births.
    emitter->framesAt =
        mvfxSimStagedBirths(emitter) + (spawn->enable ? mvfxSimBirthBytes(emitter) : 0);
    emitter->particleWords = sim->views[e].arrays.count + MVFX_GPU_OWN_WORDS;
    emitter->ribbons = sim->views[e].ribbon.ids != mvfx_ribbonNone;
    emitter->tears = sim->views[e].unitPoints > 1 && sim->views[e].unit.tearStrain > 0.0f;
    emitter->beam = sim->views[e].beam.enable;
    // A unit a workgroup of the unit pass, at most a dispatch's.
    int32_t points = sim->views[e].unitPoints;
    emitter->units = points > 1 && plan.capacity > 0;
    emitter->rigid = sim->views[e].rigid.enable && plan.capacity > 0;
    emitter->rigidPairWords = RigidPairWords(&sim->views[e], plan.capacity);
    emitter->rigidPairs = emitter->rigidPairWords > 0u;
    int32_t units = points > 1 ? plan.capacity / points : 0;
    emitter->unitGroups = (uint32_t)(units < 65535 ? (units > 0 ? units : 1) : 65535);
    emitter->pinsHead = sim->views[e].ribbon.pinHead;
    emitter->gridMask = plan.gridMask;
    result = result == mvfx_success ? mvfxSizeSimFrames(sim, def, e, plan.capacity) : result;
    result = result == mvfx_success ? AllocateStaging(sim, emitter) : result;
    result = result == mvfx_success ? mvfxHoldSimHullFaces(sim, &sim->views[e], emitter) : result;
    uint32_t hostWords = (uint32_t)((def->hostGridBytes + 3) / 4);
    if (result == mvfx_success &&
        !mvfxLayGrids(def->context, sim->views[e].forceGrids, sim->views[e].colliderGrids,
                      hostWords, &emitter->gridLayout))
    {
        result = mvfx_errorStale;
    }
    if (result == mvfx_success)
    {
        mvfxLaySimTables(&sim->views[e], emitter);
        mvfxLaySimFollow(sim, e);
    }
    if (result == mvfx_success && emitter->capacity > 0 &&
        sim->views[e].shape.kind == mvfx_shapeMesh)
    {
        result = mvfxLaySimMesh(sim, def, e);
    }
    if (result == mvfx_success && emitter->capacity > 0 &&
        (!CreateBuffers(sim, emitter) ||
         !mvfxSimMade(sim, mvfxCreateRecordBuffers(sim->device, &emitter->records)) ||
         !CreateSortBuffers(sim, &sim->views[e], emitter) || !mvfxCreateSimEvents(sim, e) ||
         !mvfxCreateSimGrid(sim, e) || !mvfxCreateSimContacts(sim, e) ||
         !mvfxCreateSimPlexus(sim, e) || !mvfxCreateSimSelf(sim, e) ||
         !mvfxCreateSimLiquid(sim, e)))
    {
        result = mvfxSimRefusal(sim);
    }
    return result;
}

// Whether a def is one a simulation can be made from.
MVFX_NODISCARD static bool IsDefValid(const mvfxGpuSimDef* def)
{
    return def->cookie == MVFX_GPU_SIM_DEF_COOKIE && def->context != nullptr &&
           def->gpu != nullptr && mvfxRhiIsAllocatorValid(&def->allocator);
}

// Reads an effect's emitters, gases and surfaces into a simulation and
// makes each one's buffers; a part it does not run named in refusal.
static mvfxResult CreateParts(mvfxGpuSim* sim, const mvfxGpuSimDef* def, mvfxGpuRefusal* refusal)
{
    mvfxResult result = ReadViews(sim, def->effect, refusal);
    result = result == mvfx_success ? mvfxReadSimGases(sim, def->effect, &refusal->gas) : result;
    result = result == mvfx_success ? mvfxReadSimWaters(sim, def->effect) : result;
    // After what the part does not run, so a host learns that first.
    result = result == mvfx_success
                 ? mvfxTakeKernels(sim->gpu, def->context, def->effect, sim->needs)
                 : result;
    for (int32_t e = 0; result == mvfx_success && e < sim->emitterCount; ++e)
    {
        result = PrepareEmitter(sim, def, e);
    }
    for (int32_t g = 0; result == mvfx_success && g < sim->gasCount; ++g)
    {
        result = mvfxCreateSimGas(sim, &sim->gases[g], (uint32_t)((def->hostGridBytes + 3) / 4))
                     ? mvfx_success
                     : mvfxSimRefusal(sim);
    }
    for (int32_t w = 0; result == mvfx_success && w < sim->waterCount; ++w)
    {
        result = mvfxCreateSimWater(sim, &sim->waters[w], (uint32_t)((def->hostGridBytes + 3) / 4))
                     ? mvfx_success
                     : mvfxSimRefusal(sim);
    }
    return result == mvfx_success ? mvfxCreateSimCovers(sim) : result;
}

mvfxResult mvfxCreateGpuSim(const mvfxGpuSimDef* def, mvfxGpuSim** simOut,
                            mvfxGpuRefusal* refusalOut)
{
    mvfxGpuRefusal refusal = {.emitter = -1, .gas = -1, .water = -1};
    if (simOut != nullptr)
    {
        *simOut = nullptr;
    }
    if (refusalOut != nullptr)
    {
        *refusalOut = refusal;
    }
    if (def == nullptr || simOut == nullptr || !IsDefValid(def))
    {
        return mvfx_errorInvalid;
    }
    mvfxEmitterPlan plan;
    mvfxResult planned = mvfxInstance_GetEmitterStepPlan(def->context, def->instance, 0, 0, &plan);
    if (planned != mvfx_success)
    {
        return planned == mvfx_errorUnsupported ? mvfx_errorInvalid : planned;
    }
    mvfxGpuSim* sim = mvfxRhiAllocate(&def->allocator, sizeof *sim, alignof(mvfxGpuSim));
    if (sim == nullptr)
    {
        return mvfx_errorCapacity;
    }
    // Zeroed in place, field by field: a compound literal of the 2 MB
    // struct would be built on the stack first in an unoptimized build,
    // past a Windows thread's 1 MB.
    memset(sim, 0, sizeof *sim);
    sim->allocator = def->allocator;
    sim->gpu = def->gpu;
    sim->device = mvfxGpuDevice(def->gpu);
    sim->context = def->context;
    sim->instance = def->instance;
    mvfxResult result = CreateParts(sim, def, &refusal);
    if (result == mvfx_success && !mvfxCreateSimLanes(sim))
    {
        result = mvfx_errorCapacity;
    }
    mvfxGetSrgbSteps(sim->srgb);
    if (result == mvfx_success &&
        (!CreateTextures(sim) ||
         !CreateBuffer(sim, 4u * MVFX_GPU_RIBBON_COUNTS, mrhi_bufferStorage, &sim->ownCount) ||
         !CreateBuffer(sim, 4, mrhi_bufferStorage, &sim->ownSort) ||
         !CreateBuffer(sim, 4, mrhi_bufferStorage, &sim->ownDigits) ||
         !CreateBuffer(sim, (uint64_t)(sim->emitterCount + 1) * MVFX_OWN_EVENTS_STRIDE,
                       mrhi_bufferStorage, &sim->ownEvents) ||
         !CreateBuffer(sim, 4, mrhi_bufferStorage, &sim->ownGrid[0]) ||
         !CreateBuffer(sim, 4, mrhi_bufferStorage, &sim->ownGrid[1]) ||
         !CreateBuffer(sim, 4, mrhi_bufferStorage, &sim->ownGrid[2])))
    {
        result = mvfxSimRefusal(sim);
    }
    if (result != mvfx_success)
    {
        mvfxDestroyGpuSim(sim);
        if (refusalOut != nullptr)
        {
            *refusalOut = refusal;
        }
        return result;
    }
    *simOut = sim;
    return mvfx_success;
}

// Destroys a buffer the simulation made; a null id was never made.
static void DestroyBuffer(mvfxGpuSim* sim, mrhiBufferId buffer)
{
    if (buffer.index1 != 0)
    {
        (void)mrhiDestroyBuffer(sim->device, buffer);
    }
}

void mvfxDestroyGpuSim(mvfxGpuSim* sim)
{
    if (sim == nullptr || sim->ending)
    {
        return;
    }
    sim->ending = true;
    mvfxDestroySimLanes(sim);
    for (int32_t e = 0; e < sim->emitterCount; ++e)
    {
        Emitter* emitter = &sim->emitters[e];
        DestroyBuffer(sim, emitter->particles[0]);
        DestroyBuffer(sim, emitter->particles[1]);
        DestroyBuffer(sim, emitter->births);
        DestroyBuffer(sim, emitter->step);
        DestroyBuffer(sim, emitter->statistics);
        DestroyBuffer(sim, emitter->accepted);
        DestroyBuffer(sim, emitter->blocks);
        DestroyBuffer(sim, emitter->grids);
        mvfxDestroyRecordBuffers(sim->device, &emitter->records);
        DestroyBuffer(sim, emitter->sort);
        DestroyBuffer(sim, emitter->digits);
        DestroyBuffer(sim, emitter->events);
        DestroyBuffer(sim, emitter->eventNumbers);
        mvfxDestroySimGrid(sim, emitter);
        mvfxDestroySimContacts(sim, emitter);
        mvfxDestroySimPlexus(sim, emitter);
        mvfxDestroySimSelf(sim, emitter);
        mvfxDestroySimLiquid(sim, emitter);
        mvfxRhiRelease(&sim->allocator, emitter->hostWords, HostBytes(emitter), 4);
        mvfxRhiRelease(&sim->allocator, emitter->frameWords, mvfxSimFrameBytes(emitter), 4);
        mvfxRhiRelease(&sim->allocator, emitter->meshImage, emitter->meshBytes, 4);
        mvfxRhiRelease(&sim->allocator, emitter->hullFaces, 4u * emitter->hullFaceWords, 4);
    }
    for (int32_t g = 0; g < sim->gasCount; ++g)
    {
        mvfxDestroySimGas(sim, &sim->gases[g]);
    }
    for (int32_t w = 0; w < sim->waterCount; ++w)
    {
        mvfxDestroySimWater(sim, &sim->waters[w]);
    }
    mvfxDestroySimCovers(sim);
    DestroyBuffer(sim, sim->ownCount);
    DestroyBuffer(sim, sim->ownSort);
    DestroyBuffer(sim, sim->ownDigits);
    DestroyBuffer(sim, sim->ownEvents);
    for (int32_t g = 0; g < 3; ++g)
    {
        DestroyBuffer(sim, sim->ownGrid[g]);
    }
    mrhiTextureId textures[2] = {sim->ownDepth, sim->ownNormals};
    for (int32_t t = 0; t < 2; ++t)
    {
        if (textures[t].index1 != 0)
        {
            (void)mrhiDestroyTexture(sim->device, textures[t]);
        }
    }
    mvfxAllocator allocator = sim->allocator;
    mvfxRhiRelease(&allocator, sim, sizeof *sim, alignof(mvfxGpuSim));
}
