// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where a capsule's core lies deepest in a box (src/rigid_way.c), held to a
// plain search in binary64: never past its slack from the deepest, in the
// middle of a level run, and without a leap as the core tilts through
// level, beside the box, on its face and within it. The contacts that
// follow are test_rigid.c's and test_rhi_rigid.c's.

#include "rigid_way.h"
#include "test_harness.h"

#include <math.h>
#include <stdint.h>

#define SLACK 1e-4f

// The signed distance of the way's place t from the box, in binary64.
static double DistanceAt(const float h[3], const float a[3], const float d[3], double t)
{
    double out = 0.0;
    double within = -(double)INFINITY;
    for (int32_t k = 0; k < 3; ++k)
    {
        double past = fabs((double)a[k] + t * (double)d[k]) - (double)h[k];
        out += past > 0.0 ? past * past : 0.0;
        within = fmax(within, past);
    }
    return within > 0.0 ? sqrt(out) : within;
}

// Way and box n of a fixed sequence: across, beside and within boxes, each
// fourth nearly along a face and each fourth along an axis.
static void MakeWay(int32_t n, uint32_t* state, float h[3], float a[3], float d[3])
{
    float v[9];
    for (int32_t i = 0; i < 9; ++i)
    {
        *state = *state * 1664525u + 1013904223u;
        v[i] = (float)(*state >> 8) * 0x1p-24f;
    }
    for (int32_t k = 0; k < 3; ++k)
    {
        float wide = n % 4 == 1 ? 2.0f : 6.0f;
        h[k] = 0.2f + 1.8f * v[k];
        a[k] = wide * (v[3 + k] - 0.5f);
        d[k] = wide * (v[6 + k] - 0.5f) - a[k];
        d[k] = n % 4 == 2 && k == n % 3 ? 1e-5f * (v[6 + k] - 0.5f) : d[k];
        d[k] = n % 4 == 3 && k != n % 3 ? 0.0f : d[k];
    }
}

static void TestDeepest(void)
{
    uint32_t state = 7;
    double worst = 0.0;
    for (int32_t n = 0; n < 4000; ++n)
    {
        float h[3];
        float a[3];
        float d[3];
        MakeWay(n, &state, h, a, d);
        double least = (double)INFINITY;
        for (int32_t i = 0; i <= 2000; ++i)
        {
            least = fmin(least, DistanceAt(h, a, d, i / 2000.0));
        }
        float t = mvfxDeepestOnWay(h, a, d, SLACK);
        CHECK(t >= 0.0f && t <= 1.0f, "a place on the way");
        worst = fmax(worst, DistanceAt(h, a, d, (double)t) - least);
    }
    CHECK(worst <= 1.05 * (double)SLACK, "within its slack of the deepest");
}

static void TestLevel(void)
{
    // A core 2 long upright at the side of a box 1.4 high: the run beside
    // the box is 0.7 of it. Level, its middle; tilted from -1e-3 to 1e-3 by
    // 5e-6 it moves from near one end of the run to near the other, never
    // more than 0.03 at once.
    static const float h[3] = {0.2f, 0.7f, 1.0f};
    static const float beside[5] = {0.3f, 0.2001f, 0.2f, 0.19f, 0.1f};
    for (int32_t i = 0; i < 5; ++i)
    {
        const float a[3] = {beside[i], -1.0f, 0.0f};
        static const float up[3] = {0.0f, 2.0f, 0.0f};
        CHECK(fabsf(mvfxDeepestOnWay(h, a, up, SLACK) - 0.5f) <= 1e-6f, "a level run's middle");
        float first = 0.0f;
        float before = 0.0f;
        float leap = 0.0f;
        for (int32_t n = -200; n <= 200; ++n)
        {
            float tilt = 5e-6f * (float)n;
            const float from[3] = {beside[i] - tilt, -1.0f, 0.0f};
            const float d[3] = {2.0f * tilt, 2.0f, 0.0f};
            float t = mvfxDeepestOnWay(h, from, d, SLACK);
            leap = n == -200 ? 0.0f : fmaxf(leap, fabsf(t - before));
            first = n == -200 ? t : first;
            before = t;
        }
        CHECK(leap <= 0.03f && first >= 0.7f && before <= 0.3f, "no leap as the core tilts");
    }
}

int main(void)
{
    TestDeepest();
    TestLevel();
    return s_failures == 0 ? 0 : 1;
}
