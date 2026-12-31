// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "appearance.h"
#include "context.h"
#include "direction.h"
#include "fpenv.h"
#include "gradient.h"
#include "instance_api.h"
#include "layout_api.h"
#include "output.h"
#include "refusal.h"
#include "ribbon_walk.h"
#include "sort.h"
#include "spawn.h"
#include "tube.h"

#include <math.h>

static void Normalize(const double v[3], float out[3])
{
    double length = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int32_t k = 0; k < 3; ++k)
    {
        out[k] = length > 0.0 ? (float)(v[k] / length) : 0.0f;
    }
}

static void Cross(const double a[3], const double b[3], double out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

// A point's tangent (from the place before to the one after), side and
// face normal.
static void FrameAt(const mvfxChain* chain, const double before[3], const double here[3],
                    const double after[3], mvfxRibbonPoint* point)
{
    double way[3];
    double across[3];
    double tangent[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        way[k] = after[k] - before[k];
        across[k] = chain->view->eye[k] - here[k];
    }
    Normalize(way, point->tangent);
    if (!chain->link && chain->compiled->ribbonFacing == mvfx_ribbonFaceNormal)
    {
        float normal[3];
        mvfxUnmapVector(&chain->source->map, chain->compiled->ribbonNormal, normal);
        for (int32_t k = 0; k < 3; ++k)
        {
            across[k] = (double)normal[k];
        }
    }
    double side[3];
    double face[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        tangent[k] = (double)point->tangent[k];
    }
    Cross(tangent, across, side);
    Normalize(side, point->side);
    for (int32_t k = 0; k < 3; ++k)
    {
        side[k] = (double)point->side[k];
    }
    Cross(side, tangent, face);
    Normalize(face, point->faceNormal);
}

// Point j's distance stored at birth; the head's, the youngest's and the
// gap to it in the particles' space.
static float DistanceAt(const mvfxChain* chain, const float* distances, int32_t j)
{
    float distance = distances[mvfxChainParticle(chain, j)];
    if (j < chain->particleCount)
    {
        return distance;
    }
    double youngest[3];
    mvfxChainPlace(chain, j - 1, youngest);
    return distance +
           (float)mvfxPlaceDistance(youngest, chain->headPlace) * chain->source->map.sigma;
}

// The texture coordinate along at a place a fraction t of the length.
static float AlongAt(const mvfxChain* chain, const mvfxWalk* walk, float t)
{
    const mvfxCompiledEmitter* compiled = chain->compiled;
    const mvfxInstance* instance = chain->source->instance;
    float along = t;
    if (chain->link)
    {
        return along;
    }
    if (compiled->ribbonTexture == mvfx_ribbonTilePerSegment)
    {
        along = (float)walk->s + (float)mvfxWalkFraction(walk);
    }
    else if (compiled->ribbonTexture == mvfx_ribbonTileByDistance)
    {
        const float* distances = mvfxAttributeArray((mvfxInstance*)instance, chain->source->emitter,
                                                    mvfx_attributeRibbonDistance);
        float first = DistanceAt(chain, distances, walk->s);
        float second = walk->q == 0 ? first : DistanceAt(chain, distances, walk->s + 1);
        along =
            (first + (second - first) * (float)mvfxWalkFraction(walk)) / compiled->ribbonTileLength;
    }
    double seconds = (double)instance->clock / (double)MVFX_TICKS_PER_SECOND;
    return along + (float)((double)compiled->ribbonScroll * seconds);
}

// Where chains are written: points in a layout with a ribbon list, or
// strips of two vertices a point with the indices of their triangles.
typedef struct Sink
{
    const mvfxOutputLayout* layout;
    bool strips;
    // Tubes of so many sides (0 for points or strips), with caps or not.
    int32_t sides;
    bool caps;
    unsigned char* records;
    int64_t recordCapacity;
    mvfxRibbon* ribbons;
    int64_t ribbonCapacity;
    uint32_t* indices;
    int64_t indexCapacity;
    uint32_t* scratch;
    // The points or strips' vertices gathered; tubes write their own.
    mvfxRibbonRun* run;
    // Whether the points' directions and coordinates along are read.
    bool framed;
    bool coordinates;
} Sink;

// What the chains of an emitter wrote and count: records (points or
// vertices), ribbons and indices.
typedef struct Totals
{
    int64_t records;
    int64_t ribbons;
    int64_t indices;
    int64_t recordsWritten;
    int64_t ribbonsWritten;
    int64_t indicesWritten;
    bool full;
} Totals;

// A tube's records and indices for a chain of points.
static int64_t TubeRecords(const Sink* sink, int64_t points)
{
    return points * (sink->sides + 1) + (sink->caps ? 2 * (sink->sides + 2) : 0);
}

static int64_t TubeIndices(const Sink* sink, int64_t points)
{
    return (points - 1) * sink->sides * 6 + (sink->caps ? 2 * sink->sides * 3 : 0);
}

// A tube's point g: its ring and, but for the last, the quads to the
// next; at either end its cap after all the rings.
static void WriteTubePoint(const mvfxChain* chain, const Sink* sink, const mvfxTubeFrame* frame,
                           const mvfxTubePoint* point, int64_t g, const Totals* at)
{
    const mvfxTubeSink tube = {
        .source = chain->source, .layout = sink->layout, .sides = sink->sides};
    int64_t stride = (int64_t)sink->layout->stride;
    int64_t ring = at->recordsWritten + g * (sink->sides + 1);
    mvfxWriteTubeRing(&tube, frame, point, sink->records + ring * stride);
    if (g + 1 < chain->points)
    {
        mvfxTubeSideIndices(sink->sides, (uint32_t)ring, (uint32_t)(ring + sink->sides + 1),
                            sink->indices + at->indicesWritten + g * sink->sides * 6);
    }
    bool last = g + 1 == chain->points;
    if (sink->caps && (g == 0 || last))
    {
        int64_t cap =
            at->recordsWritten + chain->points * (sink->sides + 1) + (last ? sink->sides + 2 : 0);
        mvfxWriteTubeCap(&tube, frame, point, last, sink->records + cap * stride);
        mvfxTubeCapIndices(sink->sides, (uint32_t)cap, last,
                           sink->indices + at->indicesWritten +
                               (chain->points - 1) * sink->sides * 6 +
                               (last ? sink->sides * 3 : 0));
    }
}

// A point's record, or in a strip its two vertices across its width (0
// on the side's back, 1 on it) and from all but the last the indices of
// the two triangles to the next; or a tube's ring.
static void WritePoint(const mvfxChain* chain, const Sink* sink, const mvfxWalk* walk,
                       const double here[3], mvfxRibbonPoint* point, int64_t g, const Totals* at,
                       mvfxTubeFrame* frame)
{
    const mvfxRecordSource* source = chain->source;
    int32_t first = mvfxChainParticle(chain, walk->s);
    int32_t second = walk->q == 0 ? first : mvfxChainParticle(chain, walk->s + 1);
    float fraction = (float)mvfxWalkFraction(walk);
    if (!sink->strips)
    {
        mvfxAddRibbonPoint(sink->run, first, second, fraction, here, point);
        return;
    }
    float a[3];
    float b[3];
    mvfxSizeOf(source->instance, source->emitter, first, a);
    mvfxSizeOf(source->instance, source->emitter, second, b);
    double half =
        0.5 * (double)((a[0] + (b[0] - a[0]) * fraction) / source->map.sigma * point->width);
    if (sink->sides > 0)
    {
        mvfxAdvanceTubeFrame(frame, here, point->tangent);
        const mvfxTubePoint tube = {.first = first,
                                    .second = second,
                                    .fraction = fraction,
                                    .here = here,
                                    .half = half,
                                    .values = point};
        WriteTubePoint(chain, sink, frame, &tube, g, at);
        return;
    }
    int64_t base = at->recordsWritten + 2 * g;
    for (int32_t v = 0; v < 2; ++v)
    {
        double place[3];
        for (int32_t k = 0; k < 3; ++k)
        {
            place[k] = here[k] + (double)point->side[k] * (v == 0 ? -half : half);
        }
        point->corner[0] = point->along;
        point->corner[1] = (float)v;
        mvfxAddRibbonPoint(sink->run, first, second, fraction, place, point);
    }
    if (g + 1 < chain->points)
    {
        static const uint32_t triangles[6] = {0, 1, 2, 2, 1, 3};
        for (int32_t k = 0; k < 6; ++k)
        {
            sink->indices[at->indicesWritten + 6 * g + k] = (uint32_t)base + triangles[k];
        }
    }
}

// Writes a chain's points after those written.
static void WriteChain(const mvfxChain* chain, const Sink* sink, const Totals* at)
{
    const mvfxCompiledEmitter* compiled = chain->compiled;
    mvfxWalk walk = mvfxFirstWalk(chain);
    mvfxWalk ahead = walk;
    mvfxAdvanceWalk(chain, &ahead);
    double before[3];
    double here[3];
    double after[3];
    mvfxPointPlace(chain, &walk, 0, here);
    mvfxPointPlace(chain, &ahead, 1, after);
    for (int32_t k = 0; k < 3; ++k)
    {
        before[k] = here[k];
    }
    double walked = 0.0;
    mvfxTubeFrame frame = {.started = false};
    for (int64_t g = 0; g < chain->points; ++g)
    {
        walked += mvfxPlaceDistance(before, here);
        // Along the length, or by points where the chain has none.
        float t = chain->length > 0.0 ? (float)(walked / chain->length)
                                      : (float)((double)g / (double)(chain->points - 1));
        mvfxRibbonPoint point = {.length = t,
                                 .along = sink->coordinates ? AlongAt(chain, &walk, t) : 0.0f,
                                 .width = chain->link ? compiled->plexus.width
                                                      : mvfxLifeAt(&compiled->ribbonWidth, t),
                                 .color = {1.0f, 1.0f, 1.0f, chain->link ? chain->fade : 1.0f},
                                 .ribbon = (uint32_t)at->ribbonsWritten};
        if (sink->framed)
        {
            FrameAt(chain, before, here, after, &point);
        }
        if (!chain->link && compiled->ribbonColor != nullptr)
        {
            mvfxGradientTableAt(compiled->ribbonColor, t, point.color);
        }
        WritePoint(chain, sink, &walk, here, &point, g, at, &frame);
        walk = ahead;
        mvfxAdvanceWalk(chain, &ahead);
        for (int32_t k = 0; k < 3; ++k)
        {
            before[k] = here[k];
            here[k] = after[k];
        }
        if (ahead.s < chain->count)
        {
            mvfxPointPlace(chain, &ahead, g + 2, after);
        }
    }
}

// Counts a chain and writes it where it fits whole after those written.
static void TakeChain(const mvfxChain* chain, uint32_t id, const Sink* sink, Totals* totals)
{
    int64_t records = sink->sides > 0 ? TubeRecords(sink, chain->points)
                      : sink->strips  ? 2 * chain->points
                                      : chain->points;
    int64_t indices = sink->sides > 0 ? TubeIndices(sink, chain->points)
                      : sink->strips  ? 6 * (chain->points - 1)
                                      : 0;
    bool fits = !totals->full && totals->recordsWritten + records <= sink->recordCapacity &&
                totals->indicesWritten + indices <= sink->indexCapacity &&
                (sink->strips || totals->ribbonsWritten < sink->ribbonCapacity);
    if (fits)
    {
        WriteChain(chain, sink, totals);
        if (!sink->strips)
        {
            sink->ribbons[totals->ribbonsWritten] = (mvfxRibbon){
                .first = totals->recordsWritten, .count = (int32_t)chain->points, .id = id};
        }
        totals->recordsWritten += records;
        totals->indicesWritten += indices;
        totals->ribbonsWritten += 1;
    }
    totals->full = !fits;
    totals->records += records;
    totals->indices += indices;
    totals->ribbons += 1;
}

// Chains an emitter's live particles by ribbon id and takes each chain of
// two or more points.
static Totals WriteChains(const mvfxInstance* instance, int32_t emitter, const mvfxView* view,
                          const Sink* sink)
{
    int32_t live = instance->emitters[emitter].count;
    uint32_t* keys = sink->scratch;
    uint32_t* indices = keys + live;
    const uint32_t* ids =
        mvfxAttributeArray((mvfxInstance*)instance, emitter, mvfx_attributeRibbon);
    for (int32_t i = 0; i < live; ++i)
    {
        keys[i] = ids[i];
        indices[i] = (uint32_t)i;
    }
    mvfxRadixSort(keys, indices, indices + live, indices + 2 * (int64_t)live, live);
    mvfxRecordSource source = mvfxOpenRecordSource(instance, emitter, view->origin);
    Totals totals = {0};
    for (int32_t start = 0; start < live;)
    {
        int32_t end = start + 1;
        while (end < live && keys[end] == keys[start])
        {
            ++end;
        }
        mvfxStretch stretch = {.segment = -1};
        double kept[MVFX_CHAIN_KEPT][3];
        mvfxChain chain = {.source = &source,
                           .compiled = &instance->effect->emitters[emitter],
                           .view = view,
                           .particles = indices + start,
                           .particleCount = end - start,
                           .count = end - start,
                           .stretch = &stretch,
                           .kept = kept};
        // The current ribbon by the counter takes the pinned head.
        chain.head = keys[start] == instance->emitters[emitter].ribbonCounter &&
                     mvfxRibbonHeadPlace(instance, emitter, chain.headPlace);
        chain.count += chain.head ? 1 : 0;
        if (chain.count >= 2)
        {
            mvfxMeasureChain(&chain);
            TakeChain(&chain, keys[start], sink, &totals);
        }
        start = end;
    }
    return totals;
}

// Takes each of an emitter's plexus links as a chain of its two
// particles.
static Totals WriteLinks(const mvfxInstance* instance, int32_t emitter, const mvfxView* view,
                         const Sink* sink)
{
    const mvfxCompiledEmitter* compiled = &instance->effect->emitters[emitter];
    const mvfxPlexusRoom* room = &instance->emitters[emitter].plexus;
    mvfxRecordSource source = mvfxOpenRecordSource(instance, emitter, view->origin);
    const float* p[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        p[k] = mvfxAttributeArray((mvfxInstance*)instance, emitter,
                                  (mvfxAttribute)(mvfx_attributePositionX + k));
    }
    Totals totals = {0};
    for (int32_t l = 0; l < room->linkCount; ++l)
    {
        const uint32_t particles[2] = {(uint32_t)room->links[2 * l],
                                       (uint32_t)room->links[2 * l + 1]};
        float square = 0.0f;
        for (int32_t k = 0; k < 3; ++k)
        {
            float d = p[k][particles[1]] - p[k][particles[0]];
            square += d * d;
        }
        // At least 0: a link is shorter than the distance, and the square
        // root is correctly rounded.
        float fade = 1.0f - sqrtf(square) / compiled->plexus.distance;
        mvfxChain chain = {.source = &source,
                           .compiled = compiled,
                           .view = view,
                           .particles = particles,
                           .particleCount = 2,
                           .count = 2,
                           .link = true,
                           .fade = compiled->plexus.fade ? fade : 1.0f};
        mvfxMeasureChain(&chain);
        TakeChain(&chain, (uint32_t)l, sink, &totals);
    }
    return totals;
}

// Whether a layout reads a field.
MVFX_NODISCARD static bool Reads(const mvfxOutputLayout* layout, mvfxRecordField field)
{
    bool reads = false;
    for (int32_t f = 0; f < layout->fieldCount; ++f)
    {
        reads = reads || layout->fields[f].field == field;
    }
    return reads;
}

// Writes an emitter's ribbons or plexus links to a sink.
static Totals WriteAll(const mvfxInstance* instance, int32_t emitter, const mvfxView* view,
                       const Sink* asked, bool plexus)
{
    Sink sink = *asked;
    const mvfxRecordSource source = mvfxOpenRecordSource(instance, emitter, view->origin);
    mvfxRibbonRun run;
    mvfxOpenRibbonRun(&run, &source, sink.layout, sink.records);
    sink.run = &run;
    sink.framed = sink.strips || Reads(sink.layout, mvfx_recordTangent) ||
                  Reads(sink.layout, mvfx_recordSide) || Reads(sink.layout, mvfx_recordFaceNormal);
    sink.coordinates = sink.strips || Reads(sink.layout, mvfx_recordAlong);
    Totals totals = plexus ? WriteLinks(instance, emitter, view, &sink)
                           : WriteChains(instance, emitter, view, &sink);
    mvfxWriteRibbonRun(&run);
    return totals;
}

// The checks both ribbon outputs share: the instance, emitter and layout
// found, the view in range, scratch for the chains. Success with
// *liveOut NULL for an emitter not drawn as ribbons.
static mvfxResult OpenRibbons(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                              mvfxLayoutId layout, const mvfxView* view, bool buffersValid,
                              const void* scratch, int64_t scratchBytes, bool plexus,
                              mvfxInstance** liveOut, const mvfxOutputLayout** formatOut)
{
    *liveOut = nullptr;
    mvfxInstance* live = nullptr;
    mvfxResult found = mvfxFindEmitter(context, instance, emitter, &live);
    if (found != mvfx_success)
    {
        return found;
    }
    *formatOut = mvfxContextLayout(context, layout);
    if (*formatOut == nullptr)
    {
        return mvfx_errorStale;
    }
    if (!mvfxIsViewValid(view) || !buffersValid || !mvfxIsBufferValid(scratch, scratchBytes, 4))
    {
        mvfxCountMisuse(context);
        return mvfx_errorInvalid;
    }
    if (plexus)
    {
        *liveOut = live->effect->emitters[emitter].plexus.enable ? live : nullptr;
        return mvfx_success;
    }
    if (live->effect->emitters[emitter].ribbonIds == mvfx_ribbonNone)
    {
        return mvfx_success;
    }
    if (scratchBytes < (int64_t)live->emitters[emitter].count * MVFX_SORT_BYTES_PER_ITEM)
    {
        return mvfx_errorCapacity;
    }
    *liveOut = live;
    return mvfx_success;
}

// Zeroes a ribbon list's points (mvfxClearRecords) and ribbons after a
// refused call.
static void ClearRibbonBuffers(const mvfxContext* context, mvfxLayoutId layout,
                               const mvfxRibbonBuffers* buffers)
{
    if (buffers != nullptr)
    {
        mvfxClearRecords(context, layout, buffers->points, buffers->pointCapacity);
        mvfxClearSpan(buffers->ribbons, buffers->ribbonCapacity, sizeof(mvfxRibbon),
                      alignof(mvfxRibbon));
    }
}

// The ribbons or plexus links of an emitter as points with a list.
static mvfxResult TryWritePoints(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                 mvfxLayoutId layout, const mvfxView* view,
                                 const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
                                 int64_t* ribbonCountOut, bool plexus)
{
    if (mvfxRefusesHostCall(context))
    {
        return mvfx_errorBusy;
    }
    if (pointCountOut != nullptr)
    {
        *pointCountOut = 0;
    }
    if (ribbonCountOut != nullptr)
    {
        *ribbonCountOut = 0;
    }
    if (context == nullptr || view == nullptr || buffers == nullptr || pointCountOut == nullptr ||
        ribbonCountOut == nullptr)
    {
        if (context != nullptr)
        {
            mvfxCountMisuse(context);
        }
        return mvfx_errorInvalid;
    }
    bool valid = buffers->pointCapacity >= 0 &&
                 (buffers->pointCapacity == 0 || buffers->points != nullptr) &&
                 mvfxIsBufferValid(buffers->ribbons, buffers->ribbonCapacity, alignof(mvfxRibbon));
    mvfxInstance* live = nullptr;
    const mvfxOutputLayout* format = nullptr;
    mvfxResult opened =
        OpenRibbons(context, instance, emitter, layout, view, valid, buffers->scratch,
                    buffers->scratchBytes, plexus, &live, &format);
    if (opened != mvfx_success || live == nullptr)
    {
        return opened;
    }
    const Sink sink = {.layout = format,
                       .records = buffers->points,
                       .recordCapacity = buffers->pointCapacity,
                       .ribbons = buffers->ribbons,
                       .ribbonCapacity = buffers->ribbonCapacity,
                       .scratch = buffers->scratch};
    Totals totals = WriteAll(live, emitter, view, &sink, plexus);
    *pointCountOut = totals.records;
    *ribbonCountOut = totals.ribbons;
    return mvfx_success;
}

// The ribbons or plexus links of an emitter as strips, or as tubes of
// tube's sides (0 for strips).
static mvfxResult TryWriteStrips(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                 mvfxLayoutId layout, const mvfxView* view,
                                 const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
                                 int64_t* indexCountOut, bool plexus, const mvfxTubeShape* tube)
{
    if (mvfxRefusesHostCall(context))
    {
        return mvfx_errorBusy;
    }
    mvfxResult tubed = tube == nullptr || tube->sides == 0
                           ? mvfx_success
                           : mvfxCountUpTo(tube->sides, 3, MVFX_MAX_TUBE_SIDES);
    if (vertexCountOut != nullptr)
    {
        *vertexCountOut = 0;
    }
    if (indexCountOut != nullptr)
    {
        *indexCountOut = 0;
    }
    if (context == nullptr || view == nullptr || buffers == nullptr || vertexCountOut == nullptr ||
        indexCountOut == nullptr || tubed != mvfx_success)
    {
        if (context != nullptr)
        {
            mvfxCountMisuse(context);
        }
        return context == nullptr || view == nullptr || buffers == nullptr ||
                       vertexCountOut == nullptr || indexCountOut == nullptr
                   ? mvfx_errorInvalid
                   : tubed;
    }
    bool valid = buffers->vertexCapacity >= 0 &&
                 (buffers->vertexCapacity == 0 || buffers->vertices != nullptr) &&
                 mvfxIsBufferValid(buffers->indices, buffers->indexCapacity, alignof(uint32_t));
    mvfxInstance* live = nullptr;
    const mvfxOutputLayout* format = nullptr;
    mvfxResult opened =
        OpenRibbons(context, instance, emitter, layout, view, valid, buffers->scratch,
                    buffers->scratchBytes, plexus, &live, &format);
    if (opened != mvfx_success || live == nullptr)
    {
        return opened;
    }
    const Sink sink = {.layout = format,
                       .strips = true,
                       .sides = tube != nullptr ? tube->sides : 0,
                       .caps = tube != nullptr && tube->caps,
                       .records = buffers->vertices,
                       .recordCapacity = buffers->vertexCapacity,
                       .indices = buffers->indices,
                       .indexCapacity = buffers->indexCapacity,
                       .scratch = buffers->scratch};
    Totals totals = WriteAll(live, emitter, view, &sink, plexus);
    *vertexCountOut = totals.records;
    *indexCountOut = totals.indices;
    return mvfx_success;
}

// TryWritePoints, its buffers zeroed after any refusal but a busy one.
static mvfxResult WritePoints(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                              mvfxLayoutId layout, const mvfxView* view,
                              const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
                              int64_t* ribbonCountOut, bool plexus)
{
    mvfxResult result = TryWritePoints(context, instance, emitter, layout, view, buffers,
                                       pointCountOut, ribbonCountOut, plexus);
    if (result != mvfx_success && result != mvfx_errorBusy)
    {
        ClearRibbonBuffers(context, layout, buffers);
    }
    return result;
}

// TryWriteStrips, its buffers zeroed after any refusal but a busy one.
static mvfxResult WriteStrips(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                              mvfxLayoutId layout, const mvfxView* view,
                              const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
                              int64_t* indexCountOut, bool plexus, const mvfxTubeShape* tube)
{
    mvfxResult result = TryWriteStrips(context, instance, emitter, layout, view, buffers,
                                       vertexCountOut, indexCountOut, plexus, tube);
    if (result != mvfx_success && result != mvfx_errorBusy)
    {
        mvfxClearExpandBuffers(context, layout, buffers);
    }
    return result;
}

static MVFX_NOINLINE mvfxResult mvfxInstance_WriteRibbonsWork(
    mvfxContext* context, mvfxInstanceId instance, int32_t emitter, mvfxLayoutId layout,
    const mvfxView* view, const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
    int64_t* ribbonCountOut)
{
    return WritePoints(context, instance, emitter, layout, view, buffers, pointCountOut,
                       ribbonCountOut, false);
}

mvfxResult mvfxInstance_WriteRibbons(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                     mvfxLayoutId layout, const mvfxView* view,
                                     const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
                                     int64_t* ribbonCountOut)
{
    uint64_t env = mvfxFloatEnvEnter();
    mvfxResult result = mvfxInstance_WriteRibbonsWork(context, instance, emitter, layout, view,
                                                      buffers, pointCountOut, ribbonCountOut);
    mvfxFloatEnvLeave(env);
    return result;
}

static MVFX_NOINLINE mvfxResult mvfxInstance_ExpandRibbonsWork(
    mvfxContext* context, mvfxInstanceId instance, int32_t emitter, mvfxLayoutId layout,
    const mvfxView* view, const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
    int64_t* indexCountOut)
{
    return WriteStrips(context, instance, emitter, layout, view, buffers, vertexCountOut,
                       indexCountOut, false, nullptr);
}

mvfxResult mvfxInstance_ExpandRibbons(mvfxContext* context, mvfxInstanceId instance,
                                      int32_t emitter, mvfxLayoutId layout, const mvfxView* view,
                                      const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
                                      int64_t* indexCountOut)
{
    uint64_t env = mvfxFloatEnvEnter();
    mvfxResult result = mvfxInstance_ExpandRibbonsWork(context, instance, emitter, layout, view,
                                                       buffers, vertexCountOut, indexCountOut);
    mvfxFloatEnvLeave(env);
    return result;
}

static MVFX_NOINLINE mvfxResult mvfxInstance_ExpandTubesWork(
    mvfxContext* context, mvfxInstanceId instance, int32_t emitter, mvfxLayoutId layout,
    const mvfxView* view, const mvfxTubeShape* tube, const mvfxExpandBuffers* buffers,
    int64_t* vertexCountOut, int64_t* indexCountOut)
{
    if (tube == nullptr || tube->sides == 0)
    {
        if (mvfxRefusesHostCall(context))
        {
            return mvfx_errorBusy;
        }
        if (vertexCountOut != nullptr)
        {
            *vertexCountOut = 0;
        }
        if (indexCountOut != nullptr)
        {
            *indexCountOut = 0;
        }
        mvfxClearExpandBuffers(context, layout, buffers);
        if (context != nullptr)
        {
            mvfxCountMisuse(context);
        }
        return mvfx_errorInvalid;
    }
    return WriteStrips(context, instance, emitter, layout, view, buffers, vertexCountOut,
                       indexCountOut, false, tube);
}

mvfxResult mvfxInstance_ExpandTubes(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                    mvfxLayoutId layout, const mvfxView* view,
                                    const mvfxTubeShape* tube, const mvfxExpandBuffers* buffers,
                                    int64_t* vertexCountOut, int64_t* indexCountOut)
{
    uint64_t env = mvfxFloatEnvEnter();
    mvfxResult result = mvfxInstance_ExpandTubesWork(context, instance, emitter, layout, view, tube,
                                                     buffers, vertexCountOut, indexCountOut);
    mvfxFloatEnvLeave(env);
    return result;
}

static MVFX_NOINLINE mvfxResult mvfxInstance_WritePlexusWork(
    mvfxContext* context, mvfxInstanceId instance, int32_t emitter, mvfxLayoutId layout,
    const mvfxView* view, const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
    int64_t* ribbonCountOut)
{
    return WritePoints(context, instance, emitter, layout, view, buffers, pointCountOut,
                       ribbonCountOut, true);
}

mvfxResult mvfxInstance_WritePlexus(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                    mvfxLayoutId layout, const mvfxView* view,
                                    const mvfxRibbonBuffers* buffers, int64_t* pointCountOut,
                                    int64_t* ribbonCountOut)
{
    uint64_t env = mvfxFloatEnvEnter();
    mvfxResult result = mvfxInstance_WritePlexusWork(context, instance, emitter, layout, view,
                                                     buffers, pointCountOut, ribbonCountOut);
    mvfxFloatEnvLeave(env);
    return result;
}

static MVFX_NOINLINE mvfxResult mvfxInstance_ExpandPlexusWork(
    mvfxContext* context, mvfxInstanceId instance, int32_t emitter, mvfxLayoutId layout,
    const mvfxView* view, const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
    int64_t* indexCountOut)
{
    return WriteStrips(context, instance, emitter, layout, view, buffers, vertexCountOut,
                       indexCountOut, true, nullptr);
}

mvfxResult mvfxInstance_ExpandPlexus(mvfxContext* context, mvfxInstanceId instance, int32_t emitter,
                                     mvfxLayoutId layout, const mvfxView* view,
                                     const mvfxExpandBuffers* buffers, int64_t* vertexCountOut,
                                     int64_t* indexCountOut)
{
    uint64_t env = mvfxFloatEnvEnter();
    mvfxResult result = mvfxInstance_ExpandPlexusWork(context, instance, emitter, layout, view,
                                                      buffers, vertexCountOut, indexCountOut);
    mvfxFloatEnvLeave(env);
    return result;
}
