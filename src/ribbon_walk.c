// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "ribbon_walk.h"

#include <math.h>
#include <string.h>

int32_t mvfxChainParticle(const mvfxChain* chain, int32_t j)
{
    return (int32_t)chain->particles[j < chain->particleCount ? j : chain->particleCount - 1];
}

void mvfxChainPlace(const mvfxChain* chain, int32_t j, double out[3])
{
    if (j == chain->particleCount)
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            out[k] = chain->headPlace[k];
        }
        return;
    }
    mvfxWorldPlaceOf(chain->source, mvfxChainParticle(chain, j), out);
}

double mvfxPlaceDistance(const double a[3], const double b[3])
{
    double square = 0.0;
    for (int32_t k = 0; k < 3; ++k)
    {
        double d = b[k] - a[k];
        square += d * d;
    }
    return sqrt(square);
}

// Particle j's place in the world; past either end, the end's mirrored
// through it from its neighbour.
static void PlaceOf(const mvfxChain* chain, int32_t j, double out[3])
{
    if (j >= 0 && j < chain->count)
    {
        mvfxChainPlace(chain, j, out);
        return;
    }
    int32_t end = j < 0 ? 0 : chain->count - 1;
    int32_t next = j < 0 ? 1 : chain->count - 2;
    double a[3];
    double b[3];
    mvfxChainPlace(chain, end, a);
    mvfxChainPlace(chain, next, b);
    for (int32_t k = 0; k < 3; ++k)
    {
        out[k] = 2.0 * a[k] - b[k];
    }
}

// The places about segment s, moved on from the segment before where that
// was the last.
static mvfxStretch* StretchAt(const mvfxChain* chain, int32_t s)
{
    mvfxStretch* stretch = chain->stretch;
    if (stretch->segment == s)
    {
        return stretch;
    }
    int32_t kept = 0;
    if (stretch->segment >= 0 && stretch->segment == s - 1)
    {
        memmove(stretch->places[0], stretch->places[1], 3 * sizeof stretch->places[0]);
        kept = 3;
    }
    for (int32_t i = kept; i < 4; ++i)
    {
        PlaceOf(chain, s - 1 + i, stretch->places[i]);
        stretch->places[i][3] = 0.0;
    }
    if (kept > 0 && stretch->rooted)
    {
        stretch->roots[0] = stretch->roots[1];
        stretch->roots[1] = stretch->roots[2];
        stretch->roots[2] = sqrt(mvfxPlaceDistance(stretch->places[2], stretch->places[3]));
    }
    stretch->rooted = kept > 0 && stretch->rooted;
    stretch->segment = s;
    return stretch;
}

// (a's share of one point and b's of another) over a divisor.
static void Step(const double a[4], const double b[4], double ofA, double ofB, double over,
                 double out[4])
{
    for (int32_t k = 0; k < 4; ++k)
    {
        out[k] = (ofA * a[k] + ofB * b[k]) / over;
    }
}

// The centripetal Catmull-Rom spline's place a fraction f along segment s
// (Barry and Goldman's pyramid with knots at square roots of distance);
// the straight line where two of its points meet.
static void SplinePlace(const mvfxChain* chain, int32_t s, double f, double out[3])
{
    mvfxStretch* stretch = StretchAt(chain, s);
    const double (*p)[4] = (const double (*)[4])stretch->places;
    for (int32_t i = 0; i < 3 && !stretch->rooted; ++i)
    {
        stretch->roots[i] = sqrt(mvfxPlaceDistance(p[i], p[i + 1]));
    }
    stretch->rooted = true;
    double t[4] = {0.0, 0.0, 0.0, 0.0};
    for (int32_t i = 1; i < 4; ++i)
    {
        t[i] = t[i - 1] + stretch->roots[i - 1];
    }
    if (t[1] == t[0] || t[2] == t[1] || t[3] == t[2])
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            out[k] = p[1][k] + (p[2][k] - p[1][k]) * f;
        }
        return;
    }
    // Each step between two points, its weights and divisor the same for
    // each axis; four at once, the last of them for nothing.
    double u = t[1] + (t[2] - t[1]) * f;
    double a1[4];
    double a2[4];
    double a3[4];
    double b1[4];
    double b2[4];
    double at[4];
    Step(p[0], p[1], t[1] - u, u - t[0], t[1] - t[0], a1);
    Step(p[1], p[2], t[2] - u, u - t[1], t[2] - t[1], a2);
    Step(p[2], p[3], t[3] - u, u - t[2], t[3] - t[2], a3);
    Step(a1, a2, t[2] - u, u - t[0], t[2] - t[0], b1);
    Step(a2, a3, t[3] - u, u - t[1], t[3] - t[1], b2);
    Step(b1, b2, t[2] - u, u - t[1], t[2] - t[1], at);
    memcpy(out, at, 3 * sizeof *out);
}

// The pieces segment s is cut into: all of them, or with a bend angle the
// fewest whose turn each allows the turn from the way into s to the way
// out of s + 1.
static int32_t PiecesOf(const mvfxChain* chain, int32_t s)
{
    const mvfxCompiledEmitter* compiled = chain->compiled;
    int32_t most = chain->link ? 1 : compiled->ribbonPieces;
    if (most == 1 || compiled->ribbonCosLimits[0] < -1.5f)
    {
        return most;
    }
    const double (*p)[4] = (const double (*)[4])StretchAt(chain, s)->places;
    double in[3];
    double out[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        in[k] = p[1][k] - p[0][k];
        out[k] = p[3][k] - p[2][k];
    }
    double lengths = mvfxPlaceDistance(p[0], p[1]) * mvfxPlaceDistance(p[2], p[3]);
    if (lengths == 0.0)
    {
        return 1;
    }
    float cosine = (float)((in[0] * out[0] + in[1] * out[1] + in[2] * out[2]) / lengths);
    for (int32_t k = 1; k < most; ++k)
    {
        if (cosine >= compiled->ribbonCosLimits[k - 1])
        {
            return k;
        }
    }
    return most;
}

mvfxWalk mvfxFirstWalk(const mvfxChain* chain)
{
    return (mvfxWalk){.s = 0, .q = 0, .pieces = PiecesOf(chain, 0)};
}

void mvfxAdvanceWalk(const mvfxChain* chain, mvfxWalk* walk)
{
    if (walk->s == chain->count - 1)
    {
        walk->s = chain->count;
        return;
    }
    walk->q += 1;
    if (walk->q == walk->pieces)
    {
        walk->s += 1;
        walk->q = 0;
        walk->pieces = walk->s < chain->count - 1 ? PiecesOf(chain, walk->s) : 1;
    }
}

double mvfxWalkFraction(const mvfxWalk* walk)
{
    return (double)walk->q / (double)walk->pieces;
}

static void WalkPlace(const mvfxChain* chain, const mvfxWalk* walk, double out[3])
{
    if (walk->q == 0 && (chain->stretch == nullptr || walk->s == chain->count - 1))
    {
        mvfxChainPlace(chain, walk->s, out);
        return;
    }
    if (walk->q == 0)
    {
        memcpy(out, StretchAt(chain, walk->s)->places[1], 3 * sizeof *out);
        return;
    }
    SplinePlace(chain, walk->s, mvfxWalkFraction(walk), out);
}

void mvfxMeasureChain(mvfxChain* chain)
{
    chain->points = 0;
    chain->length = 0.0;
    double before[3] = {0.0, 0.0, 0.0};
    double here[3];
    for (mvfxWalk walk = mvfxFirstWalk(chain); walk.s < chain->count; mvfxAdvanceWalk(chain, &walk))
    {
        WalkPlace(chain, &walk, here);
        if (chain->kept != nullptr && chain->points < MVFX_CHAIN_KEPT)
        {
            memcpy(chain->kept[chain->points], here, sizeof here);
        }
        chain->length += chain->points > 0 ? mvfxPlaceDistance(before, here) : 0.0;
        chain->points += 1;
        for (int32_t k = 0; k < 3; ++k)
        {
            before[k] = here[k];
        }
    }
}

void mvfxPointPlace(const mvfxChain* chain, const mvfxWalk* walk, int64_t g, double out[3])
{
    if (chain->kept != nullptr && g < MVFX_CHAIN_KEPT)
    {
        memcpy(out, chain->kept[g], 3 * sizeof *out);
        return;
    }
    WalkPlace(chain, walk, out);
}
