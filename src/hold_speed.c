// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "hold_speed.h"

#include <math.h>

void mvfxHoldSpeed(float* const v[3], int32_t i, float fastest)
{
    // Three components of at most half the fastest are below it together:
    // nearly every particle, let go before the divisions.
    float half = 0.5f * fastest;
    if (fabsf(v[0][i]) <= half && fabsf(v[1][i]) <= half && fabsf(v[2][i]) <= half)
    {
        return;
    }
    // Over its largest component, so no square overflows; a NaN or an
    // infinity makes the length NaN, and the velocity is left.
    double u[3] = {(double)v[0][i], (double)v[1][i], (double)v[2][i]};
    double most = fmax(fabs(u[0]), fmax(fabs(u[1]), fabs(u[2])));
    if (!(most > 0.0))
    {
        return;
    }
    double length = sqrt((u[0] / most) * (u[0] / most) + (u[1] / most) * (u[1] / most) +
                         (u[2] / most) * (u[2] / most));
    if (!(most * length > (double)fastest))
    {
        return;
    }
    double scale = (double)fastest / (most * length);
    for (int32_t k = 0; k < 3; ++k)
    {
        v[k][i] = (float)(u[k] * scale);
    }
}

bool mvfxMayBeFast(float* const v[3], int32_t first, int32_t end, float fastest)
{
    float half = 0.5f * fastest;
    const float* x = v[0];
    const float* y = v[1];
    const float* z = v[2];
    int32_t fast = 0;
    for (int32_t i = first; i < end; ++i)
    {
        fast |= (int32_t)(fabsf(x[i]) > half) | (int32_t)(fabsf(y[i]) > half) |
                (int32_t)(fabsf(z[i]) > half);
    }
    return fast != 0;
}
