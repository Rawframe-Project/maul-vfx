// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// More rigid bodies on one than its pairs find colours for
// (src/rigid_colour.h), the pairs without one solved with shares of the
// masses: small spheres striking a large one give it the momentum they
// lose; boxes dropped on a large box stop on it; and boxes born at one
// place come apart without more energy than they began with.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/instance.h"

#include <math.h>

enum
{
    SMALL = 200,
    ALL = SMALL + 1
};

static mvfxContext* s_context;
static mvfxInstanceId s_instance;
static TestParticle s_bodies[ALL];

static const mvfxCollider s_ground = {.kind = mvfx_colliderPlane, .normal = {0, 1, 0}};

// Bodies of a shape spawned at places, of sizes and with velocities (3
// each a body), meeting each other and, with gravity, the ground; four
// substeps, density 1.
static void Open(mvfxRigidShape shape, bool gravity, const double* places, const float* velocities,
                 const float* sizes, int32_t count)
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &s_context) == mvfx_success, "context");
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.capacity = ALL;
    emitter.hostSpawnCapacity = ALL;
    emitter.lifetime = mvfxMakeRangeSource(1000.0f, 1000.0f);
    emitter.motion.gravity[1] = gravity ? -9.81f : 0.0f;
    emitter.size = (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1}, .max = {1, 1, 1}};
    emitter.collision.enable = true;
    emitter.colliders = gravity ? &s_ground : NULL;
    emitter.colliderCount = gravity ? 1 : 0;
    emitter.rigid = (mvfxRigidDef){.enable = true,
                                   .shape = shape,
                                   .density = 1.0f,
                                   .substeps = 4,
                                   .staticFriction = 0.6f,
                                   .dynamicFriction = 0.5f,
                                   .maxBodyContacts = 32};
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = &emitter;
    def.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(s_context, &def, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    CHECK(mvfxCreateInstance(s_context, &instanceDef, &s_instance) == mvfx_success, "instance");
    const mvfxSpawnRequest request = {
        .count = count, .positions = places, .velocities = velocities, .sizes = sizes};
    CHECK(mvfxInstance_Spawn(s_context, s_instance, 0, &request) == mvfx_success, "spawned");
}

// Steps once and reads the bodies; how many there are.
static int32_t Step(void)
{
    CHECK(mvfxContext_StepTicks(s_context, MVFX_TICKS_PER_SECOND / 60) == mvfx_success, "step");
    return ReadParticles(s_context, s_instance, 0, s_bodies, ALL);
}

// A place or a size of three equal parts, the i'th body's.
static void SetSize(float* sizes, int32_t i, float size)
{
    for (int32_t k = 0; k < 3; ++k)
    {
        sizes[3 * i + k] = size;
    }
}

static void TestMomentum(void)
{
    // Two hundred spheres of radius 0.1, spread by the golden angle over a
    // cap of a sphere of radius 2 and just off it, strike it at once at 3
    // downward: 200 pairs share it. Nothing else acts, so the momentum
    // stays what the small ones brought, and the large one takes some.
    static double places[3 * ALL];
    static float velocities[3 * ALL];
    static float sizes[3 * ALL];
    double brought = 0.0;
    for (int32_t i = 0; i < SMALL; ++i)
    {
        double y = 1.0 - 0.6 * ((double)i + 0.5) / SMALL;
        double r = sqrt(1.0 - y * y);
        double turn = 2.399963229728653 * (double)i;
        places[3 * i] = 2.101 * r * cos(turn);
        places[3 * i + 1] = 2.101 * y;
        places[3 * i + 2] = 2.101 * r * sin(turn);
        velocities[3 * i + 1] = -3.0f;
        SetSize(sizes, i, 0.2f);
        brought += -3.0 * 0.2 * 0.2 * 0.2;
    }
    SetSize(sizes, SMALL, 4.0f);
    Open(mvfx_rigidSphere, false, places, velocities, sizes, ALL);
    double momentum[3] = {0.0, 0.0, 0.0};
    double taken = 0.0;
    for (int32_t s = 0; s < 30; ++s)
    {
        int32_t count = Step();
        CHECK(count == ALL, "every body lives");
        momentum[0] = momentum[1] = momentum[2] = 0.0;
        for (int32_t i = 0; i < count; ++i)
        {
            double size = (double)s_bodies[i].size[0];
            for (int32_t k = 0; k < 3; ++k)
            {
                momentum[k] += size * size * size * (double)s_bodies[i].velocity[k];
            }
            taken = size > 1.0 ? size * size * size * (double)s_bodies[i].velocity[1] : taken;
        }
    }
    CHECK(fabs(momentum[0]) <= 1e-3 && fabs(momentum[1] - brought) <= 1e-3 &&
              fabs(momentum[2]) <= 1e-3 && taken < 0.5 * brought,
          "two hundred spheres' momentum shared with the one they strike");
    mvfxDestroyContext(s_context);
}

static void TestLoad(void)
{
    // Two hundred boxes of 0.1, 0.25 apart, dropped half a metre onto a
    // box of 4: each stops on it, none more than a millimetre inside.
    static double places[3 * ALL];
    static float still[3 * ALL];
    static float sizes[3 * ALL];
    for (int32_t i = 0; i < SMALL; ++i)
    {
        places[3 * i] = 0.25 * (double)(i % 15) - 1.75;
        places[3 * i + 1] = 4.55;
        places[3 * i + 2] = 0.25 * (double)(i / 15) - 1.75;
        SetSize(sizes, i, 0.1f);
    }
    places[3 * SMALL + 1] = 2.0;
    SetSize(sizes, SMALL, 4.0f);
    Open(mvfx_rigidBox, true, places, still, sizes, ALL);
    float deepest = 0.0f;
    float fastest = 0.0f;
    for (int32_t s = 0; s < 90; ++s)
    {
        int32_t count = Step();
        fastest = 0.0f;
        for (int32_t i = 0; i < count; ++i)
        {
            const float* v = s_bodies[i].velocity;
            fastest = fmaxf(fastest, sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
            if (s_bodies[i].size[0] < 1.0f)
            {
                deepest = fmaxf(deepest, 4.05f - s_bodies[i].position[1]);
            }
        }
    }
    printf("on a large box: %.5f deep, %.5f fast at the end\n", (double)deepest, (double)fastest);
    CHECK(deepest <= 0.001f && fastest <= 0.05f, "two hundred boxes stopped on one");
    mvfxDestroyContext(s_context);
}

static void TestBornTogether(void)
{
    // Two hundred boxes of 0.2 born within 0.02 of one place, free of
    // gravity: pushed apart, they may take only the speed the solve of a
    // depth gives (with colours without a bound, 0.066 a body at most when
    // measured). With what the shares' passes left of the depth turned into
    // speed, they flew off with several times the energy.
    static double places[3 * SMALL];
    static float still[3 * SMALL];
    static float sizes[3 * SMALL];
    for (int32_t i = 0; i < SMALL; ++i)
    {
        places[3 * i] = 0.004 * (double)(i % 6) - 0.01;
        places[3 * i + 1] = 0.004 * (double)(i / 6 % 6) - 0.01;
        places[3 * i + 2] = 0.004 * (double)(i / 36) - 0.01;
        SetSize(sizes, i, 0.2f);
    }
    Open(mvfx_rigidBox, false, places, still, sizes, SMALL);
    double most = 0.0;
    for (int32_t s = 0; s < 60; ++s)
    {
        int32_t count = Step();
        double energy = 0.0;
        for (int32_t i = 0; i < count; ++i)
        {
            const float* v = s_bodies[i].velocity;
            energy += 0.5 * (double)(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) / count;
        }
        most = energy > most ? energy : most;
    }
    printf("born together: %.4f of energy a unit of mass at most\n", most);
    CHECK(most <= 1.0, "boxes born at one place come apart gently");
    mvfxDestroyContext(s_context);
}

int main(void)
{
    TestMomentum();
    TestLoad();
    TestBornTogether();
    return s_failures == 0 ? 0 : 1;
}
