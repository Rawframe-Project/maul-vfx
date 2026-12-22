// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a program drives an emitter's births with while it plays: a
// parameter that scales its rates, against an integer count of what each
// span owes, under random splits of time, delays, loops and a rate curve;
// a speed read from each kind of source; and births the program asks for
// that draw their own places, beside the same particles from a burst.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/instance.h"
#include "maul-vfx/plan.h"

#include <math.h>
#include <string.h>

typedef struct Scene
{
    mvfxContext* context;
    mvfxInstanceId instance;
} Scene;

static mvfxResult Effect(mvfxContext* context, const mvfxEmitterDef* emitter, float parameter,
                         mvfxEffectId* effect)
{
    const float parameters[8] = {0.0f, 0.0f, 0.0f, 0.0f, parameter, 0.0f, 0.0f, 0.0f};
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = emitter;
    def.emitterCount = 1;
    def.parameters = parameters;
    def.parameterCount = 2;
    return mvfxCreateEffect(context, &def, effect, NULL);
}

// An emitter's instance, the second parameter's x starting at a value.
static Scene NewScene(const mvfxEmitterDef* emitter, float parameter, bool planned)
{
    Scene scene = {0};
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &scene.context) == mvfx_success, "context");
    mvfxEffectId effect = {0};
    CHECK(Effect(scene.context, emitter, parameter, &effect) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.seed = 91;
    instanceDef.planned = planned;
    CHECK(mvfxCreateInstance(scene.context, &instanceDef, &scene.instance) == mvfx_success,
          "instance");
    return scene;
}

static void Set(const Scene* scene, float x)
{
    const float value[4] = {x, 0.0f, 0.0f, 0.0f};
    CHECK(mvfxInstance_SetParameter(scene->context, scene->instance, 1, value) == mvfx_success,
          "parameter set");
}

static uint64_t Owed(const Scene* scene)
{
    mvfxEmitterStats stats = {0};
    CHECK(mvfxInstance_GetEmitterStats(scene->context, scene->instance, 0, &stats) == mvfx_success,
          "stats read");
    return stats.owed;
}

// Whether two arrays of a size hold the same bytes.
static bool SameBytes(const void* a, const void* b, size_t size)
{
    return memcmp(a, b, size) == 0;
}

static uint32_t s_random = 77;

static int64_t RandomTicks(int64_t most)
{
    s_random = s_random * 1664525u + 1013904223u;
    return 1 + (int64_t)((s_random >> 8u) % (uint32_t)most);
}

#define SECOND MVFX_TICKS_PER_SECOND

// Steps to a clock in steps of random lengths, or of one.
static void StepBy(const Scene* scene, int64_t* clock, int64_t to, bool random)
{
    while (*clock < to)
    {
        int64_t left = to - *clock;
        int64_t ticks = random ? RandomTicks(SECOND / 5) : left;
        ticks = ticks < left ? ticks : left;
        CHECK(mvfxContext_StepTicks(scene->context, ticks) == mvfx_success, "step");
        *clock += ticks;
    }
}

// The parameter over a run, a value each quarter second: idle, stopped
// twice, below 0, and raised.
#define SPANS 16
static const float s_drive[SPANS] = {1.0f, 0.0f, 0.0f,  2.0f, 0.5f, 0.5f,  -3.0f, 4.0f,
                                     4.0f, 0.0f, 0.25f, 1.0f, 8.0f, 0.75f, 0.0f,  1.5f};

static float At(int32_t k)
{
    return s_drive[k] > 0.0f ? s_drive[k] : 0.0f;
}

// What each span of a run owes, its emitter spawning from its delay to an
// end: the rate times the span's value over the seconds of it the emitter
// spawns, each term exact in binary64.
static double SpanOwes(int32_t k, double delay, double end)
{
    double from = fmax(0.25 * (double)k, delay);
    double to = fmin(0.25 * (double)(k + 1), end);
    return to > from ? (to - from) * 37.0 * (double)At(k) : 0.0;
}

// Runs an emitter of 37 births a second through every span at random
// splits: its births owed at each span's end the spans' sum floored, and
// spawning, a rate of 0 or not, until its loops end.
static void FollowSpans(const mvfxEmitterDef* emitter)
{
    double delay = (double)emitter->startDelay;
    double end = emitter->loops > 0 && emitter->duration > 0.0f
                     ? delay + (double)emitter->loops * (double)emitter->duration
                     : 1e9;
    Scene scene = NewScene(emitter, s_drive[0], false);
    double owed = 0.0;
    int64_t clock = 0;
    bool agreed = true;
    bool ahead = true;
    for (int32_t k = 0; k < SPANS; ++k)
    {
        Set(&scene, s_drive[k]);
        StepBy(&scene, &clock, (k + 1) * (SECOND / 4), true);
        owed += SpanOwes(k, delay, end);
        agreed = agreed && Owed(&scene) == (uint64_t)floor(owed);
        // Its last lives take up to 0.2 seconds more.
        bool finished = mvfxInstance_IsFinished(scene.context, scene.instance);
        double now = 0.25 * (double)(k + 1);
        ahead = ahead && (now >= end || !finished) && (now < end + 0.25 || finished);
    }
    CHECK(agreed, "births owed follow the parameter");
    CHECK(ahead, "spawning until its loops end, a rate of 0 or not");
    mvfxDestroyContext(scene.context);
}

static void TestRateFollowsItsParameter(void)
{
    // With and without a delay, without a duration and over loops of three
    // lengths, which end after two or never.
    static const float durations[4] = {0.0f, 0.75f, 0.125f, 1.5f};
    for (int32_t c = 0; c < 16; ++c)
    {
        mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
        emitter.capacity = 512;
        emitter.rate = 37.0f;
        emitter.rateParameter = 1;
        emitter.startDelay = (c & 4) != 0 ? 0.375f : 0.0f;
        emitter.duration = durations[c & 3];
        emitter.loops = (c & 8) != 0 ? 2 : 0;
        emitter.lifetime = mvfxMakeRangeSource(0.1f, 0.2f);
        FollowSpans(&emitter);
    }
}

// A run's particles at its end, the parameter changing each quarter second.
static int32_t Driven(const mvfxEmitterDef* emitter, bool random, TestParticle* out, int32_t most)
{
    Scene scene = NewScene(emitter, s_drive[0], false);
    int64_t clock = 0;
    for (int32_t k = 0; k < SPANS; ++k)
    {
        Set(&scene, s_drive[k]);
        StepBy(&scene, &clock, (k + 1) * (SECOND / 4), random);
    }
    int32_t count = ReadParticles(scene.context, scene.instance, 0, out, most);
    mvfxDestroyContext(scene.context);
    return count;
}

#define MOST 1024

static void TestStepsSplitNoResult(void)
{
    // The same changes at the same moments: the same particles with one
    // step between two changes and with many, at a constant rate and along
    // a curve (a held velocity, so that no step's rounding shows).
    static const mvfxCurveKey keys[3] = {
        {.time = 0.0f, .value = 0.0f, .interpolation = mvfx_interpolationLinear},
        {.time = 0.4f, .value = 2.0f, .interpolation = mvfx_interpolationLinear},
        {.time = 1.0f, .value = 0.5f, .interpolation = mvfx_interpolationLinear}};
    static TestParticle one[MOST];
    static TestParticle many[MOST];
    for (int32_t c = 0; c < 2; ++c)
    {
        mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
        emitter.capacity = MOST;
        emitter.rate = 41.7f;
        emitter.rateParameter = 1;
        emitter.lifetime = mvfxMakeRangeSource(100.0f, 200.0f);
        emitter.shape.kind = mvfx_shapeSphere;
        emitter.shape.radius = 2.0f;
        emitter.duration = c == 1 ? 0.7f : 0.0f;
        emitter.rateCurve = (mvfxCurve){.keys = keys, .keyCount = c == 1 ? 3 : 0};
        int32_t count = Driven(&emitter, false, one, MOST);
        CHECK(count > 100 && Driven(&emitter, true, many, MOST) == count &&
                  SameBytes(one, many, (size_t)count * sizeof one[0]),
              "the same births whatever the steps");
    }
}

static void TestScaleIsTheRate(void)
{
    // A parameter held at 2 gives the births of twice the rate, and a
    // distance rate follows it too.
    static TestParticle twice[MOST];
    static TestParticle scaled[MOST];
    int32_t counts[2] = {0, 0};
    for (int32_t s = 0; s < 2; ++s)
    {
        mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
        emitter.capacity = MOST;
        emitter.rate = s == 0 ? 90.0f : 45.0f;
        emitter.ratePerDistance = s == 0 ? 6.0f : 3.0f;
        emitter.rateParameter = s == 0 ? -1 : 1;
        emitter.lifetime = mvfxMakeRangeSource(100.0f, 200.0f);
        Scene scene = NewScene(&emitter, 2.0f, false);
        static const float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        for (int32_t k = 1; k <= 20; ++k)
        {
            const double place[3] = {0.37 * (double)k, 0.0, 0.0};
            CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, place, rotation, 1.0f,
                                            false) == mvfx_success &&
                      mvfxContext_StepTicks(scene.context, SECOND / 30) == mvfx_success,
                  "moved and stepped");
        }
        counts[s] = ReadParticles(scene.context, scene.instance, 0, s == 0 ? twice : scaled, MOST);
        mvfxDestroyContext(scene.context);
    }
    CHECK(counts[0] > 60 + 40 && counts[0] == counts[1] &&
              SameBytes(twice, scaled, (size_t)counts[0] * sizeof twice[0]),
          "a parameter of 2 is twice the rates");
}

static void TestRateLimits(void)
{
    // A parameter the effect does not have, a default and a value taking a
    // rate past its limit; the largest that does not is taken.
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    mvfxEffectId effect = {0};
    emitter.rateParameter = 2;
    CHECK(Effect(context, &emitter, 1.0f, &effect) == mvfx_errorInvalid, "past the parameters");
    emitter.rateParameter = -2;
    CHECK(Effect(context, &emitter, 1.0f, &effect) == mvfx_errorInvalid, "below -1");
    emitter.rateParameter = 1;
    emitter.rate = 0x1p-1f * MVFX_MAX_SPAWN_RATE;
    CHECK(Effect(context, &emitter, 2.1f, &effect) == mvfx_errorLimit, "a default past the rate");
    mvfxDestroyContext(context);
    Scene scene = NewScene(&emitter, 2.0f, false);
    const float past[4] = {2.1f, 0.0f, 0.0f, 0.0f};
    const float below[4] = {-1.0f, 0.0f, 0.0f, 0.0f};
    CHECK(mvfxInstance_SetParameter(scene.context, scene.instance, 1, past) == mvfx_errorLimit &&
              mvfxInstance_SetParameter(scene.context, scene.instance, 1, below) == mvfx_success,
          "a value past the rate is refused, one below 0 is taken");
    mvfxDestroyContext(scene.context);
}

// Runs an emitter whose births set off along +X at a speed from a source
// for two seconds, the parameter 1.5 over the first and 2.5 over the
// second: the X velocities of its 100 births, in their order; false when
// one leaves the axis or is missing.
static bool SpeedsOf(mvfxScalarSource speed, float out[100])
{
    static TestParticle particles[MOST];
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = MOST;
    emitter.rate = 50.0f;
    emitter.lifetime = mvfxMakeRangeSource(100.0f, 200.0f);
    emitter.velocity.mode = mvfx_directionFixed;
    emitter.velocity.direction[0] = 1.0f;
    emitter.velocity.direction[2] = 0.0f;
    emitter.velocity.speed = speed;
    Scene scene = NewScene(&emitter, 1.5f, false);
    CHECK(mvfxContext_StepTicks(scene.context, SECOND) == mvfx_success, "step");
    Set(&scene, 2.5f);
    CHECK(mvfxContext_StepTicks(scene.context, SECOND) == mvfx_success, "step");
    int32_t count = ReadParticles(scene.context, scene.instance, 0, particles, MOST);
    mvfxDestroyContext(scene.context);
    bool along = count == 100;
    for (int32_t i = 0; along && i < count; ++i)
    {
        out[i] = particles[i].velocity[0];
        along = particles[i].velocity[1] == 0.0f && particles[i].velocity[2] == 0.0f;
    }
    return along;
}

static void TestSpeedSources(void)
{
    // A speed read from a parameter as each birth's step has it, along a
    // curve over the seconds, below 0 the other way, and none.
    static const mvfxCurveKey keys[2] = {
        {.time = 0.0f, .value = 1.0f, .interpolation = mvfx_interpolationLinear},
        {.time = 2.0f, .value = 3.0f, .interpolation = mvfx_interpolationLinear}};
    float byParameter[100];
    float byCurve[100];
    float behind[100];
    float still[100];
    bool right = SpeedsOf(
        (mvfxScalarSource){.kind = mvfx_sourceParameter, .range = {2.0f, 2.0f}, .parameter = 1},
        byParameter);
    right = SpeedsOf((mvfxScalarSource){.kind = mvfx_sourceCurve,
                                        .range = {2.0f, 2.0f},
                                        .curve = {.keys = keys, .keyCount = 2}},
                     byCurve) &&
            right;
    right = SpeedsOf(mvfxMakeRangeSource(-4.0f, -3.0f), behind) && right;
    right = SpeedsOf((mvfxScalarSource){0}, still) && right;
    CHECK(right, "every birth along the axis");
    for (int32_t i = 0; right && i < 100; ++i)
    {
        float born = 0.02f * (float)(i + 1);
        right = byParameter[i] == (i < 50 ? 3.0f : 5.0f) &&
                fabsf(byCurve[i] - 2.0f * (1.0f + born)) < 1e-3f && behind[i] >= -4.0f &&
                behind[i] <= -3.0f && still[i] == 0.0f;
    }
    CHECK(right, "speeds read from their source");
}

// An emitter with everything a birth draws from its shape and batch: a
// ring's births spread evenly over a burst, moving out, turned and moving
// with the instance.
static mvfxEmitterDef Ring(void)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = 64;
    emitter.rate = 0.0f;
    emitter.shape.kind = mvfx_shapeCircle;
    emitter.shape.radius = 2.0f;
    emitter.shape.arcMode = mvfx_arcBurstSpread;
    emitter.velocity.speed = mvfxMakeRangeSource(1.0f, 2.0f);
    emitter.inheritVelocity = 0.5f;
    emitter.lifetime = mvfxMakeRangeSource(1.0f, 2.0f);
    emitter.size = (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1}, .max = {2, 2, 2}};
    return emitter;
}

// A ring's first step, turned and moving, of twelve births: from a burst
// at its start, or asked for by the program.
static Scene TwelveBorn(bool asked, bool planned)
{
    static const mvfxBurst burst = {
        .minCount = 12, .maxCount = 12, .cycles = 1, .probability = 1.0f};
    mvfxEmitterDef emitter = Ring();
    emitter.bursts = &burst;
    emitter.burstCount = asked ? 0 : 1;
    emitter.hostSpawnCapacity = 24;
    Scene scene = NewScene(&emitter, 0.0f, planned);
    const mvfxSpawnRequest request = {.count = 12};
    CHECK(!asked || mvfxInstance_Spawn(scene.context, scene.instance, 0, &request) == mvfx_success,
          "asked for");
    const double place[3] = {0.5, 0.25, 0.0};
    const float rotation[4] = {0.0f, 0.6f, 0.0f, 0.8f};
    CHECK(mvfxInstance_SetTransform(scene.context, scene.instance, place, rotation, 1.0f, false) ==
                  mvfx_success &&
              mvfxContext_StepTicks(scene.context, SECOND / 60) == mvfx_success,
          "moved and stepped");
    return scene;
}

static void TestHostBurstIsABurst(void)
{
    // The particles and the plan's births the program asks for without
    // places are the burst's.
    static TestParticle particles[2][64];
    static mvfxPlannedBirth births[2][12];
    for (int32_t s = 0; s < 2; ++s)
    {
        Scene scene = TwelveBorn(s == 1, false);
        CHECK(ReadParticles(scene.context, scene.instance, 0, particles[s], 64) == 12, "twelve");
        mvfxDestroyContext(scene.context);
        scene = TwelveBorn(s == 1, true);
        static mvfxEmitterPlan plan;
        bool twelve =
            mvfxInstance_GetEmitterPlan(scene.context, scene.instance, 0, &plan) == mvfx_success &&
            plan.birthCount == 12 && plan.hostBirthCount == (s == 0 ? 0 : 12);
        CHECK(twelve, "a plan of twelve");
        if (twelve)
        {
            memcpy(births[s], plan.births, sizeof births[s]);
        }
        mvfxDestroyContext(scene.context);
    }
    CHECK(SameBytes(particles[0], particles[1], 12 * sizeof particles[0][0]),
          "the burst's particles");
    CHECK(SameBytes(births[0], births[1], sizeof births[0]), "and the burst's plan");
}

// Whether a scene holds six particles in their serials' order: four on the
// ring, then those placed at 9 and 8 along X.
static bool FourDrawnTwoPlaced(const Scene* scene)
{
    static TestParticle particles[8];
    bool right = ReadParticles(scene->context, scene->instance, 0, particles, 8) == 6;
    for (int32_t i = 0; right && i < 6; ++i)
    {
        const float* p = particles[i].position;
        float radius = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        right = particles[i].serial == (uint32_t)i &&
                (i < 4 ? fabsf(radius - 2.0f) < 1e-3f : fabsf(p[0] - (float)(13 - i)) < 1e-3f);
    }
    return right;
}

static void TestHostBurstsMix(void)
{
    // Births without places between births with them: each in its turn, and
    // in an emitter that fills the last are dropped and counted. Values
    // given without places are refused.
    mvfxEmitterDef emitter = Ring();
    emitter.capacity = 8;
    emitter.hostSpawnCapacity = 8;
    emitter.inheritVelocity = 0.0f;
    Scene scene = NewScene(&emitter, 0.0f, false);
    static const double places[6] = {9, 9, 9, 8, 8, 8};
    static const float sizes[3] = {1, 1, 1};
    const mvfxSpawnRequest placed = {.count = 2, .positions = places};
    const mvfxSpawnRequest drawn = {.count = 4};
    const mvfxSpawnRequest wrong = {.count = 1, .sizes = sizes};
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &wrong) == mvfx_errorInvalid,
          "a size without a place");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &drawn) == mvfx_success &&
              mvfxInstance_Spawn(scene.context, scene.instance, 0, &placed) == mvfx_success,
          "asked for");
    CHECK(mvfxContext_StepTicks(scene.context, 1) == mvfx_success, "step");
    CHECK(FourDrawnTwoPlaced(&scene), "each in its turn");
    CHECK(mvfxInstance_Spawn(scene.context, scene.instance, 0, &drawn) == mvfx_success &&
              mvfxContext_StepTicks(scene.context, 1) == mvfx_success,
          "asked for past the room");
    mvfxEmitterStats stats = {0};
    CHECK(mvfxInstance_GetEmitterStats(scene.context, scene.instance, 0, &stats) == mvfx_success &&
              stats.live == 8 && stats.owed == 10 && stats.birthsDropped == 2,
          "the last two dropped and counted");
    mvfxDestroyContext(scene.context);
}

int main(void)
{
    TestRateFollowsItsParameter();
    TestStepsSplitNoResult();
    TestScaleIsTheRate();
    TestRateLimits();
    TestSpeedSources();
    TestHostBurstIsABurst();
    TestHostBurstsMix();
    return s_failures == 0 ? 0 : 1;
}
