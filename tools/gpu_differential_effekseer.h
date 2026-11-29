// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Effekseer's side of the GPU differential: its GPU particles through its
// Direct3D 11 renderer.

#ifndef MAUL_VFX_TOOLS_GPU_DIFFERENTIAL_EFFEKSEER_H
#define MAUL_VFX_TOOLS_GPU_DIFFERENTIAL_EFFEKSEER_H

#include <cstdint>

struct GpuDiffEffekseerResult
{
    // The adapter's name.
    char adapter[256];
    // Milliseconds a frame from its update to its completion, the fastest:
    // its update, its GPU particles. compute and its drawing.
    double frameMs;
    // The GPU's milliseconds of its compute and of its drawing, from
    // timestamps; the fastest frame's.
    double simulationMs;
    double drawingMs;
};

// The benchmarks' sprite emitter as GPU particles of the effect at
// effectPath (a GPU particle effect of Effekseer's examples): perFrame
// births a frame, room for capacity. False when it cannot run.
bool GpuDiffEffekseer(const char* effectPath, int32_t capacity, int32_t perFrame,
                      GpuDiffEffekseerResult* result);

#endif
