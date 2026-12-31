// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Covers, by what a host relies on: the light left a body's particles
// against the sum over every particle nearer the light, at home and for an
// instance far away, turned, scaled and lit by a parameter; the ground's
// map of a body of two emitters; a map that stays still; particles that
// read a body's cover from anywhere and change nothing of it; a body past
// what a cell holds; and the refusals.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/output.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MOST 20000

static mvfxContext* s_context;
static mvfxInstanceId s_instance;
static TestParticle s_particles[MOST];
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
    emitter.cover.covers = 1;
    return emitter;
}

// Whether an effect of the emitters and the covers is made, and an
// instance.
static bool OpenCovers(const mvfxEmitterDef* emitters, int32_t emitterCount,
                       const mvfxCoverDef* covers, int32_t coverCount, bool planned)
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

static bool Open(const mvfxEmitterDef* emitters, int32_t emitterCount, const mvfxCoverDef* cover,
                 bool planned)
{
    return OpenCovers(emitters, emitterCount, cover, 1, planned);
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

// The light of cover c left, exp(-cover), of emitter 0's particles against
// the exact sum's: its root mean square error, and its mean's.
static void Compare(const double origin[3], int32_t c, const double to[3], double* rms,
                    double* bias)
{
    int32_t count = ReadParticlesFrom(s_context, s_instance, 0, origin, s_particles, MOST);
    CHECK(count > 0, "particles");
    CHECK(s_particles[0].cover[1] == 0.0f, "nothing of the cover they are not in");
    double squares = 0.0;
    double sum = 0.0;
    for (int32_t i = 0; i < count; ++i)
    {
        double error =
            exp(-(double)s_particles[i].cover[c]) - exp(-Exact(s_particles, count, i, to));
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

// The light left particles by two maps against the sum over every particle
// nearer each light, for three bodies: at home, and in an instance far
// from the world's origin, turned and scaled. The first light is the
// instance's parameter's, the second fixed above, its map the effect's
// third: the emitter is not in the second.
static void TestAgainstTheSum(void)
{
    static const int32_t counts[3] = {1900, 1900, 3000};
    // What 64 cells in 32 slices tell apart; dust finer than a cell has its
    // neighborhood's light, right on average.
    static const double most[3] = {0.065, 0.05, 0.12};
    static const double lights[2][3] = {{0.6, 0.48, -0.64}, {0.0, 1.0, 0.0}};
    static const double places[2][3] = {{0.0, 0.0, 0.0}, {3.0e7, -2.0e6, 5.0e7}};
    static const float turned[4] = {0.0f, 0.6f, 0.0f, 0.8f};
    // A light's length says nothing.
    static const float given[4] = {15.0f, 12.0f, -16.0f, 0.0f};
    for (int32_t body = 0; body < 3; ++body)
    {
        for (int32_t far = 0; far < 2; ++far)
        {
            mvfxEmitterDef emitter = Hosted(counts[body]);
            emitter.space = far == 0 ? mvfx_spaceWorld : mvfx_spaceLocal;
            emitter.cover.covers = 1u << 0 | 1u << 2;
            mvfxCoverDef covers[3] = {mvfxDefaultCoverDef(), mvfxDefaultCoverDef(),
                                      mvfxDefaultCoverDef()};
            covers[0].directionParameter = 0;
            CHECK(OpenCovers(&emitter, 1, covers, 3, false), "opened");
            CHECK(mvfxInstance_SetParameter(s_context, s_instance, 0, given) == mvfx_success &&
                      (far == 0 || mvfxInstance_SetTransform(s_context, s_instance, places[1],
                                                             turned, 40.0f, true) == mvfx_success),
                  "placed");
            Fill(body, counts[body]);
            Step();
            for (int32_t light = 0; light < 2; ++light)
            {
                double rms = 1.0;
                double bias = 1.0;
                Compare(places[far], 2 * light, lights[light], &rms, &bias);
                printf("body %d, %s, light %d: light off by %.4f rms, %.4f on average\n", (int)body,
                       far == 0 ? "at home" : "far away", (int)light, rms, bias);
                CHECK(rms < most[body] && bias < 0.012, "the light left is the sum's");
            }
            mvfxDestroyContext(s_context);
        }
    }
}

// The ground's map of a body of two emitters, at the world's origin and
// an Earth's radius from it under a low light: the border is empty, the
// depth over the map is what the discs hide in all, and its cells put back
// into the world by the info, each at its mean distance, have the body's
// own center.
static void TestGround(void)
{
    static const double places[2][3] = {{0.0, 0.0, 0.0}, {0.0, 0.0, 6.4e6}};
    static const float lights[2][3] = {{0.0f, 1.0f, 0.0f}, {0.0f, 0.3f, 1.0f}};
    static const float unturned[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    for (int32_t far = 0; far < 2; ++far)
    {
        mvfxEmitterDef emitters[2] = {Hosted(400), Hosted(400)};
        emitters[0].space = mvfx_spaceLocal;
        emitters[1].space = mvfx_spaceLocal;
        mvfxCoverDef cover = mvfxDefaultCoverDef();
        memcpy(cover.direction, lights[far], sizeof cover.direction);
        CHECK(Open(emitters, 2, &cover, false), "opened");
        CHECK(mvfxInstance_SetTransform(s_context, s_instance, places[far], unturned, 1.0f, true) ==
                  mvfx_success,
              "placed");
        s_draw = 3;
        double whole = 0.0;
        double center[3] = {0.0, 0.0, 0.0};
        for (int32_t i = 0; i < 400; ++i)
        {
            float size = i % 2 == 0 ? 1.0f : 0.02f;
            float alpha = i % 2 == 0 ? 0.2f : 0.9f;
            // The second emitter over the first.
            int32_t over = i % 4 < 2 ? 1 : 0;
            const double at[3] = {(double)(8.0f * Drawn()), 4.0 * over, (double)(8.0f * Drawn())};
            double radius = 0.5 * (double)size;
            double hidden = -log(1.0 - (double)alpha) * 0.5 * 3.14159265358979 * radius * radius;
            whole += hidden;
            for (int32_t k = 0; k < 3; ++k)
            {
                center[k] += hidden * at[k];
            }
            Add(over, at[0], at[1], at[2], size, alpha);
        }
        Step();
        mvfxCoverInfo info = Info();
        CHECK(info.filled && info.size == 64, "a body in it");
        const float* ground = Ground(info.size);
        double cell = sqrt((double)(info.edgeX[0] * info.edgeX[0] + info.edgeX[1] * info.edgeX[1] +
                                    info.edgeX[2] * info.edgeX[2])) /
                      info.size;
        double sum = 0.0;
        double found[3] = {0.0, 0.0, 0.0};
        bool bordered = true;
        for (int32_t i = 0; i < info.size * info.size; ++i)
        {
            int32_t x = i % info.size;
            int32_t y = i / info.size;
            double depth = (double)ground[2 * i];
            double distance = (double)ground[2 * i + 1];
            bool border = x == 0 || y == 0 || x == info.size - 1 || y == info.size - 1;
            bordered = bordered && (!border || (depth == 0.0 && distance == 0.0));
            sum += depth;
            for (int32_t k = 0; k < 3; ++k)
            {
                double place = info.corner[k] - places[far][k] +
                               (double)info.edgeX[k] * (x + 0.5) / info.size +
                               (double)info.edgeY[k] * (y + 0.5) / info.size;
                found[k] += depth * place + distance * (double)info.away[k];
            }
        }
        double off = 0.0;
        for (int32_t k = 0; k < 3; ++k)
        {
            double d = found[k] / sum - center[k] / whole;
            off += d * d;
        }
        printf("ground: %.4f of %.4f, its center %.4f of a cell off\n", sum * cell * cell, whole,
               sqrt(off) / cell);
        CHECK(bordered, "an empty border");
        CHECK(fabs(sum * cell * cell - whole) < 0.01 * whole, "the body's depth in all");
        CHECK(sqrt(off) < 0.1 * cell, "where the body is");
        mvfxDestroyContext(s_context);
    }
}

// The frame keeps still while a particle moves inside the body, and the
// body's own map with it; a cell grows at once and shrinks late.
static void TestSteadyFrame(void)
{
    mvfxEmitterDef emitters[2] = {Hosted(4), Hosted(1)};
    emitters[1].cover.opacity = 0.0f;
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(emitters, 2, &cover, false), "opened");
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
    CHECK(Open(&local, 1, &cover, false), "opened");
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

// Leaves that darken the ground under the sun and only read the sky's
// cover: the sun's cover is to the bit that of leaves that hide in both, the
// sky's that of leaves that hide in none, on the map and in every particle.
static void TestReadOnly(void)
{
    enum
    {
        CLOUD = 300,
        LEAVES = 40,
        ALL = CLOUD + LEAVES,
        RUNS = 3
    };
    static const uint32_t readOnly[RUNS] = {2u, 0u, 3u};
    static TestParticle seen[RUNS][ALL];
    mvfxCoverInfo infos[RUNS][2];
    mvfxCoverDef covers[2] = {mvfxDefaultCoverDef(), mvfxDefaultCoverDef()};
    covers[0].direction[0] = 0.6f;
    covers[0].direction[1] = 0.8f;
    for (int32_t r = 0; r < RUNS; ++r)
    {
        mvfxEmitterDef emitters[2] = {Hosted(CLOUD), Hosted(LEAVES)};
        emitters[0].cover.covers = 3;
        emitters[1].cover.covers = 3;
        emitters[1].cover.readOnly = readOnly[r];
        CHECK(OpenCovers(emitters, 2, covers, 2, false), "opened");
        Fill(0, CLOUD);
        for (int32_t i = 0; i < LEAVES; ++i)
        {
            // In the cloud, and past it on one side.
            Add(1, -2.0 + 0.3 * i, 1.5 - 0.05 * i, 0.1 * (i % 5), 1.0f, 0.6f);
        }
        Step();
        CHECK(ReadParticles(s_context, s_instance, 0, seen[r], CLOUD) == CLOUD &&
                  ReadParticles(s_context, s_instance, 1, seen[r] + CLOUD, LEAVES) == LEAVES,
              "the cloud and the leaves");
        for (int32_t c = 0; c < 2; ++c)
        {
            CHECK(mvfxInstance_GetCoverInfo(s_context, s_instance, c, &infos[r][c]) == mvfx_success,
                  "info");
        }
        mvfxDestroyContext(s_context);
    }
    for (int32_t c = 0; c < 2; ++c)
    {
        // Of the runs that hide in both and in none.
        int32_t like = c == 0 ? 1 : 2;
        bool same = memcmp(&infos[0][c], &infos[like][c], sizeof infos[0][c]) == 0;
        bool other = memcmp(&infos[0][c], &infos[3 - like][c], sizeof infos[0][c]) != 0;
        int32_t apart = 0;
        for (int32_t i = 0; i < ALL; ++i)
        {
            same = same && seen[0][i].cover[c] == seen[like][i].cover[c];
            apart += seen[0][i].cover[c] != seen[3 - like][i].cover[c] ? 1 : 0;
        }
        printf("cover %d: %d of %d particles otherwise than in the other run\n", (int)c, (int)apart,
               (int)ALL);
        CHECK(same, c == 0 ? "the sun's cover as if they hid in both" : "the sky's as if in none");
        CHECK(other && apart > ALL / 4, "and not as in the other");
    }
}

// A body with every particle in one place, far past the ceiling: finite,
// at the ceiling, and read out held.
static void TestReaders(void)
{
    // An emitter that hides nothing beside a cloud lit from above: on a
    // line down through the cloud, from above it to below it, then far
    // beside it, far above and far below. The cloud's covers and its map
    // are the same to the bit with and without them.
    enum
    {
        CLOUD = 1900,
        LINE = 200,
        FAR = 4
    };
    static const double places[FAR][3] = {
        {60.0, 0.0, 0.0}, {0.3, 1e9, -0.2}, {0.3, -1e9, -0.2}, {0.0, 0.0, -1e9}};
    static const double up[3] = {0.0, 1.0, 0.0};
    mvfxEmitterDef emitters[2] = {Hosted(CLOUD), Hosted(LINE + FAR)};
    emitters[1].cover.opacity = 0.0f;
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(emitters, 2, &cover, false), "opened");
    Fill(0, CLOUD);
    Step();
    static float alone[CLOUD];
    CHECK(ReadParticles(s_context, s_instance, 0, s_particles, MOST) == CLOUD, "the cloud");
    for (int32_t i = 0; i < CLOUD; ++i)
    {
        alone[i] = s_particles[i].cover[0];
    }
    mvfxCoverInfo before = Info();
    for (int32_t i = 0; i < LINE; ++i)
    {
        Add(1, 0.3, 6.0 - 12.0 * i / (LINE - 1), -0.2, 1.0f, 1.0f);
    }
    for (int32_t i = 0; i < FAR; ++i)
    {
        Add(1, places[i][0], places[i][1], places[i][2], 1.0f, 1.0f);
    }
    Step();
    mvfxCoverInfo after = Info();
    CHECK(ReadParticles(s_context, s_instance, 0, s_particles, MOST) == CLOUD, "the cloud again");
    bool same = memcmp(&before, &after, sizeof before) == 0;
    for (int32_t i = 0; i < CLOUD; ++i)
    {
        same = same && memcmp(&alone[i], &s_particles[i].cover[0], sizeof alone[i]) == 0;
    }
    CHECK(same, "the cloud's covers are its own");
    static TestParticle readers[LINE + FAR];
    CHECK(ReadParticles(s_context, s_instance, 1, readers, LINE + FAR) == LINE + FAR, "readers");
    float whole = readers[LINE + 2].cover[0];
    s_particles[CLOUD] = readers[LINE - 1];
    double exact = Exact(s_particles, CLOUD, CLOUD, up);
    printf("behind the cloud %.4f, by the sum %.4f\n", (double)whole, exact);
    CHECK(fabs((double)whole - exact) < 0.1 * exact, "the whole cloud's behind it");
    CHECK(readers[LINE].cover[0] == 0.0f && readers[LINE + 1].cover[0] == 0.0f &&
              readers[LINE + 3].cover[0] == 0.0f,
          "none beside it nor before it");
    float jump = 0.0f;
    for (int32_t i = 1; i < LINE; ++i)
    {
        float more = readers[i].cover[0] - readers[i - 1].cover[0];
        CHECK(more > -1e-6f, "more the deeper, but for the rounding");
        jump = fmaxf(jump, more);
    }
    CHECK(readers[0].cover[0] == 0.0f && readers[LINE - 1].cover[0] == whole && jump < 0.1f * whole,
          "from none to the whole without a jump");
    mvfxDestroyContext(s_context);

    // Bodies without a depth of their own along the light, one particle and
    // two nearly level, are as deep as a particle is wide.
    for (int32_t count = 1; count <= 2; ++count)
    {
        enum
        {
            PAST = 49
        };
        CHECK(Open(emitters, 2, &cover, false), "opened");
        for (int32_t i = 0; i < count; ++i)
        {
            Add(0, 0.0, 1e-5 * i, 0.0, 1.0f, 0.5f);
        }
        for (int32_t i = 0; i < PAST; ++i)
        {
            Add(1, 0.0, 0.6 - 1.2 * i / (PAST - 1), 0.0, 1.0f, 1.0f);
        }
        Step();
        CHECK(ReadParticles(s_context, s_instance, 1, readers, PAST) == PAST, "readers past it");
        float all = readers[PAST - 1].cover[0];
        CHECK(readers[0].cover[0] == 0.0f && fabsf(all - (float)count * logf(2.0f)) < 0.05f,
              "before a thin body and behind it");
        for (int32_t i = 1; i < PAST; ++i)
        {
            float more = readers[i].cover[0] - readers[i - 1].cover[0];
            CHECK(more > -1e-6f && more < 0.1f * all, "through a thin body without a jump");
        }
        mvfxDestroyContext(s_context);
    }

    // What hides next to nothing changes next to nothing of the way: beside
    // one particle a wide one that has nearly faded, or one that has nearly
    // shrunk away. Shares of the whole, since a wider map tells its middle
    // apart less finely.
    static const float sizes[3] = {0.0f, 6.0f, 0.002f};
    static const float alphas[3] = {0.0f, 0.001f, 0.5f};
    enum
    {
        WAY = 97
    };
    float shares[WAY];
    for (int32_t c = 0; c < 3; ++c)
    {
        CHECK(Open(emitters, 2, &cover, false), "opened");
        Add(0, 0.0, 0.0, 0.0, 1.0f, 0.5f);
        if (c > 0)
        {
            Add(0, 0.0, 0.0, 0.0, sizes[c], alphas[c]);
        }
        for (int32_t i = 0; i < WAY; ++i)
        {
            Add(1, 0.0, 4.0 - 8.0 * i / (WAY - 1), 0.0, 1.0f, 1.0f);
        }
        Step();
        CHECK(ReadParticles(s_context, s_instance, 1, readers, WAY) == WAY, "readers on the way");
        float most = 0.0f;
        for (int32_t i = 0; i < WAY; ++i)
        {
            float share = readers[i].cover[0] / readers[WAY - 1].cover[0];
            most = c > 0 ? fmaxf(most, fabsf(share - shares[i])) : 0.0f;
            shares[i] = c == 0 ? share : shares[i];
        }
        printf("beside one %g wide with an alpha of %g: %.5f of the whole apart\n",
               (double)sizes[c], (double)alphas[c], (double)most);
        CHECK(most < 0.01f, "what hides next to nothing changes next to nothing");
        mvfxDestroyContext(s_context);
    }

    // Readers alone are no body.
    CHECK(Open(emitters, 2, &cover, false), "opened");
    Add(1, 0.0, 0.0, 0.0, 1.0f, 1.0f);
    Step();
    CHECK(!Info().filled && ReadParticles(s_context, s_instance, 1, readers, 1) == 1 &&
              readers[0].cover[0] == 0.0f,
          "no body, no cover");
    mvfxDestroyContext(s_context);
}

static void TestCeiling(void)
{
    enum
    {
        COUNT = 20000
    };
    mvfxEmitterDef emitter = Hosted(COUNT);
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    CHECK(Open(&emitter, 1, &cover, false), "opened");
    for (int32_t i = 0; i < COUNT; ++i)
    {
        Add(0, 0.0, i % 2 == 0 ? 1.0 : 0.0, 0.0, 4.0f, 1.0f);
    }
    Step();
    CHECK(ReadParticles(s_context, s_instance, 0, s_particles, MOST) == COUNT, "all");
    bool held = true;
    for (int32_t i = 0; i < COUNT; ++i)
    {
        float c = s_particles[i].cover[0];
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

// Spoils a valid cover or its emitter by case c.
static void Spoil(int32_t c, mvfxCoverDef* cover, mvfxEmitterDef* emitter)
{
    switch (c)
    {
    case 0:
        cover->direction[1] = 0.0f;
        break;
    case 1:
        cover->directionParameter = 1;
        break;
    case 2:
        cover->size = 48;
        break;
    case 3:
        cover->size = 2 * MVFX_MAX_COVER_SIZE;
        break;
    case 4:
        cover->slices = MVFX_MAX_COVER_SLICES + 1;
        break;
    case 5:
        emitter->cover.covers = 2;
        break;
    case 6:
        emitter->cover.opacity = NAN;
        break;
    case 7:
        emitter->cover.readOnly = 2;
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
    for (int32_t c = 0; c < 9; ++c)
    {
        mvfxEmitterDef spoiled = emitter;
        mvfxCoverDef bad = cover;
        Spoil(c, &bad, &spoiled);
        CHECK(!Open(&spoiled, 1, &bad, false), "a def out of range refused");
    }
    static _Alignas(16) float values[2 * 64 * 64];
    const mvfxCoverRead read = {.format = mvfx_formatFloat32};
    CHECK(Open(&emitter, 1, &cover, false), "opened");
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, sizeof values - 1) ==
              mvfx_errorInvalid,
          "a buffer too small");
    mvfxDestroyContext(s_context);
    CHECK(Open(&emitter, 1, &cover, true), "opened planned");
    CHECK(mvfxInstance_ReadCover(s_context, s_instance, 0, &read, values, sizeof values) ==
              mvfx_errorUnsupported,
          "a planned instance's is its simulation's");
    mvfxDestroyContext(s_context);
}

int main(void)
{
    TestAgainstTheSum();
    TestGround();
    TestSteadyFrame();
    TestReaders();
    TestReadOnly();
    TestCeiling();
    TestRefusals();
    return s_failures;
}
