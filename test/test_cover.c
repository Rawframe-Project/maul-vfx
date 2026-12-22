// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Covers: the refusals; the light left a body's particles against the sum
// over every particle nearer the light, for a cloud, a deep column and
// fine dust; what the whole body leaves the ground; emitters sharing a
// cover shading each other; a frame that stays while things move inside it
// and changes size late; a light turned by a parameter, and none; a body
// past the ceiling; a body far from the origin, turned and scaled; stops,
// restarts and planned instances.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/output.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MOST 40000

static mvfxContext* s_context;
static mvfxInstanceId s_instance;
static TestParticle s_particles[2][MOST];
static uint32_t s_draw;

// A number drawn from 0 to below 1.
static float Drawn(void)
{
    s_draw = s_draw * 747796405u + 2891336453u;
    uint32_t w = ((s_draw >> ((s_draw >> 28u) + 4u)) ^ s_draw) * 277803737u;
    return (float)(((w >> 22u) ^ w) >> 8u) * 0x1p-24f;
}

// An emitter of the host's particles alone, at rest for good, in cover 0.
static mvfxEmitterDef Hosted(int32_t capacity)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = capacity;
    emitter.hostSpawnCapacity = capacity;
    emitter.rate = 0.0f;
    emitter.lifetime = mvfxMakeRangeSource(1000.0f, 1000.0f);
    emitter.size.kind = mvfx_sourceRange;
    emitter.color.kind = mvfx_sourceRange;
    for (int32_t k = 0; k < 4; ++k)
    {
        emitter.size.min[k] = 1.0f;
        emitter.size.max[k] = 1.0f;
        emitter.color.min[k] = 1.0f;
        emitter.color.max[k] = 1.0f;
    }
    emitter.cover = 0;
    return emitter;
}

// Whether an effect of the emitters and covers is made, and an instance.
static bool Open(const mvfxEmitterDef* emitters, int32_t emitterCount, const mvfxCoverDef* covers,
                 int32_t coverCount, bool planned)
{
    static const float parameters[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &s_context) == mvfx_success, "context");
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = emitters;
    def.emitterCount = emitterCount;
    def.covers = covers;
    def.coverCount = coverCount;
    def.parameters = parameters;
    def.parameterCount = 1;
    mvfxEffectId effect = {0};
    if (mvfxCreateEffect(s_context, &def, &effect, NULL) != mvfx_success)
    {
        mvfxDestroyContext(s_context);
        return false;
    }
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.planned = planned;
    CHECK(mvfxCreateInstance(s_context, &instanceDef, &s_instance) == mvfx_success, "instance");
    return true;
}

static bool IsNear(float value, float wanted, float tolerance)
{
    return fabsf(value - wanted) <= tolerance;
}

static void Step(void)
{
    CHECK(mvfxContext_Step(s_context, 1.0 / 60.0) == mvfx_success, "stepped");
}

// Adds one particle at rest to an emitter.
static void Add(int32_t emitter, double x, double y, double z, float size, float alpha)
{
    const double position[3] = {x, y, z};
    const float still[3] = {0.0f, 0.0f, 0.0f};
    const float sizes[3] = {size, size, size};
    const float color[4] = {1.0f, 1.0f, 1.0f, alpha};
    const mvfxSpawnRequest request = {
        .count = 1, .positions = position, .velocities = still, .colors = color, .sizes = sizes};
    CHECK(mvfxInstance_Spawn(s_context, s_instance, emitter, &request) == mvfx_success, "added");
}

static mvfxCoverInfo Info(void)
{
    mvfxCoverInfo info;
    CHECK(mvfxInstance_GetCoverInfo(s_context, s_instance, 0, &info) == mvfx_success, "info");
    return info;
}

// Cover 0's whole depth, two floats a cell, in a static buffer.
static const float* Ground(int32_t size)
{
    static _Alignas(16) float values[2 * MVFX_MAX_COVER_SIZE * MVFX_MAX_COVER_SIZE];
    const mvfxCoverRead read = {.format = mvfx_formatFloat32};
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values,
                                 2 * (int64_t)sizeof(float) * size * size) == mvfx_success,
          "read");
    return values;
}

// The optical depth between particle i and a light toward `to`, by the sum
// over every particle nearer it: each a disc of what it hides at its
// middle, falling with the square of the distance.
static double Exact(const TestParticle* particles, int32_t count, int32_t i, const double to[3])
{
    double sum = 0.0;
    for (int32_t j = 0; j < count; ++j)
    {
        double d[3];
        double along = 0.0;
        double square = 0.0;
        for (int32_t k = 0; k < 3; ++k)
        {
            d[k] = (double)particles[j].position[k] - (double)particles[i].position[k];
            along += d[k] * to[k];
            square += d[k] * d[k];
        }
        double radius = 0.5 * (double)particles[j].size[0];
        double share = 1.0 - (square - along * along) / (radius * radius);
        if (along > 0.0 && share > 0.0)
        {
            sum -= log(1.0 - (double)particles[j].color[3]) * share;
        }
    }
    return sum;
}

// The light left, exp(-cover), of emitter 0's particles against the exact
// sum's: its root mean square error, and its mean's.
static void Compare(const double to[3], double* rms, double* bias)
{
    int32_t count = ReadParticles(s_context, s_instance, 0, s_particles[0], MOST);
    CHECK(count > 0, "particles");
    double squares = 0.0;
    double sum = 0.0;
    for (int32_t i = 0; i < count; ++i)
    {
        double error =
            exp(-(double)s_particles[0][i].cover) - exp(-Exact(s_particles[0], count, i, to));
        squares += error * error;
        sum += error;
    }
    *rms = sqrt(squares / count);
    *bias = fabs(sum / count);
}

// The bodies of test_against_the_sum: a cloud, a deep column under the
// light, and dust finer than the map's cells.
static void Fill(int32_t body, int32_t count)
{
    s_draw = 7;
    for (int32_t i = 0; i < count; ++i)
    {
        float a = Drawn() + Drawn() + Drawn() - 1.5f;
        float b = Drawn() + Drawn() + Drawn() - 1.5f;
        float c = Drawn() + Drawn() + Drawn() - 1.5f;
        float size = Drawn();
        switch (body)
        {
        case 0:
            Add(0, (double)(6.0f * a), (double)(2.0f * b), (double)(4.0f * c), 0.4f + 0.8f * size,
                0.15f);
            break;
        case 1:
            Add(0, (double)a, (double)(12.0f * Drawn()), (double)c, 0.3f + 1.2f * size, 0.2f);
            break;
        default:
            Add(0, (double)(16.0f * Drawn()), (double)(0.8f * Drawn()), (double)(16.0f * Drawn()),
                0.03f + 0.05f * size, 0.6f);
            break;
        }
    }
}

// The light left particles by the map against the sum over every particle
// nearer the light, for three bodies and two lights.
static void TestAgainstTheSum(void)
{
    static const int32_t counts[3] = {1900, 1900, 3000};
    // What 64 cells in 32 slices tell apart; dust finer than a cell has its
    // neighborhood's light, right on average.
    static const double most[3] = {0.065, 0.05, 0.12};
    static const double lights[2][3] = {{0.0, 1.0, 0.0}, {0.6, 0.48, -0.64}};
    for (int32_t body = 0; body < 3; ++body)
    {
        for (int32_t light = 0; light < 2; ++light)
        {
            mvfxEmitterDef emitter = Hosted(counts[body]);
            mvfxCoverDef cover = mvfxDefaultCoverDef();
            for (int32_t k = 0; k < 3; ++k)
            {
                // Its length says nothing.
                cover.direction[k] = 25.0f * (float)lights[light][k];
            }
            CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
            Fill(body, counts[body]);
            Step();
            double rms = 1.0;
            double bias = 1.0;
            Compare(lights[light], &rms, &bias);
            printf("body %d, light %d: light off by %.4f rms, %.4f on average\n", (int)body,
                   (int)light, rms, bias);
            CHECK(rms < most[body] && bias < 0.012, "the light left is the sum's");
            mvfxDestroyContext(s_context);
        }
    }
}

// One particle under another: the nearer sees the light whole, the farther
// what the nearer lets through, and one beside them all of it.
static void TestTwoParticles(void)
{
    mvfxEmitterDef emitter = Hosted(8);
    emitter.coverOpacity = 0.5f;
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
    Add(0, 0.0, 3.0, 0.0, 2.0f, 0.8f);
    Add(0, 0.0, 0.0, 0.0, 2.0f, 0.8f);
    Add(0, 4.0, 0.0, 0.0, 2.0f, 0.8f);
    Step();
    CHECK(ReadParticles(s_context, s_instance, 0, s_particles[0], MOST) == 3, "three");
    // What one hides: half its alpha.
    float depth = -logf(1.0f - 0.4f);
    CHECK(s_particles[0][0].cover < 1e-3f, "the nearer in the light");
    CHECK(IsNear(s_particles[0][1].cover, depth, 0.02f), "the farther behind it");
    CHECK(s_particles[0][2].cover < 1e-3f, "the one beside in the light");
    mvfxDestroyContext(s_context);
}

// The whole body's depth for the ground: its sum over the map is what the
// discs add in all, the border is empty, and the mean distance lies
// between the nearest particle and the farthest.
static void TestGround(void)
{
    mvfxEmitterDef emitter = Hosted(400);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
    s_draw = 3;
    double whole = 0.0;
    for (int32_t i = 0; i < 400; ++i)
    {
        float size = i % 2 == 0 ? 1.0f : 0.02f;
        float alpha = i % 2 == 0 ? 0.2f : 0.9f;
        double radius = 0.5 * (double)size;
        whole += -log(1.0 - (double)alpha) * 0.5 * 3.14159265358979 * radius * radius;
        // Two layers, a quarter of the particles in the nearer one.
        Add(0, (double)(8.0f * Drawn()), i % 4 < 1 ? 4.0 : 0.0, (double)(8.0f * Drawn()), size,
            alpha);
    }
    Step();
    mvfxCoverInfo info = Info();
    CHECK(info.filled && info.size == 64, "a body in it");
    const float* ground = Ground(info.size);
    double side = sqrt((double)(info.edgeX[0] * info.edgeX[0] + info.edgeX[1] * info.edgeX[1] +
                                info.edgeX[2] * info.edgeX[2]));
    double cell = side / info.size;
    double sum = 0.0;
    double weighted = 0.0;
    bool bordered = true;
    for (int32_t y = 0; y < info.size; ++y)
    {
        for (int32_t x = 0; x < info.size; ++x)
        {
            const float* at = &ground[2 * (y * info.size + x)];
            bool border = x == 0 || y == 0 || x == info.size - 1 || y == info.size - 1;
            bordered = bordered && (!border || (at[0] == 0.0f && at[1] == 0.0f)) && at[1] >= 0.0f &&
                       at[1] <= at[0];
            sum += (double)at[0] * cell * cell;
            weighted += (double)at[1] * cell * cell;
        }
    }
    printf("ground: %.4f of %.4f, %.4f of the way\n", sum, whole, weighted / sum);
    CHECK(bordered, "an empty border");
    CHECK(fabs(sum - whole) < 0.01 * whole, "the body's depth in all");
    CHECK(fabs(weighted / sum - 0.5) < 0.02, "half of what it hides in each layer");
    // The plane through the corner is at the nearest layer, the farthest
    // straight down from it.
    CHECK(fabs(info.corner[1] - 4.0) < 1e-6 && fabsf(info.away[1] + 4.0f) < 1e-5f, "its place");

    // The same as half floats, a row at a pitch.
    static _Alignas(16) uint8_t halves[64 * 300];
    const mvfxCoverRead read = {.format = mvfx_formatFloat16, .rowBytes = 300};
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, halves, sizeof halves) ==
              mvfx_success,
          "read as half floats");
    mvfxDestroyContext(s_context);
}

// Two emitters over each other: they shade each other where they name one
// cover, and not where each has its own.
static void TestShared(void)
{
    for (int32_t apart = 0; apart < 2; ++apart)
    {
        mvfxEmitterDef emitters[2] = {Hosted(4), Hosted(4)};
        emitters[1].cover = apart;
        mvfxCoverDef covers[2] = {mvfxDefaultCoverDef(), mvfxDefaultCoverDef()};
        CHECK(Open(emitters, 2, covers, 2, false), "opened");
        Add(0, 0.0, 0.0, 0.0, 1.0f, 0.5f);
        Add(1, 0.0, 1.0, 0.0, 1.0f, 0.5f);
        Step();
        CHECK(ReadParticles(s_context, s_instance, 0, s_particles[0], MOST) == 1, "the lower");
        CHECK(ReadParticles(s_context, s_instance, 1, s_particles[1], MOST) == 1, "the upper");
        float wanted = apart == 0 ? logf(2.0f) : 0.0f;
        CHECK(IsNear(s_particles[0][0].cover, wanted, 0.02f), "the lower shaded by its cover");
        CHECK(IsNear(s_particles[1][0].cover, 0.0f, 1e-3f), "the upper in the light");
        mvfxDestroyContext(s_context);
    }
}

// The frame keeps still while a particle moves inside the body, and the
// body's own map with it; a cell grows at once and shrinks late.
static void TestSteadyFrame(void)
{
    mvfxEmitterDef emitters[2] = {Hosted(4), Hosted(1)};
    emitters[1].coverOpacity = 0.0f;
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(emitters, 2, &cover, 1, false), "opened");
    Add(0, -3.0, 0.0, -3.0, 1.0f, 0.5f);
    Add(0, 3.0, 2.0, 3.0, 1.0f, 0.5f);
    const double inside[3] = {-1.0, 1.0, 0.5};
    const float moving[3] = {1.0f, 0.1f, -0.3f};
    const mvfxSpawnRequest request = {.count = 1, .positions = inside, .velocities = moving};
    CHECK(mvfxInstance_Spawn(s_context, s_instance, 1, &request) == mvfx_success, "a mover");
    Step();
    mvfxCoverInfo first = Info();
    static float before[2 * 64 * 64];
    memcpy(before, Ground(64), sizeof before);
    bool same = true;
    for (int32_t i = 0; i < 30; ++i)
    {
        Step();
        mvfxCoverInfo now = Info();
        same = same && memcmp(&now, &first, sizeof now) == 0 &&
               memcmp(Ground(64), before, sizeof before) == 0;
    }
    CHECK(same, "a still body keeps its map to the bit");
    mvfxDestroyContext(s_context);

    // A local body scaled up by a hundredth a step, then down again.
    mvfxEmitterDef local = Hosted(4);
    local.space = mvfx_spaceLocal;
    CHECK(Open(&local, 1, &cover, 1, false), "opened");
    Add(0, -3.0, 0.0, -3.0, 1.0f, 0.5f);
    Add(0, 3.0, 0.0, 3.0, 1.0f, 0.5f);
    static const double origin[3] = {0.0, 0.0, 0.0};
    static const float unturned[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int32_t grown = 0;
    int32_t shrunk = 0;
    float edge = 0.0f;
    float scale = 1.0f;
    for (int32_t i = 0; i < 120; ++i)
    {
        scale *= i < 60 ? 1.01f : 1.0f / 1.01f;
        CHECK(mvfxInstance_SetTransform(s_context, s_instance, origin, unturned, scale, false) ==
                  mvfx_success,
              "scaled");
        Step();
        float now = Info().edgeX[0] + Info().edgeX[1] + Info().edgeX[2];
        grown += edge != 0.0f && fabsf(now) > fabsf(edge) ? 1 : 0;
        shrunk += fabsf(now) < fabsf(edge) ? 1 : 0;
        // A fall of a tenth from the top changes nothing yet.
        CHECK(i < 60 || i >= 63 || now == edge, "it shrinks late");
        edge = now;
    }
    printf("scaled by 1.8 and back: %d sizes up, %d down\n", (int)grown, (int)shrunk);
    CHECK(grown >= 3 && grown <= 4 && shrunk >= 2 && shrunk <= 4, "sizes in steps of 2^(1/4)");
    mvfxDestroyContext(s_context);
}

// A light a parameter turns: from above, from the side, and none.
static void TestTurnedLight(void)
{
    mvfxEmitterDef emitter = Hosted(4);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    cover.directionParameter = 0;
    CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
    Add(0, 0.0, 0.0, 0.0, 1.0f, 0.5f);
    Add(0, 0.0, 2.0, 0.0, 1.0f, 0.5f);
    Add(0, 2.0, 0.0, 0.0, 1.0f, 0.5f);
    static const float lights[4][4] = {{0.0f, 9.0f, 0.0f, 0.0f},
                                       {1.0f, 0.0f, 0.0f, 0.0f},
                                       {0.0f, 0.0f, 0.0f, 0.0f},
                                       {0.0f, -1.0f, 0.0f, 0.0f}};
    // Which particle each light leaves in shade, -1 for none.
    static const int32_t shaded[4] = {0, 0, -1, 1};
    for (int32_t l = 0; l < 4; ++l)
    {
        CHECK(mvfxInstance_SetParameter(s_context, s_instance, 0, lights[l]) == mvfx_success,
              "turned");
        Step();
        CHECK(ReadParticles(s_context, s_instance, 0, s_particles[0], MOST) == 3, "three");
        for (int32_t i = 0; i < 3; ++i)
        {
            CHECK(IsNear(s_particles[0][i].cover, i == shaded[l] ? logf(2.0f) : 0.0f, 0.02f),
                  "what stands before it");
        }
        CHECK(Info().filled == (l != 2), "a body only in a light");
    }
    const float* ground = Ground(64);
    CHECK(ground != NULL, "read");
    mvfxDestroyContext(s_context);
}

// A body with every particle in one place, far past the ceiling: finite,
// at the ceiling, and read out held.
static void TestCeiling(void)
{
    enum
    {
        COUNT = 20000
    };
    mvfxEmitterDef emitter = Hosted(COUNT);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
    for (int32_t i = 0; i < COUNT; ++i)
    {
        Add(0, 0.0, i % 2 == 0 ? 1.0 : 0.0, 0.0, 4.0f, 1.0f);
    }
    Step();
    CHECK(ReadParticles(s_context, s_instance, 0, s_particles[0], MOST) == COUNT, "all");
    bool held = true;
    for (int32_t i = 0; i < COUNT; ++i)
    {
        float c = s_particles[0][i].cover;
        held = held && isfinite(c) && c <= 1024.0f && c > 100.0f;
    }
    CHECK(held, "held to the ceiling");
    const float* ground = Ground(64);
    float most = 0.0f;
    for (int32_t i = 0; i < 64 * 64; ++i)
    {
        most = fmaxf(most, ground[2 * i]);
    }
    CHECK(most == MVFX_MAX_COVER_DEPTH, "read out held");
    mvfxDestroyContext(s_context);
}

// A body far from the world's origin, its instance turned and scaled, has
// the covers it has at home.
static void TestFarAway(void)
{
    static const double places[2][3] = {{0.0, 0.0, 0.0}, {3.0e7, -2.0e6, 5.0e7}};
    static const float turns[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.6f, 0.0f, 0.8f}};
    for (int32_t p = 0; p < 2; ++p)
    {
        mvfxEmitterDef emitter = Hosted(500);
        emitter.space = mvfx_spaceLocal;
        mvfxCoverDef cover = mvfxDefaultCoverDef();
        cover.size = 128;
        cover.slices = 64;
        CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
        CHECK(mvfxInstance_SetTransform(s_context, s_instance, places[p], turns[p],
                                        p == 0 ? 1.0f : 40.0f, true) == mvfx_success,
              "placed");
        Fill(1, 500);
        Step();
        CHECK(ReadParticles(s_context, s_instance, 0, s_particles[p], MOST) == 500, "all");
        mvfxDestroyContext(s_context);
    }
    double squares = 0.0;
    for (int32_t i = 0; i < 500; ++i)
    {
        double d = exp(-(double)s_particles[0][i].cover) - exp(-(double)s_particles[1][i].cover);
        squares += d * d;
    }
    printf("far away: %.4f rms apart\n", sqrt(squares / 500.0));
    CHECK(sqrt(squares / 500.0) < 0.03, "the same light far away");
}

// A stop that clears and a restart leave no body, nor does a planned
// instance have one to read.
static void TestLife(void)
{
    mvfxEmitterDef emitter = Hosted(4);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(&emitter, 1, &cover, 1, false), "opened");
    CHECK(!Info().filled && Ground(64)[2 * 32 * 65] == 0.0f, "nothing before a step");
    Add(0, 0.0, 0.0, 0.0, 1.0f, 0.5f);
    Step();
    CHECK(Info().filled, "a body");
    CHECK(mvfxInstance_Restart(s_context, s_instance) == mvfx_success && !Info().filled,
          "none after a restart");
    Add(0, 0.0, 0.0, 0.0, 1.0f, 0.5f);
    Step();
    CHECK(Info().filled, "a body again");
    CHECK(mvfxInstance_Stop(s_context, s_instance, mvfx_stopAndClear) == mvfx_success &&
              !Info().filled,
          "none after a clear");

    mvfxCoverInfo info;
    static _Alignas(16) float values[2 * 64 * 64];
    mvfxCoverRead read = {.format = mvfx_formatFloat32};
    int64_t bytes = sizeof values;
    CHECK(mvfxInstance_GetCoverInfo(s_context, s_instance, 1, &info) == mvfx_errorInvalid &&
              mvfxInstance_GetCoverInfo(s_context, s_instance, 0, NULL) == mvfx_errorInvalid &&
              mvfxInstance_GetCoverInfo(NULL, s_instance, 0, &info) == mvfx_errorInvalid,
          "an info's arguments");
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, -1, &read, values, bytes) ==
                  mvfx_errorInvalid &&
              mvfxInstance_ReadCover(s_context, s_instance, 0, NULL, values, bytes) ==
                  mvfx_errorInvalid &&
              mvfxInstance_ReadCover(s_context, s_instance, 0, &read, NULL, bytes) ==
                  mvfx_errorInvalid &&
              mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, bytes - 1) ==
                  mvfx_errorInvalid,
          "a read's arguments");
    read.rowBytes = 511;
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, bytes) ==
              mvfx_errorInvalid,
          "a pitch below a row");
    read = (mvfxCoverRead){.format = mvfx_formatUnorm8};
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, bytes) ==
              mvfx_errorInvalid,
          "a format it is not read in");
    mvfxDestroyContext(s_context);

    CHECK(Open(&emitter, 1, &cover, 1, true), "opened planned");
    read = (mvfxCoverRead){.format = mvfx_formatFloat32};
    values[0] = 1.0f;
    CHECK(mvfxInstance_GetCoverInfo(s_context, s_instance, 0, &info) == mvfx_errorUnsupported &&
              mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, bytes) ==
                  mvfx_errorUnsupported &&
              values[0] == 0.0f,
          "a planned instance's is its simulation's");
    mvfxDestroyContext(s_context);
}

// Spoils a valid cover and its emitter by case c.
static void Spoil(int32_t c, mvfxCoverDef* cover, mvfxEmitterDef* emitter)
{
    switch (c)
    {
    case 0:
        cover->cookie ^= 1u;
        break;
    case 1:
        cover->direction[1] = 0.0f;
        break;
    case 2:
        cover->direction[0] = NAN;
        break;
    case 3:
        cover->directionParameter = 1;
        break;
    case 4:
        cover->directionParameter = -2;
        break;
    case 5:
        cover->size = 8;
        break;
    case 6:
        cover->size = 48;
        break;
    case 7:
        cover->size = 256;
        break;
    case 8:
        cover->slices = 3;
        break;
    case 9:
        cover->slices = 65;
        break;
    case 10:
        emitter->cover = 1;
        break;
    case 11:
        emitter->cover = -2;
        break;
    case 12:
        emitter->coverOpacity = 1.5f;
        break;
    case 13:
        emitter->coverOpacity = NAN;
        break;
    default:
        emitter->ribbon.ids = mvfx_ribbonOne;
        break;
    }
}

static void TestRefusals(void)
{
    mvfxEmitterDef emitter = Hosted(4);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    for (int32_t c = 0; c < 15; ++c)
    {
        mvfxEmitterDef spoiled = emitter;
        mvfxCoverDef bad = cover;
        Spoil(c, &bad, &spoiled);
        CHECK(!Open(&spoiled, 1, &bad, 1, false), "refused");
    }
    CHECK(!Open(&emitter, 1, NULL, 1, false), "no array");
    CHECK(!Open(&emitter, 1, &cover, -1, false), "a negative count");
    mvfxCoverDef many[MVFX_MAX_COVERS + 1];
    for (int32_t c = 0; c <= MVFX_MAX_COVERS; ++c)
    {
        many[c] = cover;
    }
    CHECK(!Open(&emitter, 1, many, MVFX_MAX_COVERS + 1, false), "too many");
    CHECK(Open(&emitter, 1, many, MVFX_MAX_COVERS, false), "as many as fit");
    mvfxDestroyContext(s_context);
}

int main(void)
{
    TestRefusals();
    TestTwoParticles();
    TestAgainstTheSum();
    TestGround();
    TestShared();
    TestSteadyFrame();
    TestTurnedLight();
    TestCeiling();
    TestFarAway();
    TestLife();
    return s_failures;
}
