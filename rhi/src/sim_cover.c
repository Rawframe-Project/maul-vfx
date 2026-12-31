// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A simulation's covers on the GPU (cover.wgsl), after the frame's last
// step: every cover's numbers written, its map emptied, its emitters'
// discs taken and its frame fitted about them, the discs drawn, the slices
// summed, and each particle's depth read into its words. The covers of all
// simulations that a host steps in one call share these seven passes, up to
// BATCH_SIMS at a time: two of them write nothing in common, so they overlap.

#include "sim_cover.h"

#include "kernels.h"
#include "records.h"
#include "sim_state.h"
#include "upload.h"

#include "maul-rhi/encoder.h"
#include "maul-vfx/plan.h"

#include <math.h>
#include <stdalign.h>
#include <string.h>

// The most bindings of a cover's kernel, cover.wgsl's: the emitter's record
// numbers, its particles, its statistics, its grids (the curves), its
// discs, the map, the cover's numbers.
#define COVER_BINDINGS 7

// A disc's words.
#define DISC_WORDS 5u

// The most workgroups a dispatch takes along one axis.
#define MOST_GROUPS 65535

MVFX_NODISCARD static bool CreateBuffer(mvfxGpuSim* sim, uint64_t size, mrhiBufferUsage usage,
                                        mrhiBufferId* out)
{
    mrhiBufferDef def = mrhiDefaultBufferDef();
    def.size = size;
    def.usage = usage;
    return mvfxSimMade(sim, mrhiCreateBuffer(sim->device, &def, out));
}

// The bytes of a cover's state and cells.
static uint64_t MapBytes(const SimCover* cover)
{
    uint64_t cells = (uint64_t)cover->size * (uint64_t)cover->size * (uint64_t)cover->slices;
    return 4u * (COVER_STATE_WORDS + cells);
}

// Makes a cover's map, and what each of its emitters that has room needs.
MVFX_NODISCARD static bool CreateCover(mvfxGpuSim* sim, int32_t c)
{
    static const mrhiBufferUsage numbers = mrhi_bufferUniform | mrhi_bufferCopyDestination;
    SimCovers* covers = sim->covers;
    SimCover* cover = &covers->covers[c];
    bool made = CreateBuffer(
        sim, MapBytes(cover),
        mrhi_bufferStorage | mrhi_bufferCopySource | mrhi_bufferCopyDestination, &cover->map);
    made = made && CreateBuffer(sim, COVER_MAP_WORDS * 4u, numbers, &cover->ground.numbers);
    for (int32_t e = 0; made && e < sim->emitterCount; ++e)
    {
        if ((sim->views[e].cover.covers >> (uint32_t)c & 1u) == 0u ||
            sim->emitters[e].capacity == 0)
        {
            continue;
        }
        CoverPart* part = &cover->parts[cover->partCount++];
        part->emitter = e;
        made = CreateBuffer(sim, COVER_WORDS * 4u, numbers, &part->numbers) &&
               CreateBuffer(sim, 4u * DISC_WORDS * (uint64_t)sim->emitters[e].capacity,
                            mrhi_bufferStorage, &part->discs) &&
               (covers->records[e].index1 != 0 ||
                CreateBuffer(sim, MVFX_RECORD_WORDS * 4u, numbers, &covers->records[e]));
    }
    return made;
}

mvfxResult mvfxCreateSimCovers(mvfxGpuSim* sim)
{
    for (int32_t c = 0; c < MVFX_MAX_COVERS; ++c)
    {
        mvfxCoverPlan plan;
        mvfxResult result = mvfxInstance_GetCoverPlan(sim->context, sim->instance, c, &plan);
        if (result != mvfx_success)
        {
            return result == mvfx_errorInvalid ? mvfx_success : result;
        }
        if (sim->covers == nullptr)
        {
            sim->covers = mvfxRhiAllocate(&sim->allocator, sizeof *sim->covers, alignof(SimCovers));
            if (sim->covers == nullptr)
            {
                return mvfx_errorCapacity;
            }
            memset(sim->covers, 0, sizeof *sim->covers);
        }
        sim->covers->count = c + 1;
        sim->covers->covers[c].size = plan.size;
        sim->covers->covers[c].slices = plan.slices;
        if (!CreateCover(sim, c))
        {
            return mvfxSimRefusal(sim);
        }
    }
    return mvfx_success;
}

static void DestroyBuffer(mvfxGpuSim* sim, mrhiBufferId buffer)
{
    if (buffer.index1 != 0)
    {
        (void)mrhiDestroyBuffer(sim->device, buffer);
    }
}

void mvfxDestroySimCovers(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    if (covers == nullptr)
    {
        return;
    }
    for (int32_t c = 0; c < covers->count; ++c)
    {
        SimCover* cover = &covers->covers[c];
        DestroyBuffer(sim, cover->map);
        DestroyBuffer(sim, cover->ground.numbers);
        for (int32_t p = 0; p < cover->partCount; ++p)
        {
            DestroyBuffer(sim, cover->parts[p].numbers);
            DestroyBuffer(sim, cover->parts[p].discs);
        }
    }
    for (int32_t e = 0; e < sim->emitterCount; ++e)
    {
        DestroyBuffer(sim, covers->records[e]);
    }
    mvfxRhiRelease(&sim->allocator, covers, sizeof *covers, alignof(SimCovers));
    sim->covers = nullptr;
}

// The workgroups of 64 invocations, a stride apart, over so many items.
static uint32_t GroupsOf(int64_t items, int64_t group)
{
    int64_t groups = (items + group - 1) / group;
    return (uint32_t)(groups < 1 ? 1 : groups < MOST_GROUPS ? groups : MOST_GROUPS);
}

// A place along an edge times a quarter step's factor, as the kernel takes
// it apart: a mantissa of 53 bits, two's complement in two words, and its
// exponent.
static void OriginWords(double value, uint32_t out[4])
{
    int exponent = 0;
    double mantissa = ldexp(frexp(value, &exponent), 53);
    uint64_t bits = (uint64_t)(int64_t)mantissa;
    out[0] = (uint32_t)bits;
    out[1] = (uint32_t)(bits >> 32u);
    out[2] = (uint32_t)(exponent - 53);
    out[3] = 0u;
}

// The invocations that share the drawing of a disc: as many cells to each
// whatever the map's size, 4 of them at 64 cells a side, 16 at the largest,
// 128. The card so does not wait for the widest disc. Each costs its start,
// so many particles, which keep the card busy by themselves, share less:
// at most 2^15 invocations, or one for each particle.
static int32_t PartsOf(int32_t side, int32_t capacity)
{
    int32_t parts = side * side / 1024;
    int32_t most = 32768 / capacity;
    parts = parts < most ? parts : most;
    return parts < 1 ? 1 : parts;
}

// A cover's numbers for one of its emitters.
static void CoverNumbers(const mvfxGpuSim* sim, const mvfxCoverPlan* plan, CoverPart* part,
                         int32_t c)
{
    static const double quarters[4] = {1.0, 0x1.306fe0a31b715p+0, 0x1.6a09e667f3bcdp+0,
                                       0x1.ae89f995ad3adp+0};
    const mvfxEmitterView* view = &sim->views[part->emitter];
    uint32_t* words = part->words;
    memset(words, 0, sizeof part->words);
    words[0] = (uint32_t)plan->size;
    words[1] = (uint32_t)plan->slices;
    words[2] = plan->lit ? 1u : 0u;
    int32_t parts = PartsOf(plan->size, sim->emitters[part->emitter].capacity);
    words[3] = GroupsOf((int64_t)sim->emitters[part->emitter].capacity * parts, 64);
    words[57] = (uint32_t)parts;
    words[4] = (uint32_t)view->arrays.cover[c];
    bool hides = view->cover.opacity > 0.0f && (view->cover.readOnly >> (uint32_t)c & 1u) == 0u;
    words[5] = hides ? 0u : 1u;
    memcpy(&words[6], &view->cover.opacity, sizeof words[6]);
    words[7] = GroupsOf(sim->emitters[part->emitter].capacity, 64);
    words[56] = (uint32_t)sim->emitters[part->emitter].capacity;
    for (int32_t k = 0; k < 3; ++k)
    {
        float axis[3];
        double along = 0.0;
        for (int32_t j = 0; j < 3; ++j)
        {
            axis[j] = (float)plan->axes[k][j];
            along += plan->axes[k][j] * plan->origin[j];
        }
        memcpy(&words[8 + 4 * k], axis, sizeof axis);
        for (int32_t q = 0; k < 2 && q < 4; ++q)
        {
            OriginWords(along * quarters[q], &words[20 + 16 * k + 4 * q]);
        }
        float far = (float)along;
        memcpy(&words[52 + k], &far, sizeof far);
    }
}

// Finds which emitters took the frame's last step; whether a cover has
// anything to do: discs to draw, or a map to empty.
MVFX_NODISCARD static bool FindStepped(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    bool any = false;
    for (int32_t c = 0; c < covers->count; ++c)
    {
        SimCover* cover = &covers->covers[c];
        cover->stepped = 0;
        for (int32_t p = 0; p < cover->partCount; ++p)
        {
            CoverPart* part = &cover->parts[p];
            part->stepped = sim->emitters[part->emitter].added;
            cover->stepped += part->stepped ? 1 : 0;
            const mrhiResourceId* r = sim->emitters[part->emitter].resources;
            part->particles = r[BUFFER_OTHER];
            part->statistics = r[BUFFER_STATISTICS];
            part->grids = r[BUFFER_GRIDS];
        }
        // A map just made, one that nothing is drawn into, and one of an
        // instance cleared since: the size of cell it held is forgotten.
        cover->empties = !cover->begun || sim->clears != sim->clearsAdded ||
                         (cover->stepped == 0 && !cover->empty);
        any = any || cover->stepped > 0 || cover->empties;
    }
    return any;
}

// The numbers of the frame's covers, from the plans of its last step.
static mvfxResult TakeNumbers(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    for (int32_t c = 0; c < covers->count; ++c)
    {
        SimCover* cover = &covers->covers[c];
        mvfxResult result =
            mvfxInstance_GetCoverPlan(sim->context, sim->instance, c, &cover->taken);
        for (int32_t p = 0; result == mvfx_success && p < cover->partCount; ++p)
        {
            CoverPart* part = &cover->parts[p];
            int32_t e = part->emitter;
            CoverNumbers(sim, &cover->taken, part, c);
            // A record pass's numbers that writes no field, about the
            // cover's origin: what a size, a colour and a place are read by.
            static const mvfxLayoutView none = {0};
            mvfxGpuRecordsDef def = mvfxDefaultGpuRecordsDef();
            def.emitter = e;
            memcpy(def.view.origin, cover->taken.origin, sizeof def.view.origin);
            mvfxEmitterPlan step;
            result = mvfxSimEmitterPlan(sim, e, &step);
            mvfxRecordNumbers(&sim->views[e], &step, &none, &def, &sim->emitters[e].tables,
                              sim->srgb, covers->recordWords[e]);
        }
        if (result != mvfx_success)
        {
            return result;
        }
    }
    return mvfx_success;
}

// Brings the maps, the numbers and the discs into the frame, which has the
// particles of the emitters that stepped.
MVFX_NODISCARD static bool Import(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    bool imported = true;
    for (int32_t e = 0; imported && e < sim->emitterCount; ++e)
    {
        imported = covers->records[e].index1 == 0 ||
                   mrhiImportBuffer(sim->device, covers->records[e], &covers->recordIds[e]) ==
                       mrhi_success;
    }
    for (int32_t c = 0; imported && c < covers->count; ++c)
    {
        SimCover* cover = &covers->covers[c];
        imported = mrhiImportBuffer(sim->device, cover->map, &cover->mapId) == mrhi_success;
        for (int32_t p = 0; imported && p < cover->partCount; ++p)
        {
            CoverPart* part = &cover->parts[p];
            imported =
                mrhiImportBuffer(sim->device, part->numbers, &part->numbersId) == mrhi_success &&
                mrhiImportBuffer(sim->device, part->discs, &part->discsId) == mrhi_success;
        }
    }
    return imported;
}

// The most accesses a pass of the covers declares: each cover's map, and
// for each emitter in it its record numbers, particles, statistics, grids,
// discs and numbers.
#define MOST_ACCESSES (MVFX_MAX_COVERS * (1 + 6 * MVFX_MAX_EMITTERS))

// Adds an access unless the pass has one to the resource already.
static void Declare(mrhiAccess* accesses, uint32_t* count, mrhiResourceId resource,
                    mrhiAccessKind kind)
{
    for (uint32_t a = 0; a < *count; ++a)
    {
        if (accesses[a].resource.index1 == resource.index1)
        {
            return;
        }
    }
    accesses[(*count)++] = (mrhiAccess){.resource = resource, .kind = kind};
}

// The simulations whose covers share their passes: as many as fit the
// accesses of the largest effect's alone.
#define BATCH_SIMS 16
typedef struct Batch
{
    mvfxGpuSim* sims[BATCH_SIMS];
    int32_t count;
    int32_t accesses;
} Batch;

// The most accesses a simulation's covers declare in a pass.
static int32_t AccessRoom(const SimCovers* covers)
{
    int32_t room = 0;
    for (int32_t c = 0; c < covers->count; ++c)
    {
        room += 1 + 6 * covers->covers[c].partCount;
    }
    return room;
}

// Whether a simulation's covers fit a batch.
MVFX_NODISCARD static bool Fits(const Batch* batch, const mvfxGpuSim* sim)
{
    return batch->count < BATCH_SIMS && batch->accesses + AccessRoom(sim->covers) <= MOST_ACCESSES;
}

static void Join(Batch* batch, mvfxGpuSim* sim)
{
    batch->sims[batch->count++] = sim;
    batch->accesses += AccessRoom(sim->covers);
}

// Adds what pass p touches of an emitter in a cover; the count after it.
// The particles are written by the last pass alone, so that the covers of
// one emitter wait for each other only there.
static uint32_t PartAccesses(const SimCovers* covers, const CoverPart* part, int32_t p,
                             mrhiAccess* accesses, uint32_t count)
{
    bool reading = p == COVER_READ;
    mrhiAccessKind numbers = p == COVER_WRITE ? mrhi_accessCopyDestination : mrhi_accessUniform;
    Declare(accesses, &count, part->numbersId, numbers);
    Declare(accesses, &count, covers->recordIds[part->emitter], numbers);
    if (p == COVER_WRITE)
    {
        return count;
    }
    Declare(accesses, &count, part->particles,
            reading ? mrhi_accessStorageReadWrite : mrhi_accessStorageRead);
    Declare(accesses, &count, part->statistics, mrhi_accessStorageRead);
    Declare(accesses, &count, part->grids, mrhi_accessStorageRead);
    Declare(accesses, &count, part->discsId,
            reading ? mrhi_accessStorageRead : mrhi_accessStorageReadWrite);
    return count;
}

// Adds what pass p touches of a simulation's; the count after it.
static uint32_t AccessesOf(const mvfxGpuSim* sim, int32_t p, mrhiAccess* accesses, uint32_t count)
{
    const mrhiAccessKind map = p == COVER_WRITE  ? mrhi_accessCopyDestination
                               : p == COVER_READ ? mrhi_accessStorageRead
                                                 : mrhi_accessStorageReadWrite;
    const SimCovers* covers = sim->covers;
    for (int32_t c = 0; c < covers->count; ++c)
    {
        const SimCover* cover = &covers->covers[c];
        if (p == COVER_WRITE ? cover->empties : cover->stepped > 0)
        {
            Declare(accesses, &count, cover->mapId, map);
        }
        for (int32_t n = 0; n < cover->partCount; ++n)
        {
            if (cover->parts[n].stepped)
            {
                count = PartAccesses(covers, &cover->parts[n], p, accesses, count);
            }
        }
    }
    return count;
}

// Makes a simulation's covers ready for the frame; whether they have
// anything to do in added.
static mvfxResult PrepareCovers(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    covers->added = false;
    for (int32_t c = 0; c < covers->count; ++c)
    {
        covers->covers[c].ground.added = false;
    }
    if (sim->steps == 0 || !FindStepped(sim))
    {
        return mvfx_success;
    }
    mvfxResult result = TakeNumbers(sim);
    if (result == mvfx_success && !Import(sim))
    {
        result = mvfx_errorState;
    }
    covers->added = result == mvfx_success;
    return result;
}

// Adds the passes a batch's covers share and empties it.
MVFX_NODISCARD static bool AddBatch(Batch* batch)
{
    bool added = true;
    mrhiAccess accesses[MOST_ACCESSES];
    for (int32_t p = 0; added && batch->count > 0 && p < COVER_PASSES; ++p)
    {
        mrhiPassDef def = mrhiDefaultPassDef();
        def.passClass = p == COVER_WRITE ? mrhi_passTransfer : mrhi_passGraphics;
        def.accesses = accesses;
        for (int32_t s = 0; s < batch->count; ++s)
        {
            def.accessCount = AccessesOf(batch->sims[s], p, accesses, def.accessCount);
        }
        // Its writes outlive the frame, read by the next one or the host.
        def.neverCull = true;
        mrhiPassId pass = {0};
        added = def.accessCount == 0 ||
                mrhiAddPass(batch->sims[0]->device, &def, &pass) == mrhi_success;
        for (int32_t s = 0; s < batch->count; ++s)
        {
            batch->sims[s]->covers->passes[p] = pass;
        }
    }
    *batch = (Batch){0};
    return added;
}

mvfxResult mvfxAddSimCovers(mvfxGpuSim* const* sims, int32_t count, int32_t* at)
{
    Batch batch = {0};
    for (int32_t s = 0; s < count; ++s)
    {
        if (sims[s]->covers == nullptr)
        {
            continue;
        }
        *at = s;
        mvfxResult result = PrepareCovers(sims[s]);
        if (result != mvfx_success)
        {
            return result;
        }
        if (!sims[s]->covers->added)
        {
            continue;
        }
        if (!Fits(&batch, sims[s]) && !AddBatch(&batch))
        {
            return mvfx_errorState;
        }
        Join(&batch, sims[s]);
    }
    return AddBatch(&batch) ? mvfx_success : mvfx_errorState;
}

// Records the writes of the covers' numbers, and empties whole the maps
// whose size of cell is forgotten or that nothing is drawn into. The
// others' cells are emptied by a kernel: filling many maps here, one after
// the other, took over ten times as long on Direct3D 12. An emitter's record
// numbers go once, however many covers it is in.
MVFX_NODISCARD static bool WriteNumbers(mvfxGpuSim* sim)
{
    SimCovers* covers = sim->covers;
    mrhiPassId pass = covers->passes[COVER_WRITE];
    bool sent[MVFX_MAX_EMITTERS] = {false};
    bool written = true;
    for (int32_t c = 0; written && c < covers->count; ++c)
    {
        SimCover* cover = &covers->covers[c];
        written = !cover->empties || mrhiPass_ClearBuffer(sim->device, pass, cover->mapId, 0,
                                                          MRHI_WHOLE_SIZE) == mrhi_success;
        cover->begun = cover->begun || (cover->empties && written);
        cover->empty = cover->stepped == 0 && written;
        for (int32_t p = 0; written && p < cover->partCount; ++p)
        {
            const CoverPart* part = &cover->parts[p];
            int32_t e = part->emitter;
            if (!part->stepped)
            {
                continue;
            }
            written =
                mvfxUpload(sim->device, &sim->uploaded, pass, part->numbersId, 0, part->words,
                           sizeof part->words) &&
                (sent[e] || mvfxUpload(sim->device, &sim->uploaded, pass, covers->recordIds[e], 0,
                                       covers->recordWords[e], sizeof covers->recordWords[e]));
            sent[e] = true;
        }
    }
    return written;
}

// Dispatches a kernel for an emitter in a cover, in a pass that has begun.
MVFX_NODISCARD static bool Dispatch(mvfxGpuSim* sim, int32_t p, const SimCover* cover,
                                    const CoverPart* part, uint32_t groups)
{
    const SimCovers* covers = sim->covers;
    mrhiPassId pass = covers->passes[p];
    const mrhiResourceId draw[] = {covers->recordIds[part->emitter],
                                   part->particles,
                                   part->statistics,
                                   part->grids,
                                   part->discsId,
                                   cover->mapId,
                                   part->numbersId};
    const mrhiResourceId cells[] = {part->numbersId, cover->mapId};
    const mrhiResourceId read[] = {part->numbersId, part->statistics, part->discsId, cover->mapId,
                                   part->particles};
    bool plain = p == COVER_CLEAR || p == COVER_SUM;
    const mrhiResourceId* bound = plain ? cells : p == COVER_READ ? read : draw;
    uint32_t count = plain ? 2u : p == COVER_READ ? 5u : COVER_BINDINGS;
    mrhiBinding bindings[COVER_BINDINGS];
    for (uint32_t b = 0; b < count; ++b)
    {
        bindings[b] = (mrhiBinding){.slot = b, .resource = bound[b], .size = MRHI_WHOLE_SIZE};
    }
    return mrhiPass_SetBindings(sim->device, pass, 0, bindings, count) == mrhi_success &&
           mrhiPass_Dispatch(sim->device, pass, groups, 1, 1) == mrhi_success;
}

// The workgroups pass p takes for a cover, or for one of its emitters.
static uint32_t PassGroups(int32_t p, const SimCover* cover, const CoverPart* part)
{
    int64_t slice = (int64_t)cover->size * cover->size;
    switch (p)
    {
    case COVER_CLEAR:
        return GroupsOf(slice * cover->slices, 256);
    case COVER_FIT:
        return 1u;
    case COVER_DRAW:
        return part->words[3];
    case COVER_SUM:
        return GroupsOf(slice, 64);
    default:
        return part->words[7];
    }
}

// Dispatches a kernel for a simulation's covers in the pass that has begun:
// once a cover for what works on its map alone, once for each of its
// emitters otherwise.
MVFX_NODISCARD static bool DispatchKernel(mvfxGpuSim* sim, int32_t p)
{
    const SimCovers* covers = sim->covers;
    bool recorded = true;
    bool map = p == COVER_CLEAR || p == COVER_FIT || p == COVER_SUM;
    for (int32_t c = 0; recorded && c < covers->count; ++c)
    {
        const SimCover* cover = &covers->covers[c];
        int32_t ran = 0;
        for (int32_t n = 0; recorded && n < cover->partCount && !(map && ran > 0); ++n)
        {
            if (!cover->parts[n].stepped)
            {
                continue;
            }
            ran += 1;
            const CoverPart* part = &cover->parts[n];
            recorded = Dispatch(sim, p, cover, part, PassGroups(p, cover, part));
        }
    }
    return recorded;
}

// Records a pass a batch's covers share. A list other than the one the
// passes were added for has another pass here, and is refused.
MVFX_NODISCARD static bool RecordPass(const Batch* batch, int32_t p)
{
    static const mvfxKernel kernels[COVER_PASSES] = {
        [COVER_CLEAR] = mvfx_kernelCoverClear, [COVER_DISCS] = mvfx_kernelCoverDiscs,
        [COVER_FIT] = mvfx_kernelCoverFit,     [COVER_DRAW] = mvfx_kernelCoverDraw,
        [COVER_SUM] = mvfx_kernelCoverSum,     [COVER_READ] = mvfx_kernelCoverRead};
    mvfxGpuSim* first = batch->sims[0];
    mrhiPassId pass = first->covers->passes[p];
    if (pass.index1 == 0)
    {
        return true;
    }
    bool recorded = mrhiPass_Begin(first->device, pass) == mrhi_success &&
                    (p == COVER_WRITE ||
                     mrhiPass_SetComputePipeline(
                         first->device, pass, mvfxSimPipeline(first, kernels[p])) == mrhi_success);
    for (int32_t s = 0; recorded && s < batch->count; ++s)
    {
        mvfxGpuSim* sim = batch->sims[s];
        recorded = sim->covers->passes[p].index1 == pass.index1 &&
                   (p == COVER_WRITE ? WriteNumbers(sim) : DispatchKernel(sim, p));
    }
    return mrhiPass_End(first->device, pass) == mrhi_success && recorded;
}

// Records the passes of a batch and empties it.
MVFX_NODISCARD static bool RecordBatch(Batch* batch)
{
    bool recorded = true;
    for (int32_t p = 0; recorded && batch->count > 0 && p < COVER_PASSES; ++p)
    {
        recorded = RecordPass(batch, p);
    }
    for (int32_t s = 0; s < batch->count; ++s)
    {
        SimCovers* covers = batch->sims[s]->covers;
        covers->added = false;
        for (int32_t c = 0; recorded && c < covers->count; ++c)
        {
            covers->covers[c].drawn = covers->covers[c].taken;
        }
    }
    *batch = (Batch){0};
    return recorded;
}

// Records a map's passes: its numbers' write, then its cells and its entry.
MVFX_NODISCARD static bool RecordGround(mvfxGpuSim* sim, const SimCover* cover)
{
    const CoverGround* ground = &cover->ground;
    bool recorded = mrhiPass_Begin(sim->device, ground->passes[0]) == mrhi_success &&
                    mvfxUpload(sim->device, &sim->uploaded, ground->passes[0], ground->numbersId, 0,
                               ground->words, sizeof ground->words);
    recorded = mrhiPass_End(sim->device, ground->passes[0]) == mrhi_success && recorded;
    const mrhiBinding bindings[4] = {
        {.slot = 0, .resource = ground->numbersId, .size = MRHI_WHOLE_SIZE},
        {.slot = 1, .resource = cover->mapId, .size = MRHI_WHOLE_SIZE},
        {.slot = 2, .resource = ground->cells, .size = MRHI_WHOLE_SIZE},
        {.slot = 3, .resource = ground->entries, .size = MRHI_WHOLE_SIZE}};
    mrhiPassId pass = ground->passes[1];
    bool ran =
        recorded && mrhiPass_Begin(sim->device, pass) == mrhi_success &&
        mrhiPass_SetComputePipeline(sim->device, pass, mvfxSimPipeline(sim, mvfx_kernelCoverMap)) ==
            mrhi_success &&
        mrhiPass_SetBindings(sim->device, pass, 0, bindings, 4) == mrhi_success &&
        mrhiPass_Dispatch(sim->device, pass, GroupsOf((int64_t)cover->size * cover->size, 64), 1,
                          1) == mrhi_success;
    return mrhiPass_End(sim->device, pass) == mrhi_success && ran;
}

bool mvfxRecordSimCovers(mvfxGpuSim* const* sims, int32_t count)
{
    Batch batch = {0};
    bool recorded = true;
    for (int32_t s = 0; recorded && s < count; ++s)
    {
        if (sims[s]->covers != nullptr && sims[s]->covers->added)
        {
            recorded = Fits(&batch, sims[s]) || RecordBatch(&batch);
            Join(&batch, sims[s]);
        }
    }
    recorded = RecordBatch(&batch) && recorded;
    for (int32_t s = 0; s < count; ++s)
    {
        for (int32_t c = 0; sims[s]->covers != nullptr && c < sims[s]->covers->count; ++c)
        {
            SimCover* cover = &sims[s]->covers->covers[c];
            recorded = recorded && (!cover->ground.added || RecordGround(sims[s], cover));
            cover->ground.added = false;
        }
    }
    return recorded;
}

mvfxGpuCoverMapDef mvfxDefaultGpuCoverMapDef(void)
{
    return (mvfxGpuCoverMapDef){.cookie = MVFX_GPU_COVER_MAP_DEF_COOKIE};
}

MVFX_NODISCARD static bool IsMapDefValid(const mvfxGpuSim* sim, const mvfxGpuCoverMapDef* def)
{
    bool valid = def->cookie == MVFX_GPU_COVER_MAP_DEF_COOKIE && sim->covers != nullptr &&
                 def->cover >= 0 && def->cover < sim->covers->count && def->cells.index1 != 0 &&
                 def->entry.index1 != 0 && def->cells.index1 != def->entry.index1 &&
                 def->cellsOffset % 4u == 0 && def->entryOffset % 16u == 0 &&
                 def->cellsOffset / 4u <= UINT32_MAX / 2u &&
                 def->entryOffset / 16u <= UINT32_MAX / 2u;
    for (int32_t k = 0; k < 3; ++k)
    {
        // A NaN fails too.
        valid = valid && fabs(def->origin[k]) <= 0x1p52;
    }
    return valid;
}

// A map's numbers, told from the frame's step or the last one recorded.
static void MapNumbers(const SimCover* cover, bool stepped, const mvfxGpuCoverMapDef* def,
                       uint32_t words[COVER_MAP_WORDS])
{
    const mvfxCoverPlan* plan = stepped ? &cover->taken : &cover->drawn;
    memset(words, 0, COVER_MAP_WORDS * sizeof(uint32_t));
    words[0] = (uint32_t)cover->size;
    words[1] = (uint32_t)cover->slices;
    words[2] = (uint32_t)(def->cellsOffset / 4u);
    words[3] = (uint32_t)(def->entryOffset / 16u);
    words[4] = stepped || cover->begun ? 1u : 0u;
    for (int32_t k = 0; k < 3; ++k)
    {
        float axis[3] = {(float)plan->axes[k][0], (float)plan->axes[k][1], (float)plan->axes[k][2]};
        memcpy(&words[8 + 4 * k], axis, sizeof axis);
        float offset = (float)(plan->origin[k] - def->origin[k]);
        memcpy(&words[20 + k], &offset, sizeof offset);
    }
}

mvfxResult mvfxGpuSim_AddCoverMap(mvfxGpuSim* sim, const mvfxGpuCoverMapDef* def)
{
    if (sim == nullptr || def == nullptr || !IsMapDefValid(sim, def))
    {
        return mvfx_errorInvalid;
    }
    if (sim->ending)
    {
        return mvfx_errorBusy;
    }
    SimCover* cover = &sim->covers->covers[def->cover];
    CoverGround* ground = &cover->ground;
    if (ground->added)
    {
        return mvfx_errorLimit;
    }
    MapNumbers(cover, sim->covers->added, def, ground->words);
    ground->cells = def->cells;
    ground->entries = def->entry;
    bool added =
        mrhiImportBuffer(sim->device, ground->numbers, &ground->numbersId) == mrhi_success &&
        (sim->covers->added ||
         mrhiImportBuffer(sim->device, cover->map, &cover->mapId) == mrhi_success);
    const mrhiAccess written = {.resource = ground->numbersId, .kind = mrhi_accessCopyDestination};
    const mrhiAccess used[4] = {{.resource = ground->numbersId, .kind = mrhi_accessUniform},
                                {.resource = cover->mapId, .kind = mrhi_accessStorageRead},
                                {.resource = ground->cells, .kind = mrhi_accessStorageReadWrite},
                                {.resource = ground->entries, .kind = mrhi_accessStorageReadWrite}};
    mrhiPassDef pass = mrhiDefaultPassDef();
    pass.passClass = mrhi_passTransfer;
    pass.accesses = &written;
    pass.accessCount = 1;
    pass.neverCull = true;
    added = added && mrhiAddPass(sim->device, &pass, &ground->passes[0]) == mrhi_success;
    pass.passClass = mrhi_passGraphics;
    pass.accesses = used;
    pass.accessCount = 4;
    ground->added = added && mrhiAddPass(sim->device, &pass, &ground->passes[1]) == mrhi_success;
    return ground->added ? mvfx_success : mvfx_errorState;
}

int32_t mvfxGpuSim_GetCoverPasses(const mvfxGpuSim* sim)
{
    return sim != nullptr && sim->covers != nullptr ? COVER_PASSES : 0;
}

int64_t mvfxSimCoverRecords(const mvfxGpuSim* sim)
{
    int64_t parts = 0;
    for (int32_t c = 0; sim->covers != nullptr && c < sim->covers->count; ++c)
    {
        parts += sim->covers->covers[c].partCount;
    }
    // A dispatch, its bindings and the table's own record.
    return parts * (COVER_BINDINGS + 2);
}
