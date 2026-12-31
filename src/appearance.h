// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a particle shows, taken where it is read (output, events,
// ribbons) from its stored initial values, its age and its speed by the
// values over life, never written back.

#ifndef MAUL_VFX_SRC_APPEARANCE_H
#define MAUL_VFX_SRC_APPEARANCE_H

#include "instance.h"
#include "layout.h"

#include <string.h>

// Particle i's normalized age at the instance's clock, held to [0, 1].
float mvfxNormalizedAge(const mvfxInstance* instance, int32_t emitter, int32_t i);

// The most particles a run of the functions below takes.
#define MVFX_APPEARANCE_RUN MVFX_LAYOUT_RUN

// A run of particles: their indices, and whether these follow each other.
typedef struct mvfxParticleRun
{
    int32_t indices[MVFX_APPEARANCE_RUN];
    int32_t count;
    bool together;
} mvfxParticleRun;

// A stored attribute of a run's particles.
static inline void mvfxGatherFloats(const float values[], const mvfxParticleRun* run, float out[])
{
    if (run->together)
    {
        memcpy(out, values + run->indices[0], (size_t)run->count * sizeof out[0]);
        return;
    }
    for (int32_t j = 0; j < run->count; ++j)
    {
        out[j] = values[run->indices[j]];
    }
}

// The normalized ages of a run's particles.
void mvfxNormalizedAges(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                        float out[]);

// The colours (red, green, blue, alpha) of a run's particles of those ages
// (NULL: each taken where needed).
void mvfxColorsOf(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                  const float ages[], float out[][4]);

// Their sizes along the first axes of X, Y and Z, a lane for each axis.
void mvfxSizesOf(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                 const float ages[], int32_t axes, float out[][MVFX_APPEARANCE_RUN]);

// Its colour (red, green, blue, alpha).
void mvfxColorOf(const mvfxInstance* instance, int32_t emitter, int32_t i, float out[4]);

// Its size along X, Y and Z.
void mvfxSizeOf(const mvfxInstance* instance, int32_t emitter, int32_t i, float out[3]);

// The largest a stored float attribute is in size over an emitter's live
// particles; 1 when it is not stored (its value then).
float mvfxLargestStored(const mvfxInstance* instance, int32_t emitter, mvfxAttribute attribute);

// Its flipbook frame.
uint32_t mvfxFrameOf(const mvfxInstance* instance, int32_t emitter, int32_t i);

// Custom attribute c's components.
void mvfxCustomOf(const mvfxInstance* instance, int32_t emitter, int32_t i, int32_t c,
                  float out[4]);

#endif
