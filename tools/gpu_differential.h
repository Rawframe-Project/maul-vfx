// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The library's side of the GPU differential, in C: the benchmarks' sprite
// emitter planned on the fastest adapter Maul RHI finds.

#ifndef MAUL_VFX_TOOLS_GPU_DIFFERENTIAL_H
#define MAUL_VFX_TOOLS_GPU_DIFFERENTIAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct GpuDiffResult
    {
        // The adapter's name, set by the first call.
        char adapter[256];
        // Milliseconds a frame from its step to its completion, the fastest.
        double frameMs;
        // The particles alive after the last run.
        int32_t live;
    } GpuDiffResult;

    // Frames of the emitter of capacity particles at rate a second: the
    // step and the simulation's passes, with quads also its sprites
    // expanded into four vertices and six indices each. False when there is
    // no hardware adapter or a frame fails.
    bool GpuDiffLibrary(int32_t capacity, float rate, bool quads, GpuDiffResult* result);

#ifdef __cplusplus
}
#endif

#endif
