// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Host spawns and prewarm: queued particles born first at the next step's
// start with their given values and drawn ones, in world and local space,
// the queue's limit, a full emitter, a stopped instance, restart, the
// refusals; prewarm spread over calls reaching the particles of the same
// steps taken at once, and its refusals; a stop at a moment, exact
// whatever the steps' lengths, its clear, the clock, and their refusals.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/instance.h"

#include <math.h>
#include <string.h>

typedef struct Scene
{
    mvfxContext* context;
    mvfxInstanceId instance;
} Scene;

static Scene NewScene(const mvfxEmitterDef* emitter)
{
    Scene scene = {0};
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &scene.context) == mvfx_success, "context");
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = emitter;
    effectDef.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(scene.context, &effectDef, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.seed = 5;
    CHECK(mvfxCreateInstance(scene.context, &instanceDef, &scene.instance) == mvfx_success,
          "instance");
    return scene;
}

// The emitter's particles, as the output writes them.
static TestParticle s_particles[16];

static int32_t Read(const Scene* scene)
{
    return ReadParticles(scene->context, scene->instance, 0, s_particles, 16);
}

static mvfxEmitterStats Stats(const Scene* scene)
{
    mvfxEmitterStats stats = {0};
    CHECK(mvfxInstance_GetEmitterStats(scene->context, scene->instance, 0, &stats) == mvfx_success,
          "stats");
    return stats;
}

static void TestWorldSpawns(void)
{
    // An instance at (10, 0, 0), turned a quarter about Z; the emitter's
    // own births go along X at 2 in its space, so along Y in the world.
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.hostSpawnCapacity = 8;
    emitter.velocity = (mvfxVelocity){.mode = mvfx_directionFixed,
                                      .direction = {1, 0, 0},
                                      .speed = mvfxMakeRangeSource(2.0f, 2.0f)};
    emitter.color =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {0, 0, 0, 1}, .max = {0, 0, 0, 1}};
    emitter.lifetime = mvfxMakeRangeSource(5.0f, 5.0f);
    Scene scene = NewScene(&emitter);
    const double origin[3] = {10.0, 0.0, 0.0};
    const float quarter[4] = {0.0f, 0.0f, 0.70710678f, 0.70710678f};
    CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, origin, quarter, 1.0f, true) ==
              mvfx_success,
          "placed");
    static const double places[6] = {100.0, 5.0, 0.0, -3.0, 2.0, 1.0};
    static const float velocities[6] = {0, 0, 9, 0, 0, 9};
    static const float colors[8] = {1, 0, 0, 1, 0, 1, 0, 1};
    mvfxSpawnRequest given = {
        .count = 2, .positions = places, .velocities = velocities, .colors = colors};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &given) == mvfx_success, "queued");
    mvfxSpawnRequest drawn = {.count = 1, .positions = places};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &drawn) == mvfx_success, "queued");
    CHECK(mvfxContext_StepTicks(scene.context, MVFX_TICKS_PER_SECOND / 16) == mvfx_success, "step");
    CHECK(Read(&scene) == 7, "three of the host's and four of the rate's");
    const TestParticle* q = s_particles;
    // Born at the step's start, the host's are a sixteenth of a second into
    // their five; the rate's, born later, are younger.
    float age = 1.0f / 16.0f / 5.0f;
    bool first = q[0].serial == 0 && q[1].serial == 1 && q[2].serial == 2 &&
                 fabsf(q[0].age - age) <= 1e-6f && fabsf(q[2].age - age) <= 1e-6f &&
                 q[3].age < age - 1e-6f;
    CHECK(first, "the host's first, at the step's start");
    bool placed = true;
    for (int32_t i = 0; i < 3; ++i)
    {
        const double* p = &places[3 * (i < 2 ? i : 0)];
        // Born at the step's start, they flew the whole step since.
        double h = 1.0 / 16.0;
        double x = (double)q[i].position[0] - (double)q[i].velocity[0] * h;
        double y = (double)q[i].position[1] - (double)q[i].velocity[1] * h;
        placed = placed && fabs(x - p[0]) <= 1e-4 && fabs(y - p[1]) <= 1e-4;
    }
    CHECK(placed, "where the host put them");
    CHECK(q[0].velocity[2] == 9.0f && q[0].color[0] == 1.0f && q[1].color[1] == 1.0f,
          "given values kept");
    CHECK(fabsf(q[2].velocity[0]) <= 1e-5f && fabsf(q[2].velocity[1] - 2.0f) <= 1e-5f &&
              q[2].color[0] == 0.0f,
          "drawn values turned with the instance");
    static const double eight[24] = {0};
    mvfxSpawnRequest full = {.count = 8, .positions = eight};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &full) == mvfx_success,
          "the queue emptied: it takes its whole room again");
    mvfxDestroyContext(scene.context);
}

static void TestDrawnFromCenterAndLocal(void)
{
    // From the center: a host particle sets off away from the instance's
    // origin. In local space, places are the instance's.
    for (int32_t space = 0; space < 2; ++space)
    {
        mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
        emitter.rate = 0.0f;
        emitter.space = (mvfxSimulationSpace)space;
        emitter.hostSpawnCapacity = 4;
        emitter.velocity = (mvfxVelocity){.mode = mvfx_directionFromCenter,
                                          .speed = mvfxMakeRangeSource(1.0f, 1.0f)};
        Scene scene = NewScene(&emitter);
        const double origin[3] = {space == 0 ? 50.0 : 0.0, 0.0, 0.0};
        CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, origin,
                                        (const float[4]){0, 0, 0, 1}, 1.0f, true) == mvfx_success,
              "placed");
        const double place[3] = {origin[0], 3.0, 0.0};
        mvfxSpawnRequest request = {.count = 1, .positions = place};
        CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &request) == mvfx_success,
              "queued");
        CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
        CHECK(Read(&scene) == 1 && fabsf(s_particles[0].velocity[1] - 1.0f) <= 1e-6f &&
                  fabsf(s_particles[0].position[1] - 3.0f) <= 1e-6f,
              "away from the instance, where it was put");
        mvfxDestroyContext(scene.context);
    }
}

// Keeps the anchor a step's host modules see.
static void SeeAnchor(const mvfxModuleCall* call, void* user)
{
    double* anchor = user;
    for (int32_t k = 0; k < 3; ++k)
    {
        anchor[k] = call->anchor[k];
    }
}

static void TestEdges(void)
{
    // A rebased anchor, a moving instance's inherited velocity, a drawn
    // velocity at the instance's very center, given sizes.
    static double anchor[3];
    const mvfxHostModule seeing = {
        .stage = mvfx_stageAfterMotion, .function = SeeAnchor, .user = anchor};
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.hostModules = &seeing;
    emitter.hostModuleCount = 1;
    emitter.rate = 0.0f;
    emitter.hostSpawnCapacity = 4;
    emitter.inheritVelocity = 1.0f;
    emitter.lifetime = mvfxMakeRangeSource(5.0f, 5.0f);
    emitter.size =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1, 0}, .max = {1, 1, 1, 0}};
    emitter.velocity =
        (mvfxVelocity){.mode = mvfx_directionFromCenter, .speed = mvfxMakeRangeSource(1.0f, 1.0f)};
    Scene scene = NewScene(&emitter);
    const float unturned[4] = {0, 0, 0, 1};
    const double far[3] = {2000.0, 0.0, 0.0};
    CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, far, unturned, 1.0f, true) ==
              mvfx_success,
          "teleported");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    const double next[3] = {2004.0, 0.0, 0.0};
    CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, next, unturned, 1.0f, false) ==
              mvfx_success,
          "moving");
    // At the instance's place at the step's start, its center.
    static const double places[3] = {2000.0, 0.0, 0.0};
    static const float sizes[3] = {4.0f, 5.0f, 6.0f};
    mvfxSpawnRequest request = {.count = 1, .positions = places, .sizes = sizes};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &request) == mvfx_success, "queued");
    CHECK(mvfxContext_StepTicks(scene.context, MVFX_TICKS_PER_SECOND / 2) == mvfx_success, "step");
    // Rebased at the teleport, 4 units being short of the rebase distance.
    CHECK(anchor[0] == 2000.0, "rebased");
    CHECK(ReadParticlesFrom(scene.context, scene.instance, 0, places, s_particles, 16) == 1,
          "born");
    const TestParticle* q = s_particles;
    CHECK(fabsf(q[0].position[0] - 0.5f * q[0].velocity[0]) <= 1e-5f,
          "born where it was put, then half a second's flight");
    float vx = q[0].velocity[0] - 8.0f;
    float vy = q[0].velocity[1];
    float vz = q[0].velocity[2];
    CHECK(fabsf(sqrtf(vx * vx + vy * vy + vz * vz) - 1.0f) <= 1e-5f,
          "any way at speed 1 from the center, plus the instance's 8 along X");
    CHECK(q[0].size[0] == 4.0f && q[0].size[2] == 6.0f, "given sizes kept");
    mvfxDestroyContext(scene.context);

    // Along the shape's normal at the center: any way, at speed 1.
    emitter.velocity =
        (mvfxVelocity){.mode = mvfx_directionShapeNormal, .speed = mvfxMakeRangeSource(1.0f, 1.0f)};
    emitter.inheritVelocity = 0.0f;
    scene = NewScene(&emitter);
    static const double center[3] = {0.0, 0.0, 0.0};
    mvfxSpawnRequest atCenter = {.count = 1, .positions = center};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &atCenter) == mvfx_success,
          "queued");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    CHECK(Read(&scene) == 1, "born");
    vx = q[0].velocity[0];
    vy = q[0].velocity[1];
    vz = q[0].velocity[2];
    CHECK(fabsf(sqrtf(vx * vx + vy * vy + vz * vz) - 1.0f) <= 1e-5f,
          "a normal any way at the center");
    mvfxDestroyContext(scene.context);

    // A host particle whose life ends within the step is owed, not kept.
    emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.hostSpawnCapacity = 1;
    emitter.lifetime = mvfxMakeRangeSource(0.1f, 0.1f);
    scene = NewScene(&emitter);
    mvfxSpawnRequest one = {.count = 1, .positions = places};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_success, "queued");
    CHECK(mvfxContext_StepTicks(scene.context, MVFX_TICKS_PER_SECOND / 2) == mvfx_success, "step");
    mvfxEmitterStats stats = Stats(&scene);
    CHECK(stats.live == 0 && stats.owed == 1 && stats.birthsDropped == 0,
          "lived and ended in the step");
    mvfxDestroyContext(scene.context);
}

static void TestQueueAndRoom(void)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.capacity = 2;
    emitter.hostSpawnCapacity = 2;
    emitter.color = (mvfxVectorSource){.kind = mvfx_sourceRange};
    Scene scene = NewScene(&emitter);
    static const double places[9] = {0};
    mvfxSpawnRequest one = {.count = 1, .positions = places};
    mvfxSpawnRequest two = {.count = 2, .positions = places};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_success, "one");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &two) == mvfx_errorCapacity,
          "past the queue's room");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_success &&
              mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_errorCapacity,
          "none of a refused request queued: room for one more");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &two) == mvfx_success, "two");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    mvfxEmitterStats stats = Stats(&scene);
    CHECK(stats.live == 2 && stats.owed == 4 && stats.birthsDropped == 2, "a full emitter refuses");

    // Stopped, the host's still come; a restart empties the queue.
    CHECK(mvfxInstance_Stop(scene.context, scene.instance, mvfx_stopAndClear) == mvfx_success,
          "stopped");
    CHECK(mvfxInstance_IsFinished(scene.context, scene.instance), "finished");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_success, "queued");
    CHECK(!mvfxInstance_IsFinished(scene.context, scene.instance), "not with a queue");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    CHECK(Stats(&scene).live == 1, "born while stopped");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &one) == mvfx_success, "queued");
    CHECK(mvfxInstance_Restart(scene.context, scene.instance) == mvfx_success, "restart");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &two) == mvfx_success,
          "a restart empties the queue");

    // Refusals.
    uint64_t misuse = mvfxContext_GetMisuse(scene.context);
    static const double far[3] = {0x1p53, 0, 0};
    static const float nan[3] = {0, (float)NAN, 0};
    static const float sizes[3] = {1, 1, 1};
    mvfxSpawnRequest bad[6] = {
        {.count = 0, .positions = places},
        {.count = 1, .velocities = sizes},
        {.count = 1, .positions = far},
        {.count = 1, .positions = places, .velocities = nan},
        {.count = 1, .positions = places, .sizes = sizes},
        {.count = 1, .positions = places, .colors = nan},
    };
    for (int32_t i = 0; i < 6; ++i)
    {
        CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &bad[i]) == mvfx_errorInvalid,
              "refused");
    }
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 1, &one) == mvfx_errorInvalid,
          "no emitter 1");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, NULL) == mvfx_errorInvalid,
          "no request");
    CHECK(mvfxContext_GetMisuse(scene.context) == misuse + 8, "each counted");
    mvfxInstanceId stale = scene.instance;
    stale.generation += 1;
    CHECK(mvfxInstance_Spawn(scene.context, stale, 0, &one) == mvfx_errorStale, "stale");
    CHECK(mvfxInstance_Spawn(NULL, scene.instance, 0, &one) == mvfx_errorInvalid, "no context");
    mvfxDestroyContext(scene.context);

    // A queue past the capacity is refused when the effect is made.
    emitter.hostSpawnCapacity = 3;
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(context, &effectDef, &effect, NULL) == mvfx_errorInvalid,
          "a queue past the capacity");
    mvfxDestroyContext(context);
}

// Whether two instances of one effect hold the same particles, record for
// record, and the same counts.
static bool SameParticles(const Scene* a, const Scene* b)
{
    static TestParticle first[64];
    static TestParticle second[64];
    int32_t count = ReadParticles(a->context, a->instance, 0, first, 64);
    mvfxEmitterStats statsA = Stats(a);
    mvfxEmitterStats statsB = Stats(b);
    return count > 0 && count <= 64 &&
           ReadParticles(b->context, b->instance, 0, second, 64) == count &&
           memcmp(first, second, (size_t)count * sizeof first[0]) == 0 &&
           statsA.owed == statsB.owed && statsA.birthsDropped == statsB.birthsDropped &&
           statsA.killCount == statsB.killCount;
}

static void TestPrewarm(void)
{
    // Three seconds in quarter-second steps, five a call, against the same
    // twelve steps taken at once.
    mvfxBurst burst = {.time = 0.1f,
                       .minCount = 3,
                       .maxCount = 9,
                       .cycles = 0,
                       .interval = 0.3f,
                       .probability = 0.8f};
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = 60;
    emitter.bursts = &burst;
    emitter.burstCount = 1;
    emitter.lifetime = mvfxMakeRangeSource(0.3f, 1.4f);
    Scene warmed = NewScene(&emitter);
    Scene stepped = NewScene(&emitter);
    double left = 3.0;
    int32_t calls = 0;
    while (left > 0.0 && calls < 10)
    {
        CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, left, 0.25, 5, &left) ==
                  mvfx_success,
              "prewarm");
        ++calls;
    }
    CHECK(calls == 3 && left == 0.0, "three calls of five, five and two steps");
    for (int32_t i = 0; i < 12; ++i)
    {
        CHECK(mvfxContext_StepTicks(stepped.context, MVFX_TICKS_PER_SECOND / 4) == mvfx_success,
              "step");
    }
    CHECK(SameParticles(&warmed, &stepped), "the same particles as the steps taken at once");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, 0.1, 0.25, 1, NULL) == mvfx_success,
          "a short span, no out-parameter");
    // A tenth of a second rounds to 104,858 ticks.
    CHECK(mvfxContext_StepTicks(stepped.context, 104858) == mvfx_success, "step");
    CHECK(SameParticles(&warmed, &stepped), "the last step shorter, a tenth of a second");
    // Nothing a prewarm leaves behind shows only later: the steps after
    // keep them the same, through the bursts and deaths to come.
    bool after = true;
    for (int32_t i = 0; i < 8; ++i)
    {
        CHECK(mvfxContext_StepTicks(warmed.context, MVFX_TICKS_PER_SECOND / 4) == mvfx_success &&
                  mvfxContext_StepTicks(stepped.context, MVFX_TICKS_PER_SECOND / 4) == mvfx_success,
              "steps after");
        after = after && SameParticles(&warmed, &stepped);
    }
    CHECK(after, "the same in the steps after");

    uint64_t misuse = mvfxContext_GetMisuse(warmed.context);
    double out = 7.0;
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, -1.0, 0.25, 1, &out) ==
                  mvfx_errorInvalid &&
              out == 0.0,
          "a negative span, zeroed");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, 1.0, 0.0, 1, NULL) ==
              mvfx_errorInvalid,
          "a step of 0");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, 1.0, 2.0, 1, NULL) ==
              mvfx_errorLimit,
          "a step past a second");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, 1.0, 1e-9, 1, NULL) ==
              mvfx_errorInvalid,
          "a step under a tick");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, 1.0, 0.25, 0, NULL) ==
              mvfx_errorInvalid,
          "no steps");
    CHECK(mvfxInstance_Prewarm(warmed.context, warmed.instance, (double)NAN, 0.25, 1, NULL) ==
              mvfx_errorInvalid,
          "a NaN span");
    CHECK(mvfxContext_GetMisuse(warmed.context) == misuse + 6, "each counted");
    mvfxInstanceId stale = warmed.instance;
    stale.generation += 1;
    CHECK(mvfxInstance_Prewarm(warmed.context, stale, 1.0, 0.25, 1, NULL) == mvfx_errorStale,
          "stale");
    CHECK(mvfxInstance_Prewarm(NULL, warmed.instance, 1.0, 0.25, 1, NULL) == mvfx_errorInvalid,
          "no context");
    // The span left is 0 after any failure.
    double remaining = 5.0;
    bool zeroed = mvfxInstance_Prewarm(warmed.context, warmed.instance, 1.0, 0.0, 1, &remaining) ==
                      mvfx_errorInvalid &&
                  remaining == 0.0;
    remaining = 5.0;
    zeroed =
        zeroed &&
        mvfxInstance_Prewarm(warmed.context, stale, 1.0, 0.25, 1, &remaining) == mvfx_errorStale &&
        remaining == 0.0;
    remaining = 5.0;
    zeroed = zeroed &&
             mvfxInstance_Prewarm(NULL, warmed.instance, 1.0, 0.25, 1, &remaining) ==
                 mvfx_errorInvalid &&
             remaining == 0.0;
    CHECK(zeroed, "the span left 0 on failure");
    mvfxDestroyContext(warmed.context);
    mvfxDestroyContext(stepped.context);
}

// A second's ticks in steps of the given length, the last the rest.
static void StepSecond(const Scene* scene, int64_t step)
{
    for (int64_t done = 0; done < MVFX_TICKS_PER_SECOND; done += step)
    {
        int64_t left = MVFX_TICKS_PER_SECOND - done;
        CHECK(mvfxContext_StepTicks(scene->context, left < step ? left : step) == mvfx_success,
              "step");
    }
}

static void TestStopAt(void)
{
    // A rate of 30 a second, lives of 0.6 to 1.6 seconds, stopped at tick
    // 530,000: inside a step of sixteenths and of tenths alike.
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = 60;
    emitter.rate = 30.0f;
    emitter.lifetime = mvfxMakeRangeSource(0.6f, 1.6f);
    const int64_t at = 530000;
    Scene sixteenths = NewScene(&emitter);
    Scene tenths = NewScene(&emitter);
    Scene exact = NewScene(&emitter);
    CHECK(mvfxInstance_StopAt(sixteenths.context, sixteenths.instance, mvfx_stopEmitting, at) ==
                  mvfx_success &&
              mvfxInstance_StopAt(tenths.context, tenths.instance, mvfx_stopEmitting, at) ==
                  mvfx_success,
          "stopped ahead");
    StepSecond(&sixteenths, MVFX_TICKS_PER_SECOND / 16);
    StepSecond(&tenths, 104858);
    // The same stop placed by hand: a step to the moment, a stop there.
    CHECK(mvfxContext_StepTicks(exact.context, at) == mvfx_success &&
              mvfxInstance_Stop(exact.context, exact.instance, mvfx_stopEmitting) == mvfx_success &&
              mvfxContext_StepTicks(exact.context, MVFX_TICKS_PER_SECOND - at) == mvfx_success,
          "stepped to the moment and stopped");
    CHECK(SameParticles(&sixteenths, &exact) && SameParticles(&tenths, &exact),
          "the same particles whatever the steps' lengths");
    int64_t clock = -1;
    CHECK(mvfxInstance_GetClock(tenths.context, tenths.instance, &clock) == mvfx_success &&
              clock == MVFX_TICKS_PER_SECOND,
          "the clock a second");

    // A later stop lifts no earlier one; a moment passed stops it at once.
    Scene later = NewScene(&emitter);
    CHECK(mvfxInstance_StopAt(later.context, later.instance, mvfx_stopEmitting, at) ==
                  mvfx_success &&
              mvfxInstance_StopAt(later.context, later.instance, mvfx_stopEmitting, 2 * at) ==
                  mvfx_success,
          "a later stop");
    StepSecond(&later, MVFX_TICKS_PER_SECOND / 8);
    CHECK(SameParticles(&later, &exact), "the earlier one holds");
    Scene passed = NewScene(&emitter);
    Scene now = NewScene(&emitter);
    CHECK(mvfxContext_StepTicks(passed.context, at) == mvfx_success &&
              mvfxContext_StepTicks(now.context, at) == mvfx_success &&
              mvfxInstance_StopAt(passed.context, passed.instance, mvfx_stopEmitting, INT64_MIN) ==
                  mvfx_success &&
              mvfxInstance_Stop(now.context, now.instance, mvfx_stopEmitting) == mvfx_success &&
              mvfxContext_StepTicks(passed.context, MVFX_TICKS_PER_SECOND - at) == mvfx_success &&
              mvfxContext_StepTicks(now.context, MVFX_TICKS_PER_SECOND - at) == mvfx_success,
          "a moment passed");
    CHECK(SameParticles(&passed, &now) && SameParticles(&passed, &exact), "stopped at once");

    // A clear goes at the end of the step that reaches it, the stop's
    // births exact; prewarm steps clear as the context's do.
    Scene cleared = NewScene(&emitter);
    CHECK(mvfxInstance_StopAt(cleared.context, cleared.instance, mvfx_stopAndClear, at) ==
              mvfx_success,
          "a clear ahead");
    CHECK(mvfxContext_StepTicks(cleared.context, 500000) == mvfx_success && Read(&cleared) > 0,
          "alive before the moment");
    CHECK(mvfxContext_StepTicks(cleared.context, 50000) == mvfx_success && Read(&cleared) == 0 &&
              mvfxInstance_IsFinished(cleared.context, cleared.instance),
          "cleared at the end of the step past it, and finished");
    Scene warmed = NewScene(&emitter);
    double left = -1.0;
    CHECK(mvfxInstance_StopAt(warmed.context, warmed.instance, mvfx_stopAndClear, at) ==
                  mvfx_success &&
              mvfxInstance_Prewarm(warmed.context, warmed.instance, 0.75, 0.25, 4, &left) ==
                  mvfx_success &&
              left == 0.0 && Read(&warmed) == 0,
          "cleared by a prewarm step");
    // A restart lifts a stop and its clear.
    CHECK(mvfxInstance_Restart(warmed.context, warmed.instance) == mvfx_success &&
              mvfxInstance_GetClock(warmed.context, warmed.instance, &clock) == mvfx_success &&
              clock == 0,
          "restarted, its clock 0");
    // A clear still due would take them at the moment.
    CHECK(mvfxContext_StepTicks(warmed.context, at) == mvfx_success && Read(&warmed) > 0,
          "the stop and its clear lifted");

    // The clock counts the ticks a throttle holds.
    CHECK(mvfxInstance_SetOffscreen(later.context, later.instance, mvfx_offscreenThrottle, 4) ==
                  mvfx_success &&
              mvfxInstance_SetVisible(later.context, later.instance, false) == mvfx_success,
          "throttled");
    bool counted = true;
    for (int64_t s = 1; s <= 6; ++s)
    {
        CHECK(mvfxContext_StepTicks(later.context, 1000) == mvfx_success, "a throttled step");
        counted = counted &&
                  mvfxInstance_GetClock(later.context, later.instance, &clock) == mvfx_success &&
                  clock == MVFX_TICKS_PER_SECOND + 1000 * s;
    }
    CHECK(counted, "held ticks counted");

    // A moment among the ticks a throttle holds is placed exactly: births
    // go on to it and a clear waits for the step that takes them, where a
    // stop then stops it where its last step ended. Seed 5 under a throttle
    // of 4 holds two steps before the third is due.
    const int64_t sixteenth = MVFX_TICKS_PER_SECOND / 16;
    const int64_t among = 5 * sixteenth + 5000;
    Scene held = NewScene(&emitter);
    Scene heldStop = NewScene(&emitter);
    Scene heldClear = NewScene(&emitter);
    Scene* throttled[] = {&held, &heldStop, &heldClear};
    for (int32_t s = 0; s < 3; ++s)
    {
        const Scene* scene = throttled[s];
        CHECK(mvfxContext_StepTicks(scene->context, 4 * sixteenth) == mvfx_success &&
                  mvfxInstance_SetOffscreen(scene->context, scene->instance, mvfx_offscreenThrottle,
                                            4) == mvfx_success &&
                  mvfxInstance_SetVisible(scene->context, scene->instance, false) == mvfx_success &&
                  mvfxContext_StepTicks(scene->context, sixteenth) == mvfx_success &&
                  mvfxContext_StepTicks(scene->context, sixteenth) == mvfx_success &&
                  mvfxInstance_GetClock(scene->context, scene->instance, &clock) == mvfx_success &&
                  clock == 6 * sixteenth,
              "throttled, two steps held");
    }
    CHECK(mvfxInstance_StopAt(heldClear.context, heldClear.instance, mvfx_stopAndClear, among) ==
                  mvfx_success &&
              Read(&heldClear) > 0,
          "a clear among the held ticks waits");
    CHECK(mvfxInstance_SetVisible(heldClear.context, heldClear.instance, true) == mvfx_success &&
              mvfxContext_StepTicks(heldClear.context, sixteenth) == mvfx_success &&
              Read(&heldClear) == 0,
          "cleared by the step that takes them");
    CHECK(mvfxInstance_StopAt(held.context, held.instance, mvfx_stopEmitting, among) ==
                  mvfx_success &&
              mvfxInstance_Stop(heldStop.context, heldStop.instance, mvfx_stopEmitting) ==
                  mvfx_success,
          "stopped among the held ticks");
    for (int32_t s = 0; s < 2; ++s)
    {
        const Scene* scene = s == 0 ? &held : &heldStop;
        for (int32_t k = 6; k < 15; ++k)
        {
            CHECK(mvfxContext_StepTicks(scene->context, sixteenth) == mvfx_success,
                  "a throttled step");
        }
        CHECK(mvfxInstance_SetVisible(scene->context, scene->instance, true) == mvfx_success &&
                  mvfxContext_StepTicks(scene->context, sixteenth) == mvfx_success,
              "the held ticks taken");
    }
    Scene heldExact = NewScene(&emitter);
    CHECK(mvfxContext_StepTicks(heldExact.context, among) == mvfx_success &&
              mvfxInstance_Stop(heldExact.context, heldExact.instance, mvfx_stopEmitting) ==
                  mvfx_success &&
              mvfxContext_StepTicks(heldExact.context, MVFX_TICKS_PER_SECOND - among) ==
                  mvfx_success,
          "stepped to the moment and stopped");
    CHECK(SameParticles(&held, &heldExact), "births go on to the moment");
    CHECK(!SameParticles(&heldStop, &heldExact), "a stop ends them where the last step ended");

    // Refusals.
    uint64_t misuse = mvfxContext_GetMisuse(later.context);
    mvfxInstanceId stale = later.instance;
    stale.generation += 1;
    clock = 7;
    CHECK(mvfxInstance_StopAt(later.context, later.instance, 2, at) == mvfx_errorInvalid &&
              mvfxInstance_StopAt(later.context, later.instance, -1, at) == mvfx_errorInvalid &&
              mvfxInstance_GetClock(later.context, later.instance, NULL) == mvfx_errorInvalid,
          "an unknown mode, no out-parameter");
    CHECK(mvfxContext_GetMisuse(later.context) == misuse + 3, "each counted");
    CHECK(mvfxInstance_StopAt(later.context, stale, mvfx_stopEmitting, at) == mvfx_errorStale &&
              mvfxInstance_GetClock(later.context, stale, &clock) == mvfx_errorStale && clock == 0,
          "stale, the clock zeroed");
    clock = 7;
    CHECK(mvfxInstance_StopAt(NULL, later.instance, mvfx_stopEmitting, at) == mvfx_errorInvalid &&
              mvfxInstance_GetClock(NULL, later.instance, &clock) == mvfx_errorInvalid &&
              clock == 0,
          "no context");
    CHECK(mvfxContext_GetMisuse(later.context) == misuse + 3, "a stale id is no misuse");
    Scene* scenes[] = {&sixteenths, &tenths, &exact, &later,    &passed,    &now,
                       &cleared,    &warmed, &held,  &heldStop, &heldClear, &heldExact};
    for (int32_t s = 0; s < 12; ++s)
    {
        mvfxDestroyContext(scenes[s]->context);
    }
}

int main(void)
{
    TestWorldSpawns();
    TestDrawnFromCenterAndLocal();
    TestEdges();
    TestQueueAndRoom();
    TestPrewarm();
    TestStopAt();
    return s_failures == 0 ? 0 : 1;
}
