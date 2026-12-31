// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Output records: each live particle's values for a layout's fields, in
// the world (relative to a view's origin) and with values over life.

#ifndef MAUL_VFX_SRC_OUTPUT_H
#define MAUL_VFX_SRC_OUTPUT_H

#include "appearance.h"
#include "instance.h"
#include "layout.h"
#include "space.h"

#include <stdint.h>

// What a record reads of a particle: the emitter, the map from its
// particles' space into the world, and the view's origin.
typedef struct mvfxRecordSource
{
    const mvfxInstance* instance;
    int32_t emitter;
    const mvfxAttributePlan* plan;
    mvfxSpaceMap map;
    const double* viewOrigin;
} mvfxRecordSource;

// A ribbon point's own values: its unit tangent in the world, its
// normalized length, its texture coordinate along, its width's factor,
// its colour's factor and its ribbon's index in the list.
typedef struct mvfxRibbonPoint
{
    float tangent[3];
    float side[3];
    float faceNormal[3];
    float length;
    float along;
    float width;
    float color[4];
    uint32_t ribbon;
    // An expanded vertex's corner coordinate.
    float corner[2];
} mvfxRibbonPoint;

// The source of an emitter's records for a view's origin.
mvfxRecordSource mvfxOpenRecordSource(const mvfxInstance* instance, int32_t emitter,
                                      const double viewOrigin[3]);

// A particle's place in the world.
void mvfxWorldPlaceOf(const mvfxRecordSource* source, int32_t particle, double out[3]);

// Writes a particle's record; a ribbon point's where point is given.
void mvfxWriteRecord(const mvfxRecordSource* source, const mvfxOutputLayout* layout,
                     int32_t particle, const mvfxRibbonPoint* point, unsigned char* record);

// Writes a ribbon point's record between particles first and second (the
// same for a point on a particle), a fraction of the way: its values
// interpolated (an orientation along the shorter way, counts the nearer
// particle's), its position the given place in the world.
void mvfxWriteRibbonRecord(const mvfxRecordSource* source, const mvfxOutputLayout* layout,
                           int32_t first, int32_t second, float fraction, const double place[3],
                           const mvfxRibbonPoint* point, unsigned char* record);

// The most points of a run of ribbon records, and the most particles
// they lie between, whose values are taken as one run too.
#define MVFX_RIBBON_RUN MVFX_APPEARANCE_RUN

// Ribbon points gathered to be written together, a field at a time, as
// mvfxWriteRibbonRecord writes each. The points of a chain share their
// particles with their neighbours, so each particle's values are taken
// once.
typedef struct mvfxRibbonRun
{
    const mvfxRecordSource* source;
    const mvfxOutputLayout* layout;
    // Where the next record written goes.
    unsigned char* records;
    int32_t count;
    int32_t particleCount;
    int32_t particles[MVFX_RIBBON_RUN];
    // Each point's particles as indices of particles, how far between them
    // it lies, its place in the world and its own values.
    int32_t firsts[MVFX_RIBBON_RUN];
    int32_t seconds[MVFX_RIBBON_RUN];
    float fractions[MVFX_RIBBON_RUN];
    double places[MVFX_RIBBON_RUN][3];
    mvfxRibbonPoint points[MVFX_RIBBON_RUN];
} mvfxRibbonRun;

// An empty run whose records go to records and on.
void mvfxOpenRibbonRun(mvfxRibbonRun* run, const mvfxRecordSource* source,
                       const mvfxOutputLayout* layout, unsigned char* records);

// Adds a point as mvfxWriteRibbonRecord takes it, the run written first
// where it is full.
void mvfxAddRibbonPoint(mvfxRibbonRun* run, int32_t first, int32_t second, float fraction,
                        const double place[3], const mvfxRibbonPoint* point);

// Writes the points added since the last write.
void mvfxWriteRibbonRun(mvfxRibbonRun* run);

// Whether a view is within its bounds.
MVFX_NODISCARD bool mvfxIsViewValid(const mvfxView* view);

// Whether a host buffer of bytes is NULL only when empty, and aligned.
MVFX_NODISCARD bool mvfxIsBufferValid(const void* buffer, int64_t bytes, uintptr_t alignment);

// The order records follow: indices into the pool, or the pool's own
// order of live particles, or its reverse.
typedef struct mvfxRecordOrder
{
    const uint32_t* indices;
    bool reverse;
    int32_t live;
} mvfxRecordOrder;

// The order an emitter's records follow for a view, the sort its def
// asks on scratch; false when the scratch is too small.
MVFX_NODISCARD bool mvfxOrderRecords(const mvfxInstance* instance, int32_t emitter,
                                     const mvfxView* view, void* scratch, int64_t scratchBytes,
                                     mvfxRecordOrder* orderOut);

// The particle of an order's r-th record.
int32_t mvfxOrderAt(const mvfxRecordOrder* order, int64_t r);

// Writes the records of the first count particles of an order.
void mvfxWriteRecords(const mvfxInstance* instance, int32_t emitter, const mvfxOutputLayout* layout,
                      const double viewOrigin[3], const mvfxRecordOrder* order,
                      unsigned char* records, int64_t count);

#endif
