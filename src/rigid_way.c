// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "rigid_way.h"

#include <float.h>
#include <math.h>
#include <stdint.h>

// How far the point t of the way lies past the farthest of the box's
// faces: negative within it.
static float PastFaces(const float h[3], const float a[3], const float d[3], float t)
{
    float past = fabsf(a[0] + t * d[0]) - h[0];
    for (int32_t k = 1; k < 3; ++k)
    {
        past = fmaxf(past, fabsf(a[k] + t * d[k]) - h[k]);
    }
    return past;
}

// How far a place on axis k lies past the box's faces there: 0 between them.
static float Over(const float h[3], int32_t k, float place)
{
    return place - fminf(fmaxf(place, -h[k]), h[k]);
}

// The square of the point t's distance from the box, 0 within it.
static float SquareOut(const float h[3], const float a[3], const float d[3], float t)
{
    float square = 0.0f;
    for (int32_t k = 0; k < 3; ++k)
    {
        float over = Over(h, k, a[k] + t * d[k]);
        square += over * over;
    }
    return square;
}

// Half that square's slope at t. On a plane of axis k's faces (k 3 for
// none) that axis has no part, whatever its rounded place says: a last bit
// there outweighs a nearly level way's slope.
static float SlopeOut(const float h[3], const float a[3], const float d[3], float t, int32_t plane)
{
    float slope = 0.0f;
    for (int32_t k = 0; k < 3; ++k)
    {
        slope += k == plane ? 0.0f : Over(h, k, a[k] + t * d[k]) * d[k];
    }
    return slope;
}

// Where the way crosses the plane of the box's face f of six; -1 where it
// runs along it.
static float Crossing(const float h[3], const float a[3], const float d[3], int32_t f)
{
    int32_t k = f / 2;
    float plane = f % 2 == 0 ? h[k] : -h[k];
    return d[k] != 0.0f ? (plane - a[k]) / d[k] : -1.0f;
}

// A place nearest to a box the way does not enter. The slope only rises,
// along a straight line between two planes, so it is 0 between the last
// plane where it falls and the first where it rises.
static float NearestOnWay(const float h[3], const float a[3], const float d[3])
{
    float low = 0.0f;
    float high = 1.0f;
    float falls = SlopeOut(h, a, d, low, 3);
    float rises = SlopeOut(h, a, d, high, 3);
    if (falls >= 0.0f || rises <= 0.0f)
    {
        return falls >= 0.0f ? low : high;
    }
    for (int32_t f = 0; f < 6; ++f)
    {
        float t = Crossing(h, a, d, f);
        if (!(t > low && t < high))
        {
            continue;
        }
        float slope = SlopeOut(h, a, d, t, f / 2);
        if (slope <= 0.0f)
        {
            low = t;
            falls = slope;
        }
        else
        {
            high = t;
            rises = slope;
        }
    }
    return low + (high - low) * (-falls / (rises - falls));
}

// The farthest place from `from`, whose distance's square is at most
// square, toward `to` (0 or 1) that keeps to it: between two planes the
// square is a parabola of the axes outside there.
static float KeptToward(const float h[3], const float a[3], const float d[3], float from, float to,
                        float square)
{
    if (SquareOut(h, a, d, to) <= square)
    {
        return to;
    }
    for (int32_t f = 0; f < 6; ++f)
    {
        float t = Crossing(h, a, d, f);
        if ((t - from) * (to - t) > 0.0f)
        {
            bool kept = SquareOut(h, a, d, t) <= square;
            from = kept ? t : from;
            to = kept ? to : t;
        }
    }
    float wide = fabsf(to - from);
    float middle = 0.5f * (from + to);
    float slope = 0.0f;
    float curve = 0.0f;
    for (int32_t k = 0; k < 3; ++k)
    {
        if (fabsf(a[k] + middle * d[k]) > h[k])
        {
            slope += Over(h, k, a[k] + from * d[k]) * d[k];
            curve += d[k] * d[k];
        }
    }
    float room = fmaxf(square - SquareOut(h, a, d, from), 0.0f);
    float under = fabsf(slope) + sqrtf(slope * slope + room * curve);
    float step = under > 0.0f ? fminf(room / under, wide) : 0.0f;
    return to > from ? from + step : from - step;
}

// The deepest of the way's places in a box, and how deep (the most past the
// faces, not negative where it does not enter). Within, the distance is the
// greatest of six straight lines, one a face, so it is least at an end or
// where a falling one meets a rising one.
static float DeepestWithin(const float h[3], const float a[3], const float d[3], float* least)
{
    float falling[3];
    float rising[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        float from = d[k] > 0.0f ? -a[k] : a[k];
        falling[k] = (d[k] != 0.0f ? from : fabsf(a[k])) - h[k];
        rising[k] = (d[k] != 0.0f ? -from : fabsf(a[k])) - h[k];
    }
    float at = 0.0f;
    *least = PastFaces(h, a, d, 0.0f);
    for (int32_t i = 0; i < 10; ++i)
    {
        float t = 1.0f;
        if (i < 9)
        {
            float closing = fabsf(d[i / 3]) + fabsf(d[i % 3]);
            t = closing > 0.0f ? (falling[i / 3] - rising[i % 3]) / closing : -1.0f;
        }
        float past = t >= 0.0f && t <= 1.0f ? PastFaces(h, a, d, t) : FLT_MAX;
        at = past < *least ? t : at;
        *least = fminf(*least, past);
    }
    return at;
}

float mvfxDeepestOnWay(const float h[3], const float a[3], const float d[3], float slack)
{
    float least;
    float at = DeepestWithin(h, a, d, &least);
    if (least > 0.0f)
    {
        at = NearestOnWay(h, a, d);
        least = sqrtf(SquareOut(h, a, d, at));
    }
    float most = least + slack;
    if (most > 0.0f)
    {
        return 0.5f * (KeptToward(h, a, d, at, 0.0f, most * most) +
                       KeptToward(h, a, d, at, 1.0f, most * most));
    }
    // Within the box shrunk by that depth.
    float low = 0.0f;
    float high = 1.0f;
    for (int32_t k = 0; k < 3; ++k)
    {
        if (d[k] != 0.0f)
        {
            float t0 = (-(h[k] + most) - a[k]) / d[k];
            float t1 = (h[k] + most - a[k]) / d[k];
            low = fmaxf(low, fminf(t0, t1));
            high = fminf(high, fmaxf(t0, t1));
        }
    }
    return 0.5f * (low + high);
}
