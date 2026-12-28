// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Liquid flows: a column in a box under gravity settling, its density
// within its bound, its compression rising with depth, its height held
// once settled and no particle out of the box; a dam break's front against
// Martin and Moyce's measurements. Apart from the other liquid tests so
// each test fits well inside the suite's timeout under sanitizers.

#include "liquid_scene.h"

#include <math.h>
#include <string.h>

// A particle's density over the rest density at the emitter's places, in
// binary64 over every particle.
static double DensityAt(const Kernel* kernel, int32_t i)
{
    double sum = 0.0;
    for (int32_t j = 0; j < Count(); ++j)
    {
        double dx = (double)Places(0)[i] - (double)Places(0)[j];
        double dy = (double)Places(1)[i] - (double)Places(1)[j];
        sum += Poly6(kernel, dx * dx + dy * dy);
    }
    return sum * kernel->restInverse;
}

// The value that SPRAY of the liquid's particles are past, of places on an
// axis, none below 0: where the liquid ends. A few drops fly on their own,
// and a rounding decides where they are.
#define SPRAY 8
static float Edge(const float* places)
{
    float past[SPRAY + 1] = {0.0f};
    for (int32_t i = 0; i < Count(); ++i)
    {
        float place = places[i];
        for (int32_t k = 0; k <= SPRAY; ++k)
        {
            float held = past[k];
            past[k] = fmaxf(held, place);
            place = fminf(held, place);
        }
    }
    return past[SPRAY];
}

// Whether every particle is in the box 0.6 wide.
static bool InBox(void)
{
    bool inside = true;
    for (int32_t i = 0; i < Count(); ++i)
    {
        inside =
            inside && Places(0)[i] >= -1e-4f && Places(0)[i] <= 0.6001f && Places(1)[i] >= -1e-4f;
    }
    return inside;
}

// The mean speed of the emitter's particles.
static float MeanSpeed(void)
{
    const float* vx = Velocities(0);
    const float* vy = Velocities(1);
    double sum = 0.0;
    for (int32_t i = 0; i < Count(); ++i)
    {
        sum += sqrt((double)vx[i] * (double)vx[i] + (double)vy[i] * (double)vy[i]);
    }
    return (float)(sum / (double)Count());
}

static void TestColumn(void)
{
    // A column 12 wide and 24 tall at spacing 0.05 in a box 0.6 wide kept
    // inside, gravity 9.81 down, the defaults: no particle ever leaves the
    // box; settled after 2 s, its top moves by at most 2% over 2 s more and
    // its mean speed is below 0.3; the inner particles' density (those a
    // kernel radius from the surface and the walls) is within 3% of 1; the
    // bottom third's is above the top third's.
    static double places[12 * 24 * 3];
    for (int32_t i = 0; i < 12 * 24; ++i)
    {
        places[3 * i] = 0.025 + 0.05 * (double)(i % 12);
        places[3 * i + 1] = 0.025 + 0.05 * (double)(i / 12);
        places[3 * i + 2] = 0.0;
    }
    const mvfxCollider box = {.kind = mvfx_colliderBox,
                              .inside = true,
                              .center = {0.3f, 1.0f, 0.0f},
                              .halfExtents = {0.3f, 1.0f, 1.0f},
                              .rotation = {0, 0, 0, 1}};
    mvfxEmitterDef emitter = Emitter(0.05f);
    emitter.motion.gravity[1] = -9.81f;
    emitter.collision.enable = true;
    emitter.colliders = &box;
    emitter.colliderCount = 1;
    Open(&emitter, places, 12 * 24);
    Steps(120);
    bool inside = InBox();
    float settled = Edge(Places(1));
    Steps(120);
    inside = inside && InBox();
    float top = Edge(Places(1));
    float speed = MeanSpeed();
    Kernel kernel = KernelOf(&emitter.liquid, 1.0);
    float radius = (float)kernel.radius;
    double worst = 0.0;
    double sums[2] = {0.0, 0.0};
    int32_t counts[2] = {0, 0};
    for (int32_t i = 0; i < Count(); ++i)
    {
        float x = Places(0)[i];
        float y = Places(1)[i];
        bool inner = y < top - radius && x > radius && x < 0.6f - radius && y > radius;
        double density = DensityAt(&kernel, i);
        worst = inner ? fmax(worst, fabs(density - 1.0)) : worst;
        int32_t third = y < top / 3.0f ? 0 : (y > 2.0f * top / 3.0f ? 1 : -1);
        if (inner && third >= 0)
        {
            sums[third] += density;
            counts[third] += 1;
        }
    }
    bool deeper =
        counts[0] > 0 && counts[1] > 0 && sums[0] / (double)counts[0] > sums[1] / (double)counts[1];
    CHECK(Count() == 12 * 24 && inside, "a column stays in its box");
    CHECK(worst <= 0.03, "a column's density within its bound");
    CHECK(deeper, "a column compressed by its depth");
    CHECK(fabsf(top - settled) <= 0.02f * settled && speed < 0.3f, "a column settles");
    mvfxDestroyContext(s_context);
}

// The surge front of Martin and Moyce's square column (1952, part IV,
// table 1, n^2 = 1, the mean of the runs with a = 2.25 in): Z = z / a
// against T = t (g / a)^(1/2), their times set so that Z is 1.44 at T 0.80.
static const double s_damZ[] = {1.67, 1.89, 2.11, 2.33, 2.56, 2.78, 3.00, 3.22,
                                3.44, 3.67, 3.89, 4.11, 4.33, 4.56, 4.78, 5.00};
static const double s_damT[] = {0.97, 1.14, 1.29, 1.45, 1.62, 1.76, 1.93, 2.07,
                                2.24, 2.40, 2.54, 2.71, 2.87, 3.04, 3.21, 3.32};

// The liquid's front over a: its edge plus half a spacing.
static double Front(double a, double spacing)
{
    return ((double)Edge(Places(0)) + 0.5 * spacing) / a;
}

// Z at time T on a stepped record, linear between steps; -1 outside it.
static double ZAt(const double* times, const double* zs, int32_t count, double time)
{
    for (int32_t k = 1; k < count; ++k)
    {
        if (times[k - 1] <= time && times[k] >= time)
        {
            double share = (time - times[k - 1]) / (times[k] - times[k - 1]);
            return zs[k - 1] + share * (zs[k] - zs[k - 1]);
        }
    }
    return -1.0;
}

// The fronts of one filling at their times, into fronts: a square column of
// side a = 0.6, 24 particles a side, each moved by up to 2% of the spacing
// (none in filling 0), in the corner of a box 4.8 long, the defaults,
// stepped at 120 a second.
static void BreakDam(int32_t filling, double fronts[16])
{
    const double a = 0.6;
    const double spacing = a / 24.0;
    static double places[24 * 24 * 3];
    uint32_t random = (uint32_t)filling * 7919u;
    for (int32_t i = 0; i < 24 * 24; ++i)
    {
        const int32_t cell[2] = {i % 24, i / 24};
        for (int32_t k = 0; k < 2; ++k)
        {
            random = random * 1664525u + 1013904223u;
            double moved = filling != 0 ? 0.04 * ((double)(random >> 8u) * 0x1p-24 - 0.5) : 0.0;
            places[3 * i + k] = spacing * (0.5 + (double)cell[k] + moved);
        }
        places[3 * i + 2] = 0.0;
    }
    const mvfxCollider box = {.kind = mvfx_colliderBox,
                              .inside = true,
                              .center = {2.4f, 1.0f, 0.0f},
                              .halfExtents = {2.4f, 1.0f, 1.0f},
                              .rotation = {0, 0, 0, 1}};
    mvfxEmitterDef emitter = Emitter((float)spacing);
    emitter.motion.gravity[1] = -9.81f;
    emitter.collision.enable = true;
    emitter.colliders = &box;
    emitter.colliderCount = 1;
    Open(&emitter, places, 24 * 24);
    static double times[128];
    static double zs[128];
    double unit = sqrt(9.81 / a);
    for (int32_t s = 0; s < 128; ++s)
    {
        Step(MVFX_TICKS_PER_SECOND / 120);
        times[s] = (double)(s + 1) / 120.0 * unit;
        zs[s] = Front(a, spacing);
    }
    mvfxDestroyContext(s_context);
    // Their clock: T at Z 1.44 is 0.80.
    double shift = 0.0;
    for (int32_t k = 1; k < 128 && shift == 0.0; ++k)
    {
        if (zs[k - 1] < 1.44 && zs[k] >= 1.44)
        {
            double share = (1.44 - zs[k - 1]) / (zs[k] - zs[k - 1]);
            shift = 0.80 - (times[k - 1] + share * (times[k] - times[k - 1]));
        }
    }
    CHECK(shift != 0.0, "a front past 1.44 of the column's side");
    for (int32_t m = 0; m < 16; ++m)
    {
        fronts[m] = ZAt(times, zs, 128, s_damT[m] - shift);
    }
}

static void TestDamBreak(void)
{
    // The mean front of three fillings, timed as Martin and Moyce's was, is
    // within 12% of theirs from Z 1.67 to 5: 4% ahead of it on average, its
    // floor without friction. Eight sets of three gave 9% to 11.5%; one
    // filling's own is up to 14% off, as a rounding of its places decides.
    enum
    {
        FILLINGS = 3
    };
    double mean[16] = {0.0};
    for (int32_t f = 0; f < FILLINGS; ++f)
    {
        double fronts[16];
        BreakDam(f, fronts);
        for (int32_t m = 0; m < 16; ++m)
        {
            mean[m] += fronts[m] / FILLINGS;
        }
    }
    double worst = 0.0;
    for (int32_t m = 0; m < 16; ++m)
    {
        worst = fmax(worst, fabs(mean[m] - s_damZ[m]) / s_damZ[m]);
    }
    printf("a dam break's mean front at most %.4f of itself apart\n", worst);
    CHECK(worst <= 0.12, "a dam break's front as Martin and Moyce measured");
}

int main(void)
{
    TestColumn();
    TestDamBreak();
    return s_failures;
}
