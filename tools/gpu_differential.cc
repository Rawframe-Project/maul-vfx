// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The GPU part's frames against Effekseer's GPU particles, on the same
// emitter on the same GPU: the benchmarks' sprite emitter
// (bench/bench_sprite.h) at 100,000 and 1,000,000 particles, births at
// half the count a second over lives of 1.8 to 2.2 s, and at 1,000 for each
// side's cost of a frame with next to no particles.
//
// The library's side runs on the fastest adapter Maul RHI finds (Direct3D
// 12 on Windows): a planned instance's step and its simulation's passes,
// then the same with its sprites expanded on the GPU into four vertices
// of 24 bytes (position, colour in 8 bits, corner) and six indices each,
// what a host's renderer draws from. Effekseer's side runs its GPU
// particles (Effekseer 1.8) through its Direct3D 11 renderer on the
// fastest adapter DXGI offers, a GPU particle effect of its examples set
// to the same emitter, drawing into a target of 1920 by 1080; its vertex
// shader builds each sprite from the particle buffers as it draws.
//
// Each prints milliseconds a frame after 150, from its update to its
// completion with each frame waited for alone, the fastest of 360 (another
// program's work on the same GPU only slows some frames), and for
// Effekseer the GPU's milliseconds of its compute and of its drawing from
// timestamps. Maul RHI's timestamps are written at pass boundaries and two
// passes' are not ordered, so the library's figure is the frame's. The library draws
// nothing, so it has no drawing figure; a host's drawing of its quads is
// the host's.

#include "gpu_differential.h"

#include "gpu_differential_effekseer.h"

#include <cstdio>

int main()
{
    static const int counts[3] = {1000, 100000, 1000000};
    bool named = false;
    for (int n : counts)
    {
        int capacity = n + n / 10;
        double library[2] = {0.0, 0.0};
        int live = 0;
        for (int quads = 0; quads < 2; ++quads)
        {
            GpuDiffResult r{};
            if (!GpuDiffLibrary(capacity, (float)n / 2.0f, quads != 0, &r))
            {
                std::printf("the library's side failed at %d particles\n", n);
                return 1;
            }
            if (!named)
            {
                std::printf("# the library on %s\n", r.adapter);
                named = true;
            }
            library[quads] = r.frameMs;
            live = r.live;
        }
        GpuDiffEffekseerResult e{};
        if (!GpuDiffEffekseer(MVFX_EFFEKSEER_GPU_EFFECT, capacity, (n / 2 + 30) / 60, &e))
        {
            std::printf("Effekseer's side failed at %d particles\n", n);
            return 1;
        }
        if (n == counts[0])
        {
            std::printf("# Effekseer on %s\n", e.adapter);
            std::printf("%9s %9s %12s %12s %12s %12s %12s\n", "particles", "alive", "simulation",
                        "and quads", "Effekseer", "its compute", "its drawing");
        }
        std::printf("%9d %9d %9.3f ms %9.3f ms %9.3f ms %9.3f ms %9.3f ms\n", n, live, library[0],
                    library[1], e.frameMs, e.simulationMs, e.drawingMs);
    }
    return 0;
}
