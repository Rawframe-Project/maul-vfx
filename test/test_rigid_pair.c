// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Rigid particles meeting each other: equal spheres trading their speeds
// at restitution 1, and moving on together at 0; spheres of eight times
// the mass bouncing as momentum says; bodies passing through each other
// without body contacts; three boxes stacked and still with their creep
// bounded; one large body among a thousand small ones; a box landing aside slowed by every impulse
// of its impacts; a heavy box landing on a light one without rebound; mixed spheres' overlapping
// pairs all found, and a burst overlapping at one place finding at most the
// candidates' cap a body; the same bits whatever the grid's layout; a narrow box on a wide one
// standing and tipping by the statics; a capsule lying across another; a box dropped on a box, and
// a sphere on a sphere rolling off; a box sliding to a stop on a wider one by friction, the one
// below held; a pile of spheres in a box settled without deep overlaps; the pool capped and
// counted; strikes counted on both bodies.

#include "particles.h"
#include "test_harness.h"
#include "test_hooks.h"

#include "maul-vfx/instance.h"

#include <math.h>
#include <string.h>

typedef struct Scene
{
    mvfxContext* context;
    mvfxInstanceId instance;
} Scene;

static Scene s_scene;

static const mvfxCollider s_ground = {.kind = mvfx_colliderPlane, .normal = {0, 1, 0}};

enum
{
    MOST = 64
};

// The bodies' collisions by serial, as the host modules see them after
// motion in the last step.
static uint32_t s_collisions[MOST];

// The angular velocities about Z of the first bodies of the pool then.
static float s_spins[256];

static void Count(const mvfxModuleCall* call, void* user)
{
    (void)user;
    const mvfxParticleArrays* p = &call->particles;
    for (int32_t i = 0; p->angularVelocity[2] != NULL && i < p->count && i < 256; ++i)
    {
        s_spins[i] = p->angularVelocity[2][i];
    }
    for (int32_t i = 0; p->collisions != NULL && i < p->count; ++i)
    {
        if (p->serial[i] < MOST)
        {
            s_collisions[p->serial[i]] = p->collisions[i];
        }
    }
}

// An orientation the host gives body s_turned (by serial) before the
// next step's motion, once.
static uint32_t s_turned = UINT32_MAX;
static float s_turn[4];

static void Turn(const mvfxModuleCall* call, void* user)
{
    (void)user;
    const mvfxParticleArrays* p = &call->particles;
    for (int32_t i = 0; i < p->count; ++i)
    {
        if (p->serial[i] == s_turned)
        {
            for (int32_t k = 0; k < 4; ++k)
            {
                p->orientation[k][i] = s_turn[k];
            }
            s_turned = UINT32_MAX;
            return;
        }
    }
}

static const mvfxHostModule s_modules[2] = {
    {.stage = mvfx_stageBeforeMotion, .function = Turn},
    {.stage = mvfx_stageAfterMotion, .function = Count},
};

// Rigid bodies of a shape meeting each other and, with gravity, a plane
// at y = 0; eight substeps, no friction.
static mvfxEmitterDef Bodies(mvfxRigidShape shape, bool gravity)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.capacity = 8;
    emitter.hostSpawnCapacity = 8;
    emitter.lifetime = mvfxMakeRangeSource(1000.0f, 1000.0f);
    emitter.motion.gravity[0] = 0.0f;
    emitter.motion.gravity[1] = gravity ? -9.81f : 0.0f;
    emitter.motion.gravity[2] = 0.0f;
    emitter.size = (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1}, .max = {1, 1, 1}};
    emitter.rigid = (mvfxRigidDef){
        .enable = true, .shape = shape, .density = 1.0f, .substeps = 8, .maxBodyContacts = 8};
    emitter.collision.enable = true;
    emitter.colliders = gravity ? &s_ground : NULL;
    emitter.colliderCount = gravity ? 1 : 0;
    return emitter;
}

// Opens a scene of count bodies at places, with velocities and sizes
// (NULL for still and 1), and the host modules when hosted.
static void OpenHosted(const mvfxEmitterDef* emitter, const double* places, const float* velocities,
                       const float* sizes, int32_t count, bool hosted)
{
    memset(&s_scene, 0, sizeof s_scene);
    memset(s_collisions, 0, sizeof s_collisions);
    s_turned = UINT32_MAX;
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &s_scene.context) == mvfx_success, "context");
    mvfxEmitterDef withModules = *emitter;
    withModules.hostModules = hosted ? s_modules : NULL;
    withModules.hostModuleCount = hosted ? 2 : 0;
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = &withModules;
    def.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(s_scene.context, &def, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    CHECK(mvfxCreateInstance(s_scene.context, &instanceDef, &s_scene.instance) == mvfx_success,
          "instance");
    static const float still[3 * 8] = {0};
    mvfxSpawnRequest request = {.count = count,
                                .positions = places,
                                .velocities = velocities != NULL ? velocities : still,
                                .sizes = sizes};
    CHECK(mvfxInstance_Spawn(s_scene.context, s_scene.instance, 0, &request) == mvfx_success,
          "spawned");
}

static void Open(const mvfxEmitterDef* emitter, const double* places, const float* velocities,
                 const float* sizes, int32_t count)
{
    OpenHosted(emitter, places, velocities, sizes, count, true);
}

static void Steps(int32_t n)
{
    for (int32_t i = 0; i < n; ++i)
    {
        CHECK(mvfxContext_StepTicks(s_scene.context, MVFX_TICKS_PER_SECOND / 60) == mvfx_success,
              "step");
    }
}

static TestParticle s_particles[MOST];

// The body of a serial (its order of birth), as the output writes it.
static const TestParticle* Body(uint32_t serial)
{
    int32_t count = ReadParticles(s_scene.context, s_scene.instance, 0, s_particles, MOST);
    for (int32_t i = 0; i < count && i < MOST; ++i)
    {
        if (s_particles[i].serial == serial)
        {
            return &s_particles[i];
        }
    }
    CHECK(false, "the body read");
    return &s_particles[0];
}

// Body serial's position or velocity along axis k.
static float X(uint32_t serial, int32_t k)
{
    return Body(serial)->position[k];
}

static float V(uint32_t serial, int32_t k)
{
    return Body(serial)->velocity[k];
}

static float Speed(uint32_t serial)
{
    return sqrtf(V(serial, 0) * V(serial, 0) + V(serial, 1) * V(serial, 1) +
                 V(serial, 2) * V(serial, 2));
}

static mvfxEmitterStats Stats(void)
{
    mvfxEmitterStats stats = {0};
    CHECK(mvfxInstance_GetEmitterStats(s_scene.context, s_scene.instance, 0, &stats) ==
              mvfx_success,
          "stats");
    return stats;
}

static void TestHeadOn(void)
{
    // Spheres of 1 a metre and a half apart, the first at 2 toward the
    // other: at restitution 1 they trade speeds, at 0 they go on at 1.
    static const double places[6] = {-1, 0, 0, 0.5, 0, 0};
    static const float velocities[6] = {2, 0, 0, 0, 0, 0};
    for (int32_t elastic = 0; elastic < 2; ++elastic)
    {
        mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
        emitter.rigid.restitution = elastic == 1 ? 1.0f : 0.0f;
        Open(&emitter, places, velocities, NULL, 2);
        Steps(60);
        if (elastic == 1)
        {
            CHECK(fabsf(V(0, 0)) <= 0.02f && fabsf(V(1, 0) - 2.0f) <= 0.02f, "traded speeds");
        }
        else
        {
            CHECK(fabsf(V(0, 0) - 1.0f) <= 0.02f && fabsf(V(1, 0) - 1.0f) <= 0.02f, "on together");
        }
        mvfxDestroyContext(s_scene.context);
    }
}

static void TestMasses(void)
{
    // A sphere of 1 at 2 into one of 2, eight times its mass, at
    // restitution 1: it comes back at 7/9 of 2, the other goes at 2/9 of
    // 2.
    static const double places[6] = {-1.5, 0, 0, 0.5, 0, 0};
    static const float velocities[6] = {2, 0, 0, 0, 0, 0};
    static const float sizes[6] = {1, 1, 1, 2, 2, 2};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
    emitter.rigid.restitution = 1.0f;
    Open(&emitter, places, velocities, sizes, 2);
    Steps(60);
    float momentum = V(0, 0) + 8.0f * V(1, 0);
    CHECK(fabsf(V(0, 0) + 14.0f / 9.0f) <= 0.04f && fabsf(V(1, 0) - 4.0f / 9.0f) <= 0.01f &&
              fabsf(momentum - 2.0f) <= 0.02f,
          "momentum kept");
    mvfxDestroyContext(s_scene.context);
}

static void TestThrough(void)
{
    // Without body contacts they pass through each other.
    static const double places[6] = {-1, 0, 0, 0.5, 0, 0};
    static const float velocities[6] = {2, 0, 0, 0, 0, 0};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
    emitter.rigid.maxBodyContacts = 0;
    Open(&emitter, places, velocities, NULL, 2);
    Steps(60);
    CHECK(fabsf(V(0, 0) - 2.0f) <= 1e-4f && X(0, 0) > 0.9f && fabsf(V(1, 0)) <= 1e-6f,
          "through each other");
    mvfxDestroyContext(s_scene.context);
}

static void TestStack(void)
{
    // Three unit boxes stacked on the ground stay stacked and still, with
    // sleeping off: the solver's own creep (3.4 mm/s at the top, 11 mm
    // aside in 3 s when measured, in a straight line) bounded, so that
    // sleeping never hides a regression in it; aside, by what the speed's
    // bound allows in 3 s.
    static const double places[9] = {0, 0.5, 0, 0, 1.501, 0, 0, 2.502, 0};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, true);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    CHECK(emitter.rigid.sleepSpeed == 0.0f, "sleeping off");
    Open(&emitter, places, NULL, NULL, 3);
    Steps(180);
    bool still = true;
    for (uint32_t i = 0; i < 3; ++i)
    {
        float aside = sqrtf(X(i, 0) * X(i, 0) + X(i, 2) * X(i, 2));
        still = still && fabsf(X(i, 1) - (0.5f + (float)i)) <= 0.001f && aside <= 0.012f &&
                Speed(i) <= 0.004f;
    }
    CHECK(still, "a stack of three");
    mvfxDestroyContext(s_scene.context);
}

static void TestOneLarge(void)
{
    // A thousand small spheres (radius 0.05) 0.2 apart and one of radius
    // 3 beside them reaching into their first layer, no gravity, one
    // substep a step: the broadphase pairs the large one with the small
    // ones it overlaps, and all step on together.
    enum
    {
        SMALL = 1000,
        ALL = SMALL + 1
    };
    static double places[3 * ALL];
    static float sizes[3 * ALL];
    static float still[3 * ALL];
    for (int32_t i = 0; i < SMALL; ++i)
    {
        places[3 * i] = 0.2 * (double)(i % 10);
        places[3 * i + 1] = 0.2 * (double)(i / 10 % 10);
        places[3 * i + 2] = 0.2 * (double)(i / 100);
        sizes[3 * i] = sizes[3 * i + 1] = sizes[3 * i + 2] = 0.1f;
    }
    places[3 * SMALL] = -2.9;
    places[3 * SMALL + 1] = 0.9;
    places[3 * SMALL + 2] = 0.9;
    sizes[3 * SMALL] = sizes[3 * SMALL + 1] = sizes[3 * SMALL + 2] = 6.0f;
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
    emitter.capacity = ALL;
    emitter.hostSpawnCapacity = ALL;
    emitter.rigid.substeps = 1;
    Open(&emitter, places, still, sizes, ALL);
    // Born in the first step, they meet each other in the second.
    Steps(2);
    enum
    {
        MOST_PAIRS = 256
    };
    static int32_t a[MOST_PAIRS];
    static int32_t b[MOST_PAIRS];
    int32_t pairs = mvfxTestRigidPairs(s_scene.context, s_scene.instance, 0, a, b, MOST_PAIRS);
    bool large = false;
    for (int32_t c = 0; c < pairs && c < MOST_PAIRS; ++c)
    {
        large = large || a[c] == SMALL || b[c] == SMALL;
    }
    // How many the broadphase examines is no result; bench_particles
    // measures its growth over pools like this one.
    CHECK(Stats().live == ALL && pairs > 0 && large, "one large body among a thousand");
    mvfxDestroyContext(s_scene.context);
}

// Sixty spheres of radii 0.05 to 0.8 (a hash's) about a box 3 wide,
// still, no gravity.
enum
{
    MIXED = 60
};

static void Mixed(double places[3 * MIXED], float sizes[3 * MIXED])
{
    for (uint32_t i = 0; i < MIXED; ++i)
    {
        uint32_t h = (i + 1u) * 2654435761u;
        for (int32_t k = 0; k < 3; ++k)
        {
            h ^= h >> 13;
            h *= 2246822519u;
            places[3 * i + (uint32_t)k] = 3.0 * (double)(h & 0xFFFFu) / 65536.0 - 1.5;
        }
        h ^= h >> 15;
        float radius = 0.05f + 0.75f * (float)(h & 0xFFFFu) / 65536.0f;
        for (int32_t k = 0; k < 3; ++k)
        {
            sizes[3 * i + (uint32_t)k] = 2.0f * radius;
        }
    }
}

static void TestPairsFound(void)
{
    // Mixed spheres overlapping where they lie: every pair overlapping is
    // in the pool, whatever the levels of the two (by brute force over
    // all pairs).
    static double places[3 * MIXED];
    static float sizes[3 * MIXED];
    static float still[3 * MIXED];
    Mixed(places, sizes);
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
    emitter.capacity = MIXED;
    emitter.hostSpawnCapacity = MIXED;
    emitter.rigid.substeps = 1;
    emitter.rigid.maxBodyContacts = 64;
    Open(&emitter, places, still, sizes, MIXED);
    Steps(1);
    static float x[3 * MIXED];
    static float size[MIXED];
    CHECK(ReadParticles(s_scene.context, s_scene.instance, 0, s_particles, MOST) == MIXED,
          "all read");
    for (int32_t i = 0; i < MIXED; ++i)
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            x[3 * i + k] = s_particles[i].position[k];
        }
        size[i] = s_particles[i].size[0];
    }
    Steps(1);
    enum
    {
        PAIRS = MIXED * (MIXED - 1) / 2
    };
    static int32_t pairA[PAIRS];
    static int32_t pairB[PAIRS];
    int32_t pairs = mvfxTestRigidPairs(s_scene.context, s_scene.instance, 0, pairA, pairB, PAIRS);
    bool found = pairs > 0 && pairs <= PAIRS;
    int32_t overlapping = 0;
    for (int32_t i = 0; i < MIXED; ++i)
    {
        for (int32_t j = i + 1; j < MIXED; ++j)
        {
            float d = 0.0f;
            for (int32_t k = 0; k < 3; ++k)
            {
                float g = x[3 * i + k] - x[3 * j + k];
                d += g * g;
            }
            float reach = 0.5f * (size[i] + size[j]);
            if (!(sqrtf(d) < 0.98f * reach))
            {
                continue;
            }
            overlapping += 1;
            bool met = false;
            for (int32_t c = 0; c < pairs && c < PAIRS && !met; ++c)
            {
                met = pairA[c] == i && pairB[c] == j;
            }
            found = found && met;
        }
    }
    CHECK(found && overlapping >= 20, "every overlapping pair found");
    mvfxDestroyContext(s_scene.context);
}

static void TestCandidatesCapped(void)
{
    // A burst of spheres born overlapping at one place: each body finds
    // its pairs with the MVFX_MAX_BODY_CANDIDATES bodies after it at most,
    // the first in the particles' order, and one with more is counted, so
    // the pairs grow with the bodies, not with their square.
    enum
    {
        BURST = 200,
        CAPPED = BURST - 1 - MVFX_MAX_BODY_CANDIDATES,
        // MVFX_MAX_BODY_CANDIDATES pairs each for those capped, and the
        // rest one fewer each in turn.
        FOUND = CAPPED * MVFX_MAX_BODY_CANDIDATES +
                MVFX_MAX_BODY_CANDIDATES * (MVFX_MAX_BODY_CANDIDATES + 1) / 2
    };
    static double places[3 * BURST];
    static float still[3 * BURST];
    for (int32_t i = 0; i < BURST; ++i)
    {
        // Within a hundredth of each other, so every pair overlaps.
        for (int32_t k = 0; k < 3; ++k)
        {
            places[3 * i + k] = 0.001 * (double)((i * (3 + 2 * k)) % 11);
        }
    }
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, false);
    emitter.capacity = BURST;
    emitter.hostSpawnCapacity = BURST;
    emitter.rigid.substeps = 1;
    emitter.rigid.maxBodyContacts = MVFX_MAX_BODY_CONTACTS;
    OpenHosted(&emitter, places, still, NULL, BURST, false);
    Steps(2);
    static int32_t pairA[BURST * MVFX_MAX_BODY_CONTACTS];
    static int32_t pairB[BURST * MVFX_MAX_BODY_CONTACTS];
    int32_t pairs = mvfxTestRigidPairs(s_scene.context, s_scene.instance, 0, pairA, pairB,
                                       BURST * MVFX_MAX_BODY_CONTACTS);
    bool first = pairs == FOUND;
    for (int32_t c = 0; c < pairs && c < BURST * MVFX_MAX_BODY_CONTACTS; ++c)
    {
        first = first && pairB[c] > pairA[c] && pairB[c] - pairA[c] <= MVFX_MAX_BODY_CANDIDATES;
    }
    mvfxEmitterStats stats = Stats();
    CHECK(first && stats.rigidCandidateCappedBodyCount == CAPPED && stats.rigidContactsDropped == 0,
          "each body's first candidates found, those with more counted");
    mvfxDestroyContext(s_scene.context);
    // With room for one contact a body the first four fill the pool with
    // their 64 pairs each, 56 past it dropped, and the rest look for none:
    // the work ends with the pool, however many overlap.
    enum
    {
        FILLING = (BURST + MVFX_MAX_BODY_CANDIDATES - 1) / MVFX_MAX_BODY_CANDIDATES,
        PAST = FILLING * MVFX_MAX_BODY_CANDIDATES - BURST
    };
    emitter.rigid.maxBodyContacts = 1;
    OpenHosted(&emitter, places, still, NULL, BURST, false);
    Steps(2);
    stats = Stats();
    CHECK(mvfxTestRigidPairs(s_scene.context, s_scene.instance, 0, pairA, pairB, BURST) == BURST &&
              pairA[BURST - 1] == FILLING - 1 && stats.rigidContactsDropped == PAST &&
              stats.rigidCandidateCappedBodyCount == FILLING &&
              stats.rigidPoolFullBodyCount == BURST - FILLING,
          "no pairs looked for past a full pool, and that counted");
    mvfxDestroyContext(s_scene.context);
    // Only a contact the pool keeps touches its two bodies: spun, the last
    // body that finds one keeps its contacts with the first of its 64
    // neighbors, and those it alone found and the pool dropped keep their
    // spin to the bit, as the ones never looked at. A touched one takes it
    // from its two poses, which a turn this fast does not give back.
    emitter.angularVelocity =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {0, 0, 60}, .max = {0, 0, 60}};
    OpenHosted(&emitter, places, still, NULL, BURST, true);
    Steps(2);
    bool free = true;
    for (int32_t i = FILLING - 1 + MVFX_MAX_BODY_CANDIDATES; i < BURST; ++i)
    {
        free = free && s_spins[i] == 60.0f;
    }
    CHECK(s_spins[0] != 60.0f && s_spins[FILLING] != 60.0f && free,
          "a body whose contacts the pool dropped moves as a free one");
    mvfxDestroyContext(s_scene.context);
}

static void TestLayoutFree(void)
{
    // The mixed spheres falling onto the ground, with room for 60 and for
    // 4000 (tables of other sizes, the grid's keys laid out otherwise):
    // the same bits a second on, pairs met in the bodies' order.
    static double places[3 * MIXED];
    static float sizes[3 * MIXED];
    static float still[3 * MIXED];
    Mixed(places, sizes);
    static float after[2][3 * MIXED];
    for (int32_t room = 0; room < 2; ++room)
    {
        mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, true);
        emitter.capacity = room == 0 ? MIXED : 4000;
        emitter.hostSpawnCapacity = MIXED;
        emitter.rigid.maxBodyContacts = 16;
        for (int32_t i = 0; i < MIXED; ++i)
        {
            places[3 * i + 1] += 2.0;
        }
        Open(&emitter, places, still, sizes, MIXED);
        for (int32_t i = 0; i < MIXED; ++i)
        {
            places[3 * i + 1] -= 2.0;
        }
        Steps(60);
        for (int32_t i = 0; i < MIXED; ++i)
        {
            for (int32_t k = 0; k < 3; ++k)
            {
                after[room][3 * i + k] = X((uint32_t)i, k);
            }
        }
        mvfxDestroyContext(s_scene.context);
    }
    CHECK(memcmp(after[0], after[1], sizeof after[0]) == 0, "the same whatever the grid's layout");
}

static void TestLandings(void)
{
    // A box landing at 3 aside from 0.3 up, restitution 0.5, friction 0.4:
    // each impact takes from its speed aside the friction times its normal
    // impulse, the pushes' and the restitution's (by hand: 0.74 m falling,
    // 0.38, 0.10 and 0.03 between bounces, little after), so it stops near
    // 1.27 m; by the pushes alone it went 2.8.
    static const float still[6] = {0};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, true);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    emitter.rigid.restitution = 0.5f;
    static const double high[3] = {0, 0.8, 0};
    static const float aside[3] = {3, 0, 0};
    Open(&emitter, high, aside, NULL, 1);
    Steps(180);
    CHECK(fabsf(X(0, 0) - 1.27f) <= 0.05f, "friction by every impulse of a landing");
    mvfxDestroyContext(s_scene.context);
    // A box of eight times the mass dropped 0.3 onto a unit box on the
    // ground at restitution 0: the restitution takes back what the pushes
    // gave too much, and neither rebounds faster than 0.08 (0.18 without).
    emitter.rigid.restitution = 0.0f;
    static const double stacked[6] = {0, 0.5, 0, 0, 2.3, 0};
    static const float sizes[6] = {1, 1, 1, 2, 2, 2};
    Open(&emitter, stacked, still, sizes, 2);
    float up = 0.0f;
    bool touched[2] = {false, false};
    for (int32_t i = 0; i < 120; ++i)
    {
        Steps(1);
        for (uint32_t b = 0; b < 2; ++b)
        {
            float v = V(b, 1);
            touched[b] = touched[b] || (i > 5 && v > -0.5f);
            up = touched[b] ? fmaxf(up, v) : up;
        }
    }
    CHECK(up <= 0.08f, "a heavy landing without rebound");
    mvfxDestroyContext(s_scene.context);
}

static void TestNarrowOnWide(void)
{
    // A box 0.4 wide and 0.6 tall on a wide box 2 by 1, sideways 0.6 up,
    // at, or 0.6 down the slope (gravity turned), friction 1.5: by the
    // statics it tips at atan(0.4 / 0.6), 33.7 degrees, on any support,
    // and the wide one, held by the ground, stays put. At 30 degrees it
    // stands, still within 3 mm of where it was set (it crept 13 mm in 3 s
    // before post-stabilization held the pair's contacts in place); at 38
    // it tips (between bodies the passes' noise lets it stand to 37), its
    // up below 0.5 at some step: set down the slope, it tips off the wide
    // box and tumbles on down the slope, where it lies at the end hanging
    // on rounding (its up above 0.5 in 14 of 25 runs with each contact's
    // lever an ulp or a few longer or shorter). The wide box moves at most 1 mm.
    static const float still[6] = {0};
    bool right = true;
    for (int32_t tips = 0; tips < 2; ++tips)
    {
        for (int32_t at = -1; at <= 1; ++at)
        {
            float angle = (tips != 0 ? 38.0f : 30.0f) * 0.017453293f;
            mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, true);
            emitter.rigid.staticFriction = 1.5f;
            emitter.rigid.dynamicFriction = 1.4f;
            emitter.rigid.sleepSpeed = 0.0f;
            emitter.motion.gravity[0] = 9.81f * sinf(angle);
            emitter.motion.gravity[1] = -9.81f * cosf(angle);
            double aside = 0.6 * (double)at;
            const double places[6] = {0, 0.5, 0, aside, 1.3005, 0};
            static const float sizes[6] = {2, 1, 2, 0.4f, 0.6f, 0.4f};
            Open(&emitter, places, still, sizes, 2);
            float lowest = 1.0f;
            for (int32_t i = 0; i < 180; ++i)
            {
                Steps(1);
                float tilt = Body(1)->orientation[2];
                lowest = fminf(lowest, 1.0f - 2.0f * tilt * tilt);
            }
            float z = Body(1)->orientation[2];
            float up = 1.0f - 2.0f * z * z;
            float moved = fabsf(X(1, 0) - (float)aside);
            float wide = fabsf(X(0, 0)) + fabsf(X(0, 1) - 0.5f);
            right = right && wide <= 0.001f &&
                    (tips != 0 ? lowest < 0.5f : up > 0.999f && moved <= 0.003f);
            mvfxDestroyContext(s_scene.context);
        }
    }
    CHECK(right, "a narrow box on a wide one tips at its own limit");
}

static void TestCapsules(void)
{
    // A capsule along z dropped across one along x lying on the ground
    // rests on it, its core a diameter above the other's.
    mvfxEmitterDef emitter = Bodies(mvfx_rigidCapsule, true);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    emitter.orientationMode = mvfx_orientationEuler;
    emitter.orientation = (mvfxVectorSource){
        .kind = mvfx_sourceRange, .min = {1.5707963f, 0, 0}, .max = {1.5707963f, 0, 0}};
    static const float sizes[6] = {0.5f, 2, 0.5f, 0.5f, 2, 0.5f};
    static const double places[6] = {0, 0.25, 0, 0, 0.9, 0};
    Open(&emitter, places, NULL, sizes, 2);
    // The second turned along x by the host after its birth.
    Steps(1);
    s_turn[0] = 0.0f;
    s_turn[1] = 0.0f;
    s_turn[2] = 0.70710678f;
    s_turn[3] = 0.70710678f;
    s_turned = 0;
    Steps(120);
    CHECK(fabsf(X(0, 1) - 0.25f) <= 0.01f && fabsf(X(1, 1) - 0.75f) <= 0.01f && Speed(1) <= 0.02f,
          "a capsule across a capsule");
    mvfxDestroyContext(s_scene.context);
}

static void TestDropped(void)
{
    // A box turned an eighth about y dropped onto a box on the ground
    // rests flat on it; a sphere dropped onto a sphere on the ground, a
    // little aside, rolls off it to the ground.
    static const double boxes[6] = {0, 0.5, 0, 0, 1.8, 0};
    mvfxEmitterDef box = Bodies(mvfx_rigidBox, true);
    box.rigid.staticFriction = 0.6f;
    box.rigid.dynamicFriction = 0.4f;
    box.orientationMode = mvfx_orientationEuler;
    box.orientation = (mvfxVectorSource){
        .kind = mvfx_sourceRange, .min = {0, 0.785398f, 0}, .max = {0, 0.785398f, 0}};
    Open(&box, boxes, NULL, NULL, 2);
    Steps(120);
    CHECK(fabsf(X(0, 1) - 0.5f) <= 0.01f && fabsf(X(1, 1) - 1.5f) <= 0.01f && Speed(1) <= 0.02f,
          "a box on a box");
    mvfxDestroyContext(s_scene.context);
    static const double spheres[6] = {0, 0.5, 0, 0.1, 1.6, 0};
    mvfxEmitterDef ball = Bodies(mvfx_rigidSphere, true);
    ball.rigid.staticFriction = 0.6f;
    ball.rigid.dynamicFriction = 0.4f;
    Open(&ball, spheres, NULL, NULL, 2);
    Steps(180);
    CHECK(fabsf(X(1, 1) - 0.5f) <= 0.01f && fabsf(X(1, 0)) > 0.9f, "rolled off a sphere");
    mvfxDestroyContext(s_scene.context);
}

static void TestSliding(void)
{
    // A unit box sliding at 2 on a 3 by 1 by 3 box, dynamic friction 0.4:
    // it stops after 4 / (2 0.4 g), 0.51, the box under it held by the
    // ground.
    static const double places[6] = {0, 0.5, 0, -0.25, 1.5, 0};
    static const float velocities[6] = {0, 0, 0, 2, 0, 0};
    static const float sizes[6] = {3, 1, 3, 1, 1, 1};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, true);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    Open(&emitter, places, velocities, sizes, 2);
    Steps(90);
    float slid = X(1, 0) + 0.25f;
    CHECK(fabsf(slid - 0.51f) <= 0.05f && Speed(1) <= 0.02f && fabsf(X(0, 0)) <= 0.01f,
          "slid to a stop on a box");
    mvfxDestroyContext(s_scene.context);
}

static void TestPile(void)
{
    // Eight spheres of radius 0.25 dropped in a column into a box 1.2 wide
    // settle in it, none more than 0.01 into another, all still.
    static const mvfxCollider box = {.kind = mvfx_colliderBox,
                                     .center = {0, 2, 0},
                                     .halfExtents = {0.6f, 2, 0.6f},
                                     .rotation = {0, 0, 0, 1},
                                     .inside = true};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidSphere, true);
    emitter.rigid.staticFriction = 0.5f;
    emitter.rigid.dynamicFriction = 0.3f;
    emitter.colliders = &box;
    emitter.colliderCount = 1;
    static const float sizes[24] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
                                    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
                                    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    double places[24];
    for (int32_t i = 0; i < 8; ++i)
    {
        places[3 * i] = 0.05 * (double)(i % 3) - 0.05;
        places[3 * i + 1] = 0.3 + 0.6 * (double)i;
        places[3 * i + 2] = 0.04 * (double)(i % 2) - 0.02;
    }
    Open(&emitter, places, NULL, sizes, 8);
    Steps(300);
    float deepest = 0.0f;
    float fastest = 0.0f;
    bool inside = true;
    for (uint32_t i = 0; i < 8; ++i)
    {
        fastest = fmaxf(fastest, Speed(i));
        inside = inside && fabsf(X(i, 0)) <= 0.36f && fabsf(X(i, 2)) <= 0.36f && X(i, 1) >= 0.24f;
        for (uint32_t j = i + 1; j < 8; ++j)
        {
            float d[3] = {X(i, 0) - X(j, 0), X(i, 1) - X(j, 1), X(i, 2) - X(j, 2)};
            deepest = fmaxf(deepest, 0.5f - sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
        }
    }
    CHECK(inside && deepest <= 0.01f && fastest <= 0.05f, "a pile in a box");
    mvfxDestroyContext(s_scene.context);
}

static void TestPoolAndStrikes(void)
{
    // Two unit boxes face to face with room for one contact a body: the
    // rest counted. Two spheres striking each other both count it.
    static const double faces[6] = {0, 0, 0, 0.99, 0, 0};
    mvfxEmitterDef boxes = Bodies(mvfx_rigidBox, false);
    boxes.rigid.maxBodyContacts = 1;
    Open(&boxes, faces, NULL, NULL, 2);
    Steps(2);
    CHECK(Stats().rigidContactsDropped > 0u, "the pool capped");
    mvfxDestroyContext(s_scene.context);
    static const double places[6] = {-1, 0, 0, 0.5, 0, 0};
    static const float velocities[6] = {2, 0, 0, 0, 0, 0};
    mvfxEmitterDef spheres = Bodies(mvfx_rigidSphere, false);
    spheres.rigid.restitution = 1.0f;
    Open(&spheres, places, velocities, NULL, 2);
    Steps(60);
    CHECK(s_collisions[0] == 1u && s_collisions[1] == 1u, "a strike on both");
    mvfxDestroyContext(s_scene.context);
}

// Two bodies' places, velocities and orientations after each step.
enum
{
    TRACK_STEPS = 60
};

typedef struct Track
{
    float x[2][3];
    float v[2][3];
    float q[2][4];
} Track;

static Track s_unit[TRACK_STEPS];
static Track s_scaled[TRACK_STEPS];

// A box 0.4 by 0.6 by 0.4 sliding at 0.5 on a 2 by 1 by 2 box on the
// ground, both spun about the vertical (the one below slowed by the
// ground, the one above twisting on it), their sizes, places, velocities
// and gravity times 2^size and their density 2^density; sleeping off, its
// speed in the particles' units.
static void Stacked(int32_t size, int32_t density, Track* out)
{
    double unit = ldexp(1.0, size);
    mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, true);
    emitter.rigid.density = (float)ldexp(1.0, density);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    emitter.rigid.restitution = 0.3f;
    emitter.motion.gravity[1] = -9.81f * (float)unit;
    emitter.rigid.sleepSpeed = 0.0f;
    emitter.angularVelocity =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {0, 3, 0}, .max = {0, 3, 0}};
    const double places[6] = {0, 0.5 * unit, 0, 0.3 * unit, 1.3005 * unit, 0};
    const float velocities[6] = {0, 0, 0, 0.5f * (float)unit, 0, 0};
    const float sizes[6] = {2.0f * (float)unit, (float)unit,        2.0f * (float)unit,
                            0.4f * (float)unit, 0.6f * (float)unit, 0.4f * (float)unit};
    Open(&emitter, places, velocities, sizes, 2);
    for (int32_t i = 0; i < TRACK_STEPS; ++i)
    {
        Steps(1);
        for (uint32_t b = 0; b < 2; ++b)
        {
            const TestParticle* body = Body(b);
            memcpy(out[i].x[b], body->position, sizeof out[i].x[b]);
            memcpy(out[i].v[b], body->velocity, sizeof out[i].v[b]);
            memcpy(out[i].q[b], body->orientation, sizeof out[i].q[b]);
        }
    }
    mvfxDestroyContext(s_scene.context);
}

// Whether a scaled run is the unit run's bits, its places and velocities
// times 2^size.
static bool SameScaled(int32_t size)
{
    bool same = true;
    for (int32_t i = 0; i < TRACK_STEPS; ++i)
    {
        for (int32_t b = 0; b < 2; ++b)
        {
            for (int32_t k = 0; k < 4; ++k)
            {
                same = same && s_scaled[i].q[b][k] == s_unit[i].q[b][k];
            }
            for (int32_t k = 0; k < 3; ++k)
            {
                same = same &&
                       s_scaled[i].x[b][k] == (float)ldexp((double)s_unit[i].x[b][k], size) &&
                       s_scaled[i].v[b][k] == (float)ldexp((double)s_unit[i].v[b][k], size);
            }
        }
    }
    return same;
}

// Whether every body read is finite.
static bool AllFinite(int32_t count)
{
    bool finite = true;
    for (uint32_t b = 0; b < (uint32_t)count; ++b)
    {
        const TestParticle* body = Body(b);
        for (int32_t k = 0; k < 4; ++k)
        {
            finite = finite && isfinite(body->orientation[k]) &&
                     (k == 3 || (isfinite(body->position[k]) && isfinite(body->velocity[k])));
        }
    }
    return finite;
}

static void TestUnits(void)
{
    // A pair is solved in the lighter body's mass unit, each body in its
    // own length unit, and its turning in the smaller of their mass units
    // times their length units squared: powers of two that cancel. The
    // stack slides, twists and rests the same bits from sizes of 2^-40 to
    // 2^16 and densities of 2^-140 to 2^19, where a pair solved in the
    // particles' units had an inverse mass past binary32's range, and at
    // 2^-40 the square of a resting box's leftover speed (2^-67) fell below
    // binary32's normal range until sizes were taken in a length unit.
    static const int32_t cases[][2] = {{16, 19}, {16, -140}, {-40, 19}, {-40, -140}, {0, -140}};
    Stacked(0, 0, s_unit);
    bool same = true;
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; ++c)
    {
        Stacked(cases[c][0], cases[c][1], s_scaled);
        same = same && SameScaled(cases[c][0]);
    }
    CHECK(same, "a stack the same bits at any size and density");
    // A box 2^-40 across meeting one 8 across at 2^-40 a second, spun at 4
    // about their normal, no gravity: its mass is 2^-129 of the other's
    // and its inertia 2^-215. Positions round to 2^-24 of the large box's
    // reach, so where the small one is held is no result; that it stays
    // finite is. Without the host modules, whose check kills a body whose
    // angular velocity passes the spin cap, as the small one's does.
    static const float sizes[6] = {8, 8, 8, 0x1p-40f, 0x1p-40f, 0x1p-40f};
    static const double places[6] = {0, -4, 0, 0, 0x1p-41 * 0.99, 0};
    static const float velocities[6] = {0, 0, 0, 0, -0x1p-40f, 0};
    mvfxEmitterDef emitter = Bodies(mvfx_rigidBox, false);
    emitter.rigid.staticFriction = 0.6f;
    emitter.rigid.dynamicFriction = 0.4f;
    emitter.angularVelocity =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {0, 4, 0}, .max = {0, 4, 0}};
    OpenHosted(&emitter, places, velocities, sizes, 2, false);
    bool finite = true;
    for (int32_t i = 0; i < 30; ++i)
    {
        Steps(1);
        finite = finite && AllFinite(2);
    }
    CHECK(finite && Stats().live == 2, "a box 2^-43 of another's size meeting it stays finite");
    mvfxDestroyContext(s_scene.context);
}

static void TestShallowOverlaps(void)
{
    // Three pairs of a pile's lopsided hulls, from runs of its scene with
    // each contact's lever an ulp or a few longer or shorter, overlapping
    // by rounding alone: the origin lay just outside the faces GJK left, a
    // step's gain was 1e-18, and EPA repeated that step to its limit, a
    // search stopped, in 7 of 81 such runs. It now stops at once, with the
    // same face.
    static const float a[3][18] = {
        {0x1.980bc6p-2f, -0x1.214p-15f, -0x1.14625ap-4f, -0x1.63038ep-4f, 0x1.4a785ep-2f,
         -0x1.7aea6cp-5f, 0x1.940d3cp-2f, 0x1.3b5e32p-5f, -0x1.25b374p-5f, -0x1.032682p-4f,
         0x1.76ede6p-4f, -0x1.e35474p-3f, 0x1.6b7d74p-6f, -0x1.03p-15f, 0x1.097c7p-1f,
         -0x1.e9e72ep-4f, -0x1.9aap-16f, -0x1.0d1744p-3f},
        {0x1.a161dep-2f, -0x1.7e4ap-12f, -0x1.9fac4p-4f, -0x1.2d003cp-4f, 0x1.4a854ap-2f,
         -0x1.306cb6p-5f, 0x1.a05244p-2f, 0x1.38bb8ap-5f, -0x1.1d44a8p-4f, -0x1.1389b8p-4f,
         0x1.76ecc6p-4f, -0x1.d351f4p-3f, 0x1.5c633ep-4f, 0x1.fd6p-16f, 0x1.080f36p-1f,
         -0x1.d372b8p-4f, 0x1.2dap-15f, -0x1.e7342p-4f},
        {0x1.93be82p-2f, -0x1.4e2cp-13f, -0x1.e8c1d4p-4f, -0x1.5c1bdap-4f, 0x1.4a7b2ap-2f,
         -0x1.54d6dep-5f, 0x1.9392p-2f, 0x1.3a5daap-5f, -0x1.66419cp-4f, -0x1.57efb2p-4f,
         0x1.76e92p-4f, -0x1.dcb662p-3f, 0x1.6c92bp-4f, -0x1.98cp-16f, 0x1.0363aep-1f,
         -0x1.0594ecp-3f, -0x1.1f4p-17f, -0x1.f4e5d8p-4f},
    };
    static const float b[3][18] = {
        {0x1.333258p-1f, 0x1.526878p-2f, 0x1.7d307p-2f, 0x1.4b3706p-3f, 0x1.fd591ap-3f,
         -0x1.d24a8p-9f, 0x1.1c636cp-1f, 0x1.6866c8p-2f, 0x1.84badp-2f, 0x1.b74e94p-2f,
         0x1.eadae8p-4f, -0x1.8716b8p-5f, 0x1.ca954p-6f, -0x1.aecp-13f, 0x1.2f4e44p-1f,
         0x1.896a0ap-2f, 0x1.a18p-16f, 0x1.f5422p-6f},
        {0x1.333b3ap-1f, 0x1.1b94b4p-1f, -0x1.46f06cp-4f, 0x1.06d7d4p-2f, 0x1.aa6222p-4f,
         -0x1.c3a04p-3f, 0x1.1c7754p-1f, 0x1.185d1ap-1f, -0x1.d9bdf2p-5f, 0x1.0c034cp-1f,
         0x1.22677ep-3f, -0x1.68ea4ep-2f, 0x1.d56926p-2f, 0x1.383ebcp-4f, 0x1.a08ffcp-2f,
         0x1.2d1c86p-1f, 0x1.e2fd68p-5f, -0x1.f69aaap-3f},
        {0x1.33384p-1f, 0x1.19303ep-1f, -0x1.3ec952p-5f, 0x1.160d26p-2f, 0x1.8eb3b6p-4f,
         -0x1.a5d84p-3f, 0x1.1e2876p-1f, 0x1.12b09cp-1f, -0x1.b9d4e8p-7f, 0x1.09655p-1f,
         0x1.635116p-3f, -0x1.6f2b32p-2f, 0x1.177fdp-1f, -0x1.366p-15f, 0x1.8b1836p-2f,
         0x1.3335d8p-1f, 0x1.506d74p-4f, -0x1.169586p-2f},
    };
    bool once = true;
    for (int32_t i = 0; i < 3; ++i)
    {
        bool stopped = true;
        int32_t steps = -1;
        float distance = 0.0f;
        float normal[3];
        once = once &&
               mvfxTestConvexMeet(a[i], 6, b[i], 6, 0x1.3f2648p-7f, &stopped, &steps, &distance,
                                  normal) &&
               !stopped && steps <= 1;
    }
    CHECK(once, "hulls overlapping by rounding alone, met without a stopped search");
}

// The corners of a box of half sizes half about center, as hull points.
static void BoxPoints(const float center[3], const float half[3], float out[24])
{
    for (int32_t i = 0; i < 8; ++i)
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            out[3 * i + k] = center[k] + ((i >> k & 1) != 0 ? half[k] : -half[k]);
        }
    }
}

static void TestTouching(void)
{
    // Unit cubes touching by a face, an edge and a corner meet at distance
    // 0. GJK finds the origin on a point of their difference, or on a
    // segment, and EPA starts from the tetrahedron grown about it. Its
    // normal runs from b toward a, along a face of the contact: for the
    // face, its normal.
    static const float half[3] = {0.5f, 0.5f, 0.5f};
    static const float origin[3] = {0.0f, 0.0f, 0.0f};
    static const float places[3][3] = {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}};
    static const char* names[3] = {"cubes touching by a face met at distance 0",
                                   "cubes touching by an edge met at distance 0",
                                   "cubes touching by a corner met at distance 0"};
    float a[24];
    BoxPoints(origin, half, a);
    for (int32_t i = 0; i < 3; ++i)
    {
        float b[24];
        BoxPoints(places[i], half, b);
        bool stopped = true;
        int32_t steps = 0;
        float distance = 1.0f;
        float normal[3];
        bool met = mvfxTestConvexMeet(a, 8, b, 8, 0.01f, &stopped, &steps, &distance, normal);
        float toward =
            normal[0] * places[i][0] + normal[1] * places[i][1] + normal[2] * places[i][2];
        CHECK(met && !stopped && steps > 0 && distance == 0.0f && toward <= -1.0f &&
                  normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] == 1.0f,
              names[i]);
    }
    // Two flat squares, as hulls of no height, overlapping in the plane Y
    // 0: their difference is flat, so no tetrahedron grows in it, and they
    // meet at distance 0 along +Y, the plane's normal.
    static const float flat[3] = {0.5f, 0.0f, 0.5f};
    static const float aside[3] = {0.25f, 0.0f, 0.25f};
    float c[24];
    float d[24];
    BoxPoints(origin, flat, c);
    BoxPoints(aside, flat, d);
    bool stopped = true;
    int32_t steps = 1;
    float distance = 1.0f;
    float normal[3];
    bool met = mvfxTestConvexMeet(c, 8, d, 8, 0.01f, &stopped, &steps, &distance, normal);
    CHECK(met && !stopped && steps == 0 && distance == 0.0f && normal[0] == 0.0f &&
              normal[1] == 1.0f && normal[2] == 0.0f,
          "flat squares overlapping met at distance 0 along their normal");
}

static void TestEpaStuck(void)
{
    // A box of half sizes 1, 0.75 and 1, turned a quarter about Z in
    // binary32 (its corners an ulp off), and a flat square, a hull of no
    // width, at X -0.75 across Y 0.5 to 1 and Z -1 to -0.5. They overlap
    // by 0.25, to the rounding of the box's turned corners: the box moved
    // 0.25 along X leaves the square on its face. EPA's first step finds a
    // point in line with an edge of its horizon, whose face would have no
    // area; the face beyond that edge goes too, and the search goes on to
    // the depth. A step left half added read a face that was gone: a depth
    // of 1.75 along +Y.
    static const float box[24] = {
        0x1.fffffcp-1f, -0x1.800002p-1f, -0x1p+0f, 0x1p+0f,         0x1.7ffffcp-1f, -0x1p+0f,
        -0x1p+0f,       -0x1.7ffffcp-1f, -0x1p+0f, -0x1.fffffcp-1f, 0x1.800002p-1f, -0x1p+0f,
        0x1.fffffcp-1f, -0x1.800002p-1f, 0x1p+0f,  0x1p+0f,         0x1.7ffffcp-1f, 0x1p+0f,
        -0x1p+0f,       -0x1.7ffffcp-1f, 0x1p+0f,  -0x1.fffffcp-1f, 0x1.800002p-1f, 0x1p+0f};
    static const float square[12] = {-0.75f, 1.0f, -1.0f, -0.75f, 1.0f, -0.5f,
                                     -0.75f, 0.5f, -1.0f, -0.75f, 0.5f, -0.5f};
    bool stopped = true;
    int32_t steps = -1;
    float distance = 1.0f;
    float normal[3];
    bool met = mvfxTestConvexMeet(box, 8, square, 4, 0.01f, &stopped, &steps, &distance, normal);
    CHECK(met && !stopped && fabsf(distance + 0.25f) <= 1e-6f && normal[0] == 1.0f &&
              fabsf(normal[1]) <= 1e-7f && normal[2] == 0.0f,
          "a flat square in a box met at their depth, 0.25 along +X");
}

static void TestTouchingInLine(void)
{
    // Flat rectangles, as hulls of a box's corners (mvfxBoxPolytope's,
    // of a box of no size along one axis), turned by eighth turns so that
    // they lie in one plane and touch along an edge, overlapping by the
    // rounding of their turned corners. Three points of GJK's simplex
    // fall in line there, to rounding: a triangle of no area, whose
    // regions kept a corner 0.35 from the origin though its edge held the
    // origin within 3e-8, and the search ended apart from that corner,
    // not met at a margin of 0.01. They meet at a distance within
    // rounding of 0.
    static const float a0[24] = {
        0x1.0f8768p+0, -0x1.0f876ap+0, -0x1p-1, -0x1.0f8768p+0, 0x1.0f876ap+0, -0x1p-1,
        0x1.0f8768p+0, -0x1.0f876ap+0, -0x1p-1, -0x1.0f8768p+0, 0x1.0f876ap+0, -0x1p-1,
        0x1.0f8768p+0, -0x1.0f876ap+0, 0x1p-1,  -0x1.0f8768p+0, 0x1.0f876ap+0, 0x1p-1,
        0x1.0f8768p+0, -0x1.0f876ap+0, 0x1p-1,  -0x1.0f8768p+0, 0x1.0f876ap+0, 0x1p-1};
    static const float b0[24] = {
        0x1.4f876ap+0,  -0x1.4f876ep+0, -0x1p-1, 0x1.4f876ap+0,  -0x1.4f876ep+0, -0x1p-1,
        -0x1.9f0ed4p-1, 0x1.9f0edcp-1,  -0x1p-1, -0x1.9f0ed4p-1, 0x1.9f0edcp-1,  -0x1p-1,
        0x1.4f876ap+0,  -0x1.4f876ep+0, 0x1p+0,  0x1.4f876ap+0,  -0x1.4f876ep+0, 0x1p+0,
        -0x1.9f0ed4p-1, 0x1.9f0edcp-1,  0x1p+0,  -0x1.9f0ed4p-1, 0x1.9f0edcp-1,  0x1p+0};
    static const float a1[24] = {
        -0x1.0f876ep-1, -0x1.4p+0, 0x1.0f876ap-1, 0x1.0f876ep-1, -0x1.4p+0, -0x1.0f876ap-1,
        -0x1.0f876ep-1, 0x1.4p+0,  0x1.0f876ap-1, 0x1.0f876ep-1, 0x1.4p+0,  -0x1.0f876ap-1,
        -0x1.0f876ep-1, -0x1.4p+0, 0x1.0f876ap-1, 0x1.0f876ep-1, -0x1.4p+0, -0x1.0f876ap-1,
        -0x1.0f876ep-1, 0x1.4p+0,  0x1.0f876ap-1, 0x1.0f876ep-1, 0x1.4p+0,  -0x1.0f876ap-1};
    static const float b1[24] = {
        -0x1.9f0ed4p-1, -0x1.4p+0, 0x1.9f0edp-1,   -0x1.9f0ed4p-1, -0x1.4p+0, 0x1.9f0edp-1,
        -0x1.9f0ed4p-1, -0x1.8p-1, 0x1.9f0edp-1,   -0x1.9f0ed4p-1, -0x1.8p-1, 0x1.9f0edp-1,
        0x1.4f876ap+0,  -0x1.4p+0, -0x1.4f8768p+0, 0x1.4f876ap+0,  -0x1.4p+0, -0x1.4f8768p+0,
        0x1.4f876ap+0,  -0x1.8p-1, -0x1.4f8768p+0, 0x1.4f876ap+0,  -0x1.8p-1, -0x1.4f8768p+0};
    static const float a2[24] = {
        0x1.c48c5cp-1,  -0x1.c48c62p-1, -0x1.8p-1, 0x1.c48c5cp-1,  -0x1.c48c62p-1, -0x1.8p-1,
        -0x1.c48c5cp-1, 0x1.c48c62p-1,  -0x1.8p-1, -0x1.c48c5cp-1, 0x1.c48c62p-1,  -0x1.8p-1,
        0x1.c48c5cp-1,  -0x1.c48c62p-1, 0x1.8p-1,  0x1.c48c5cp-1,  -0x1.c48c62p-1, 0x1.8p-1,
        -0x1.c48c5cp-1, 0x1.c48c62p-1,  0x1.8p-1,  -0x1.c48c5cp-1, 0x1.c48c62p-1,  0x1.8p-1};
    static const float b2[24] = {
        0x1.9f0edp-1, -0x1.9f0ed4p-1, -0x1.8p-1, -0x1.4f8768p+0, 0x1.4f876ap+0, -0x1.8p-1,
        0x1.9f0edp-1, -0x1.9f0ed4p-1, -0x1.8p-1, -0x1.4f8768p+0, 0x1.4f876ap+0, -0x1.8p-1,
        0x1.9f0edp-1, -0x1.9f0ed4p-1, 0x1p-2,    -0x1.4f8768p+0, 0x1.4f876ap+0, 0x1p-2,
        0x1.9f0edp-1, -0x1.9f0ed4p-1, 0x1p-2,    -0x1.4f8768p+0, 0x1.4f876ap+0, 0x1p-2};
    const float* const a[3] = {a0, a1, a2};
    const float* const b[3] = {b0, b1, b2};
    bool touching = true;
    for (int32_t i = 0; i < 3; ++i)
    {
        bool stopped = true;
        int32_t steps = -1;
        float distance = 1.0f;
        float normal[3];
        bool met = mvfxTestConvexMeet(a[i], 8, b[i], 8, 0.01f, &stopped, &steps, &distance, normal);
        touching = touching && met && !stopped && fabsf(distance) <= 1e-6f;
    }
    CHECK(touching, "rectangles touching along an edge in one plane met at distance 0");
}

// A box's corners: half sizes about center, turned by unit quaternion q.
static void TurnedBox(const float center[3], const float half[3], const float q[4], float out[24])
{
    for (int32_t i = 0; i < 8; ++i)
    {
        float c[3];
        for (int32_t k = 0; k < 3; ++k)
        {
            c[k] = (i >> k & 1) != 0 ? half[k] : -half[k];
        }
        // v + 2 w (u x v) + 2 u x (u x v), u the quaternion's vector part.
        float t[3] = {2.0f * (q[1] * c[2] - q[2] * c[1]), 2.0f * (q[2] * c[0] - q[0] * c[2]),
                      2.0f * (q[0] * c[1] - q[1] * c[0])};
        float r[3] = {c[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]),
                      c[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]),
                      c[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0])};
        for (int32_t k = 0; k < 3; ++k)
        {
            out[3 * i + k] = center[k] + r[k];
        }
    }
}

// A box's axes in binary64 from its quaternion, as rows.
static void BoxAxes(const float qf[4], double m[3][3])
{
    double x = (double)qf[0];
    double y = (double)qf[1];
    double z = (double)qf[2];
    double w = (double)qf[3];
    double n = sqrt(x * x + y * y + z * z + w * w);
    x /= n;
    y /= n;
    z /= n;
    w /= n;
    const double rows[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                               {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                               {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
    memcpy(m, rows, sizeof rows);
}

static void SpanAlong(const float* points, const double d[3], double* low, double* high)
{
    *low = (double)INFINITY;
    *high = -(double)INFINITY;
    for (int32_t i = 0; i < 8; ++i)
    {
        double t = d[0] * (double)points[3 * i] + d[1] * (double)points[3 * i + 1] +
                   d[2] * (double)points[3 * i + 2];
        *low = fmin(*low, t);
        *high = fmax(*high, t);
    }
}

// How deep boxes a and b overlap by the separating axes (each box's
// three, and the nine across an axis of each), and the normal from b
// toward a that parts them by it: the least of the axes' overlaps, each
// both ways. In unique, whether every other way not along the normal is
// 1e-3 deeper.
static double SeparatingDepth(const float* a, const float qa[4], const float* b, const float qb[4],
                              double normal[3], bool* unique)
{
    double ma[3][3];
    double mb[3][3];
    double axes[15][3];
    int32_t count = 0;
    BoxAxes(qa, ma);
    BoxAxes(qb, mb);
    for (int32_t i = 0; i < 3; ++i)
    {
        memcpy(axes[count++], ma[i], sizeof ma[i]);
        memcpy(axes[count++], mb[i], sizeof mb[i]);
    }
    for (int32_t i = 0; i < 3; ++i)
    {
        for (int32_t j = 0; j < 3; ++j)
        {
            double c[3] = {ma[i][1] * mb[j][2] - ma[i][2] * mb[j][1],
                           ma[i][2] * mb[j][0] - ma[i][0] * mb[j][2],
                           ma[i][0] * mb[j][1] - ma[i][1] * mb[j][0]};
            double length = sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
            if (length >= 1e-6)
            {
                for (int32_t k = 0; k < 3; ++k)
                {
                    axes[count][k] = c[k] / length;
                }
                ++count;
            }
        }
    }
    // Each way: its depth (a moved that far against the normal parts
    // them) and the normal.
    double ways[30][4];
    for (int32_t i = 0; i < count; ++i)
    {
        double lowA;
        double highA;
        double lowB;
        double highB;
        SpanAlong(a, axes[i], &lowA, &highA);
        SpanAlong(b, axes[i], &lowB, &highB);
        ways[2 * i][0] = highA - lowB;
        ways[2 * i + 1][0] = highB - lowA;
        for (int32_t k = 0; k < 3; ++k)
        {
            ways[2 * i][1 + k] = -axes[i][k];
            ways[2 * i + 1][1 + k] = axes[i][k];
        }
    }
    int32_t least = 0;
    for (int32_t i = 1; i < 2 * count; ++i)
    {
        least = ways[i][0] < ways[least][0] ? i : least;
    }
    double next = (double)INFINITY;
    for (int32_t i = 0; i < 2 * count; ++i)
    {
        double along =
            ways[i][1] * ways[least][1] + ways[i][2] * ways[least][2] + ways[i][3] * ways[least][3];
        next = along < 0.999 ? fmin(next, ways[i][0]) : next;
    }
    memcpy(normal, &ways[least][1], 3 * sizeof(double));
    *unique = next - ways[least][0] > 1e-3;
    return ways[least][0];
}

static uint32_t s_draws = 0x2545F491u;

static uint32_t Draw(void)
{
    s_draws ^= s_draws << 13u;
    s_draws ^= s_draws >> 17u;
    s_draws ^= s_draws << 5u;
    return s_draws;
}

static float Unit(void)
{
    return (float)(Draw() >> 8u) * 0x1p-24f;
}

// A turn: none, a whole number of eighths about an axis, or any.
static void DrawTurn(bool gridded, float q[4])
{
    int32_t kind = (int32_t)(Draw() % (gridded ? 2u : 3u));
    q[0] = 0.0f;
    q[1] = 0.0f;
    q[2] = 0.0f;
    q[3] = 1.0f;
    if (kind == 1)
    {
        double half = (double)(1 + Draw() % 7u) * 0.39269908169872414;
        int32_t axis = (int32_t)(Draw() % 3u);
        q[axis] = (float)sin(half);
        q[3] = (float)cos(half);
    }
    else if (kind == 2)
    {
        double v[4];
        double length = 0.0;
        for (int32_t k = 0; k < 4; ++k)
        {
            v[k] = (double)Unit() * 2.0 - 1.0 + 1e-3;
            length += v[k] * v[k];
        }
        for (int32_t k = 0; k < 4; ++k)
        {
            q[k] = (float)(v[k] / sqrt(length));
        }
    }
}

// An EPA polytope's reach (its farthest point from the origin) and its
// faces' outward unit normals.
static double Shape(const double points[][3], int32_t pointCount, const uint8_t faces[][3],
                    int32_t faceCount, double normals[][3])
{
    double reach = 0.0;
    for (int32_t i = 0; i < pointCount; ++i)
    {
        reach = fmax(reach, sqrt(points[i][0] * points[i][0] + points[i][1] * points[i][1] +
                                 points[i][2] * points[i][2]));
    }
    for (int32_t f = 0; f < faceCount; ++f)
    {
        const double* p = points[faces[f][0]];
        const double* q = points[faces[f][1]];
        const double* r = points[faces[f][2]];
        double u[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]};
        double v[3] = {r[0] - p[0], r[1] - p[1], r[2] - p[2]};
        double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                       u[0] * v[1] - u[1] * v[0]};
        double length = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int32_t k = 0; k < 3; ++k)
        {
            normals[f][k] = n[k] / length;
        }
    }
    return reach;
}

// Whether two faces across an edge of an EPA polytope lie folded onto
// each other: one's third point on the other's plane (within 1e-9 of the
// reach), their normals opposed (over 120 degrees apart). A convex
// polytope has none; two faces in one plane have the same normal.
static bool AnyFold(const double points[][3], const uint8_t faces[][3], int32_t faceCount,
                    const double normals[][3], double reach)
{
    for (int32_t f = 0; f < faceCount; ++f)
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            uint8_t from = faces[f][k];
            uint8_t to = faces[f][(k + 1) % 3];
            const double* third = points[faces[f][(k + 2) % 3]];
            for (int32_t g = 0; g < faceCount; ++g)
            {
                for (int32_t m = 0; m < 3; ++m)
                {
                    if (faces[g][m] != to || faces[g][(m + 1) % 3] != from)
                    {
                        continue;
                    }
                    const double* on = points[faces[g][0]];
                    const double* n = normals[g];
                    double off = n[0] * (third[0] - on[0]) + n[1] * (third[1] - on[1]) +
                                 n[2] * (third[2] - on[2]);
                    double along =
                        n[0] * normals[f][0] + n[1] * normals[f][1] + n[2] * normals[f][2];
                    if (fabs(off) <= 1e-9 * reach && along < -0.5)
                    {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

// Whether a point of an EPA polytope lies in front of one of its faces by
// more than 1e-6 of the reach. A convex polytope has none, and only its
// nearest face bounds the depth. The polytope's points are differences of
// binary32 corners, so three of them can lie in line to that rounding: a
// face of them is a sliver whose normal the rounding sets, and a point
// can lie in front of it by that much (at most 1.9e-7 of the reach over a
// million pairs of boxes turned by eighth turns on a grid of quarters).
static bool AnyInFront(const double points[][3], int32_t pointCount, const uint8_t faces[][3],
                       int32_t faceCount, const double normals[][3], double reach)
{
    for (int32_t f = 0; f < faceCount; ++f)
    {
        const double* on = points[faces[f][0]];
        const double* n = normals[f];
        for (int32_t i = 0; i < pointCount; ++i)
        {
            const double* w = points[i];
            if (n[0] * (w[0] - on[0]) + n[1] * (w[1] - on[1]) + n[2] * (w[2] - on[2]) >
                1e-6 * reach)
            {
                return true;
            }
        }
    }
    return false;
}

static void TestEpaAgainstAxes(void)
{
    // Pairs of boxes, as hulls of their corners, three quarters of them
    // flat (of no size along one axis, or two), half of them on a grid of
    // quarters turned by eighth turns, so that faces line up and points
    // fall in line with edges; the other half anywhere, turned any way.
    // Where they overlap by more than rounding, or the search says they
    // overlap, its depth is the separating axes' within 1e-4 of 1 plus it,
    // and where one way is least by 1e-3 its normal is that way's (a
    // search stopped at its cap too: 2 overlapping by rounding alone).
    // Wherever EPA runs, its polytope after each step has no face folded
    // back onto the face across an edge, and no point in front of a face
    // past its points' rounding.
    int32_t judged = 0;
    int32_t wrong = 0;
    int32_t folds = 0;
    int32_t inFront = 0;
    for (int32_t n = 0; n < 100000; ++n)
    {
        bool gridded = n % 2 == 0;
        float ha[3];
        float hb[3];
        float cb[3];
        const float ca[3] = {0.0f, 0.0f, 0.0f};
        for (int32_t k = 0; k < 3; ++k)
        {
            ha[k] = gridded ? (float)(1 + Draw() % 6u) * 0.25f : 0.1f + Unit();
            hb[k] = gridded ? (float)(1 + Draw() % 6u) * 0.25f : 0.1f + Unit();
            cb[k] = gridded ? (float)((int32_t)(Draw() % 13u) - 6) * 0.25f : 3.0f * Unit() - 1.5f;
        }
        // Flat: b along one axis, then a too, then b along two.
        uint32_t flat = Draw() % 4u;
        uint32_t first = Draw() % 3u;
        uint32_t second = Draw() % 3u;
        uint32_t third = Draw() % 3u;
        hb[first] = flat >= 1u ? 0.0f : hb[first];
        ha[second] = flat >= 2u ? 0.0f : ha[second];
        hb[third] = flat == 3u ? 0.0f : hb[third];
        float qa[4];
        float qb[4];
        DrawTurn(gridded, qa);
        DrawTurn(gridded, qb);
        float a[24];
        float b[24];
        TurnedBox(ca, ha, qa, a);
        TurnedBox(cb, hb, qb, b);
        double expected[3];
        bool unique = false;
        double depth = SeparatingDepth(a, qa, b, qb, expected, &unique);
        bool stopped = true;
        int32_t steps = 0;
        float distance = 0.0f;
        float normal[3] = {0.0f, 0.0f, 0.0f};
        bool met = mvfxTestConvexMeet(a, 8, b, 8, 0.01f, &stopped, &steps, &distance, normal);
        // EPA's polytope after each step it took: no face folded.
        for (int32_t k = 1; met && k <= steps; ++k)
        {
            double points[MVFX_TEST_EPA_POINTS][3];
            _Alignas(16) uint8_t faces[MVFX_TEST_EPA_FACES][3];
            int32_t pointCount = 0;
            int32_t faceCount = mvfxTestEpaPolytope(a, 8, b, 8, k, points, &pointCount, faces);
            double normals[MVFX_TEST_EPA_FACES][3];
            double reach = Shape(points, pointCount, faces, faceCount, normals);
            folds += AnyFold(points, faces, faceCount, normals, reach) ? 1 : 0;
            inFront += AnyInFront(points, pointCount, faces, faceCount, normals, reach) ? 1 : 0;
        }
        if (!(depth > 1e-6) && !(met && distance < 0.0f))
        {
            continue;
        }
        ++judged;
        double along = expected[0] * (double)normal[0] + expected[1] * (double)normal[1] +
                       expected[2] * (double)normal[2];
        bool right = met && fabs(-(double)distance - depth) <= 1e-4 * (1.0 + depth) &&
                     (!unique || along >= 0.999);
        wrong += right ? 0 : 1;
    }
    CHECK(judged >= 25000, "box pairs overlapping");
    CHECK(wrong == 0, "every overlap found at the separating axes' depth and normal");
    CHECK(folds == 0, "no face EPA adds folded back onto the face across its edge");
    CHECK(inFront == 0, "no point of EPA's polytope in front of a face of it");
}

int main(void)
{
    TestHeadOn();
    TestMasses();
    TestThrough();
    TestStack();
    TestOneLarge();
    TestLandings();
    TestPairsFound();
    TestCandidatesCapped();
    TestLayoutFree();
    TestNarrowOnWide();
    TestCapsules();
    TestDropped();
    TestSliding();
    TestPile();
    TestShallowOverlaps();
    TestTouching();
    TestEpaStuck();
    TestEpaAgainstAxes();
    TestTouchingInLine();
    TestPoolAndStrikes();
    TestUnits();
    return s_failures == 0 ? 0 : 1;
}
