// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A bounce at the time of its touch, whatever the steps: a particle of
// restitution 1 comes back to its height; one that lies on a floor or a
// slope rests or slides at a speed its friction gives, alone as in a run;
// several touches in a step of a corner end where short steps end.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/instance.h"

#include <math.h>
#include <string.h>

#define GRAVITY 9.81f

typedef struct Scene
{
    mvfxContext* context;
    mvfxInstanceId instance;
} Scene;

// The rates a scene is stepped at.
static const int32_t s_rates[3] = {30, 60, 240};

// A scene of particles under gravity among colliders, placed with their
// velocities.
static Scene DropMany(const mvfxCollider* colliders, int32_t count, mvfxCollision collision,
                      int32_t particles, const double* places, const float* velocities)
{
    Scene scene = {0};
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.capacity = particles;
    emitter.hostSpawnCapacity = particles;
    emitter.lifetime = mvfxMakeRangeSource(100.0f, 100.0f);
    emitter.motion.gravity[1] = -GRAVITY;
    emitter.collision = collision;
    emitter.collision.enable = true;
    emitter.colliders = colliders;
    emitter.colliderCount = count;
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    const mvfxSpawnRequest request = {
        .count = particles, .positions = places, .velocities = velocities};
    CHECK(mvfxCreateContext(&contextDef, &scene.context) == mvfx_success &&
              mvfxCreateEffect(scene.context, &effectDef, &instanceDef.effect, NULL) ==
                  mvfx_success &&
              mvfxCreateInstance(scene.context, &instanceDef, &scene.instance) == mvfx_success &&
              mvfxInstance_Spawn(scene.context, scene.instance, 0, &request) == mvfx_success,
          "dropped");
    return scene;
}

// A scene of one of them.
static Scene Drop(const mvfxCollider* colliders, int32_t count, mvfxCollision collision,
                  const double place[3], const float velocity[3])
{
    return DropMany(colliders, count, collision, 1, place, velocity);
}

// Steps a scene once at a rate, the step from the tick it is at to the next
// whole share of a second; the particle after it.
static TestParticle Step(const Scene* scene, int32_t rate, int32_t step)
{
    int64_t from = (int64_t)step * MVFX_TICKS_PER_SECOND / rate;
    int64_t to = (int64_t)(step + 1) * MVFX_TICKS_PER_SECOND / rate;
    TestParticle particle = {0};
    CHECK(mvfxContext_StepTicks(scene->context, to - from) == mvfx_success &&
              ReadParticles(scene->context, scene->instance, 0, &particle, 1) == 1,
          "stepped");
    return particle;
}

// The particle after so many seconds at a rate.
static TestParticle After(const mvfxCollider* colliders, int32_t count, mvfxCollision collision,
                          const double place[3], const float velocity[3], int32_t rate,
                          int32_t seconds)
{
    Scene scene = Drop(colliders, count, collision, place, velocity);
    TestParticle particle = {0};
    for (int32_t s = 0; s < seconds * rate; ++s)
    {
        particle = Step(&scene, rate, s);
    }
    mvfxDestroyContext(scene.context);
    return particle;
}

static const mvfxCollider s_floor = {.kind = mvfx_colliderPlane, .normal = {0, 1, 0}};

static void TestHeights(void)
{
    // Dropped from 1 at restitution 1: its energy, g y + v^2 / 2, is the
    // drop's after every one of its bounces of ten seconds, some eleven.
    static const double place[3] = {0, 1, 0};
    static const float still[3] = {0, 0, 0};
    for (int32_t r = 0; r < 3; ++r)
    {
        Scene scene = Drop(&s_floor, 1, (mvfxCollision){.restitution = 1.0f}, place, still);
        double worst = 0.0;
        for (int32_t s = 0; s < 10 * s_rates[r]; ++s)
        {
            TestParticle p = Step(&scene, s_rates[r], s);
            double height = (double)p.position[1] +
                            (double)p.velocity[1] * (double)p.velocity[1] / (2.0 * (double)GRAVITY);
            worst = fmax(worst, fabs(height - 1.0));
        }
        printf("%d steps a second: at most %.2g of its height apart\n", s_rates[r], worst);
        CHECK(worst <= 1e-4, "back to its height at every bounce");
        mvfxDestroyContext(scene.context);
    }
}

static void TestLying(void)
{
    // Thrown along a floor: its bounces end, it lies on it and slides as
    // far at every rate.
    static const double place[3] = {0, 0.5, 0};
    static const float along[3] = {2, 0, 0};
    const mvfxCollision grippy = {.restitution = 0.45f, .friction = 0.1f};
    float far[3];
    for (int32_t r = 0; r < 3; ++r)
    {
        TestParticle p = After(&s_floor, 1, grippy, place, along, s_rates[r], 4);
        far[r] = p.position[0];
        CHECK(fabsf(p.position[1]) <= 1e-5f && p.velocity[1] == 0.0f &&
                  fabsf(p.velocity[0]) <= 1e-4f,
              "at rest on a floor");
    }
    printf("slid to %.5f, %.5f and %.5f\n", (double)far[0], (double)far[1], (double)far[2]);
    CHECK(fabsf(far[0] - far[2]) <= 2e-3f && fabsf(far[1] - far[2]) <= 2e-3f,
          "as far at every rate");
    // A slope of 3 in 4. At a friction of 1, or a rest speed, it lies
    // still; at 0.1 it slides on at g 0.6 over the slide's drag,
    // -60 ln(0.9) a second.
    static const mvfxCollider slope = {.kind = mvfx_colliderPlane, .normal = {0.6f, 0.8f, 0}};
    static const double above[3] = {0, 0.5, 0};
    static const double on[3] = {0, 0, 0};
    static const float still[3] = {0, 0, 0};
    const double steady = (double)GRAVITY * 0.6 / (-60.0 * log(0.9));
    for (int32_t r = 0; r < 3; ++r)
    {
        TestParticle held =
            After(&slope, 1, (mvfxCollision){.friction = 1.0f}, above, still, s_rates[r], 2);
        TestParticle rested = After(&slope, 1, (mvfxCollision){.friction = 0.9f, .restSpeed = 0.5f},
                                    above, still, s_rates[r], 2);
        CHECK(held.velocity[0] == 0.0f && held.velocity[1] == 0.0f &&
                  fabsf(held.position[0]) <= 1e-4f && rested.velocity[0] == 0.0f,
              "at rest on a slope");
        TestParticle p = After(&slope, 1, grippy, above, still, s_rates[r], 4);
        double speed = hypot((double)p.velocity[0], (double)p.velocity[1]);
        printf("%d steps a second: slides at %.5f (%.5f)\n", s_rates[r], speed, steady);
        CHECK(fabs(speed - steady) <= 0.01 * steady, "a steady slide");
        // A rest speed below what the pull along the slope gives in 1/60 s
        // does not hold it, though it starts from rest.
        mvfxCollision slow = grippy;
        slow.restSpeed = 0.05f;
        p = After(&slope, 1, slow, on, still, s_rates[r], 4);
        speed = hypot((double)p.velocity[0], (double)p.velocity[1]);
        CHECK(fabs(speed - steady) <= 0.01 * steady, "pushed from its rest");
    }
}

static void TestInside(void)
{
    // Born a radius deep in a floor, rising slower than it would fall that
    // far: it rises from the surface, as far in a tenth of a second at every
    // rate.
    static const double inside[3] = {0, 0, 0};
    static const float up[3] = {0, 1.5f, 0};
    const double height = 0.2 + 0.15 - 0.005 * (double)GRAVITY;
    for (int32_t r = 0; r < 3; ++r)
    {
        Scene scene = Drop(&s_floor, 1, (mvfxCollision){.radius = 0.2f}, inside, up);
        TestParticle p = {0};
        for (int32_t s = 0; s < s_rates[r] / 10; ++s)
        {
            p = Step(&scene, s_rates[r], s);
        }
        mvfxDestroyContext(scene.context);
        CHECK(fabs((double)p.position[1] - height) <= 1e-4, "rises from inside a floor");
    }
}

static void TestTogether(void)
{
    // A thousand particles thrown over a floor, a slope and one that holds
    // them, most lying there soon: the same bits with the plane alone,
    // whose lying particles a run moves together, as with a second plane
    // behind it, always in reach and never met, which has each moved on its
    // own.
    enum
    {
        COUNT = 1000
    };
    static double places[3 * COUNT];
    static float velocities[3 * COUNT];
    static TestParticle particles[2][COUNT];
    uint32_t random = 5;
    for (int32_t i = 0; i < 3 * COUNT; ++i)
    {
        random = random * 1664525u + 1013904223u;
        float share = (float)(random >> 8u) * 0x1p-24f;
        places[i] = i % 3 == 1 ? 0.2 * (double)share : 4.0 * (double)share;
        velocities[i] = 2.0f * share - 1.0f;
    }
    for (int32_t tilted = 0; tilted < 3; ++tilted)
    {
        const mvfxCollider planes[2] = {
            {.kind = mvfx_colliderPlane, .normal = {tilted != 0 ? 0.1f : 0.0f, 1, 0}},
            {.kind = mvfx_colliderPlane,
             .center = {0, -1e-7f, 0},
             .normal = {tilted != 0 ? 0.1f : 0.0f, 1, 0}}};
        for (int32_t both = 0; both < 2; ++both)
        {
            Scene scene = DropMany(planes, 1 + both,
                                   (mvfxCollision){.restitution = 0.4f,
                                                   .friction = tilted != 2 ? 0.2f : 1.0f,
                                                   .restSpeed = tilted == 1 ? 0.03f : 0.0f},
                                   COUNT, places, velocities);
            for (int32_t s = 0; s < 90; ++s)
            {
                CHECK(mvfxContext_StepTicks(scene.context, MVFX_TICKS_PER_SECOND / 60) ==
                          mvfx_success,
                      "stepped");
            }
            CHECK(ReadParticles(scene.context, scene.instance, 0, particles[both], COUNT) == COUNT,
                  "read");
            mvfxDestroyContext(scene.context);
        }
        int32_t same = 0;
        for (int32_t i = 0; i < COUNT; ++i)
        {
            const TestParticle* a = &particles[0][i];
            const TestParticle* b = &particles[1][i];
            same += memcmp(a->position, b->position, sizeof a->position) == 0 &&
                            memcmp(a->velocity, b->velocity, sizeof a->velocity) == 0
                        ? 1
                        : 0;
        }
        CHECK(same == COUNT, "lying together as alone");
    }
}

static void TestCorner(void)
{
    // Into a corner of a floor and a wall, met within one step of 1/8 s:
    // where steps of 1/960 s take it.
    static const mvfxCollider corner[2] = {
        {.kind = mvfx_colliderPlane, .normal = {0, 1, 0}},
        {.kind = mvfx_colliderPlane, .center = {1, 0, 0}, .normal = {-1, 0, 0}}};
    static const double place[3] = {0.7, 0.3, 0};
    static const float into[3] = {6, -5, 0};
    const mvfxCollision lively = {.restitution = 0.8f, .friction = 0.2f};
    Scene whole = Drop(corner, 2, lively, place, into);
    Scene cut = Drop(corner, 2, lively, place, into);
    TestParticle a = Step(&whole, 8, 0);
    TestParticle b = {0};
    for (int32_t s = 0; s < 120; ++s)
    {
        b = Step(&cut, 960, s);
    }
    printf("a corner: (%.5f, %.5f) against (%.5f, %.5f)\n", (double)a.position[0],
           (double)a.position[1], (double)b.position[0], (double)b.position[1]);
    for (int32_t k = 0; k < 2; ++k)
    {
        CHECK(fabsf(a.position[k] - b.position[k]) <= 2e-3f &&
                  fabsf(a.velocity[k] - b.velocity[k]) <= 2e-2f,
              "two touches of one step");
    }
    CHECK(a.velocity[0] < 0.0f && a.velocity[1] > 0.0f, "off both");
    mvfxDestroyContext(whole.context);
    mvfxDestroyContext(cut.context);
}

int main(void)
{
    TestHeights();
    TestLying();
    TestInside();
    TestTogether();
    TestCorner();
    return s_failures == 0 ? 0 : 1;
}
