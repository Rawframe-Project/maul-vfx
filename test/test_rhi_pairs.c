// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Rigid particles meeting each other on a real device (lavapipe on CI)
// beside the CPU path, compared after every step (rhi_harness.h), the
// emitter's substeps in one workgroup: spheres and boxes thrown down on a
// floor, meeting it and each other, their pairs' contacts coloured as the
// core's and solved colour by colour, their pair strikes' events; bodies
// ending within the run (pairs' priorities of the bodies' ranks); boxes of
// sizes apart (the pair grid's levels); a pool too small for them, its
// contacts past the room dropped and counted; a burst overlapping at one
// place, each body meeting at most the candidates' cap; more bodies than one
// dispatch finds the pairs of; more on one body than there are colours;
// capsules by their cores and
// hulls as polytopes; sleeping by islands and waking by touch; spheres,
// capsules and boxes meeting each other with the scene at 2^-40 and
// density 1e-30, in the lighter body's units.
// Skips (77) without an adapter, unless MVFX_RHI_REQUIRED is set.

#include "rhi_apart.h"
#include "rhi_harness.h"
#include "rhi_pair_budgets.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

// Boxes and capsules part by chance all the same once they lie on each
// other: over 40 steps a run with its places shaken (tools/pair_budgets.py)
// parts up to 69 of 120. So they run PILE_STEPS, where the most is 1, or a
// good third of them with sizes far apart. Four faults put into the CPU path
// on purpose show what the bounds tell there: a contact left out each
// substep, one pair in 16 not found, the pairs' dynamic friction a twentieth
// low and the passes in the wrong order part 31 bodies at least in each of
// these scenes.
#define PILE_STEPS 15

// Sprites as rigid bodies of a shape thrown down on a floor, sizes
// unequal along the axes it sets, random orientations and angular velocities,
// four substeps, meeting each other with body contacts a body each. A
// pile's friction holds or lets go by its loads, so a body's difference
// within the tolerance parts the bodies about it: the CPU path against
// itself, places moved by 2e-6 of themselves each step, parts 183 of 420
// boxes in 40 steps where the GPU parts 204. Fewer bodies (150 a second)
// keep the piles small, and spheres' bounds tight.
static mvfxEmitterDef Thrown(mvfxRigidShape shape, const mvfxCollider* floor,
                             int32_t maxBodyContacts)
{
    mvfxEmitterDef emitter = Sprite();
    emitter.size = (mvfxVectorSource){
        .kind = mvfx_sourceRange, .min = {0.1f, 0.3f, 0.2f}, .max = {0.2f, 0.5f, 0.3f}};
    // A sphere's Y and Z and a capsule's Z are its X (mvfxRigidShape).
    for (int32_t k = shape == mvfx_rigidSphere ? 1 : 2; shape <= mvfx_rigidCapsule && k < 3; ++k)
    {
        emitter.size.min[k] = emitter.size.min[0];
        emitter.size.max[k] = emitter.size.max[0];
    }
    emitter.orientationMode = mvfx_orientationRandom;
    emitter.angularVelocity =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {-20, -20, -20}, .max = {20, 20, 20}};
    emitter.motion.angularDrag = 0.3f;
    emitter.rate = 150.0f;
    emitter.lifetime = mvfxMakeRangeSource(0.8f, 1.2f);
    emitter.velocity.direction[1] = -1.0f;
    emitter.colliders = floor;
    emitter.colliderCount = 1;
    emitter.collision = (mvfxCollision){.enable = true};
    emitter.rigid = (mvfxRigidDef){.enable = true,
                                   .shape = shape,
                                   .density = 500.0f,
                                   .substeps = 4,
                                   .restitution = 0.4f,
                                   .staticFriction = 0.5f,
                                   .dynamicFriction = 0.4f,
                                   .maxBodyContacts = maxBodyContacts};
    emitter.events = mvfx_eventMaskBirth | mvfx_eventMaskDeath | mvfx_eventMaskCollision;
    emitter.eventCapacity = 4096;
    return emitter;
}

// A lopsided hull: a wedge with a spike, and its mesh.
static const float s_lopsided[21] = {0,    0, 0,    1, 0, 0,    0, 0.6f, 0,    0,   0,
                                     0.3f, 1, 0.1f, 0, 0, 0.4f, 0, 0.7f, 0.8f, 1.1f};
static const mvfxMeshDef s_hull = {
    .cookie = MVFX_MESH_DEF_COOKIE, .positions = s_lopsided, .vertexCount = 7};

static const mvfxCollider s_floor = {
    .kind = mvfx_colliderPlane, .center = {0, -0.7f, 0}, .normal = {0, 1, 0.2f}};
static const mvfxCollider s_level = {
    .kind = mvfx_colliderPlane, .center = {0, -0.7f, 0}, .normal = {0, 1, 0}};

// A scene's bound on the bodies apart (rhi_pair_budgets.h), 0 for one
// it does not list.
static int32_t BoundOf(const char* what)
{
    for (size_t i = 0; i < sizeof s_pairBudgets / sizeof s_pairBudgets[0]; ++i)
    {
        if (strcmp(s_pairBudgets[i].scene, what) == 0)
        {
            return s_pairBudgets[i].mostApart;
        }
    }
    return 0;
}

// Compares bodies a step at a time from the same state (rhi_harness.h's
// adopting): a body near the floor or another body may go apart, at most
// the scene's bound. The bounds bound chaotic divergence under
// perturbation, not a correctness count: tools/pair_budgets.py derives
// them, and is run again when the arithmetic changes. Its margin, times 1.5
// plus 4, holds for the runs it has: each one's count lies within the bound
// that the others give, or the tool writes nothing.
static void Met(Gpu* gpu, mvfxGpu* kernels, const Run* scene, const char* what)
{
    Run run = *scene;
    run.mostApart = BoundOf(what);
    CHECK(run.mostApart > 0, "a scene's bound on the bodies apart");
    run.emitterCount = 1;
    run.colliding = true;
    run.adopting = true;
    run.tolerance = 1e-3f;
    Compare(gpu, kernels, &run, what);
}

static void TestMeeting(Gpu* gpu, mvfxGpu* kernels)
{
    mvfxEmitterDef emitter = Thrown(mvfx_rigidSphere, &s_floor, 8);
    Met(gpu, kernels, &(Run){.emitters = &emitter}, "spheres meeting the floor and each other");
    emitter = Thrown(mvfx_rigidBox, &s_floor, 8);
    Met(gpu, kernels, &(Run){.steps = PILE_STEPS, .least = 50, .emitters = &emitter},
        "boxes meeting the floor and each other");
    // Living a third to two thirds of a second, bodies end within the run:
    // a pair's priority is of the bodies' ranks among those the step moves.
    emitter = Thrown(mvfx_rigidSphere, &s_floor, 8);
    emitter.lifetime = mvfxMakeRangeSource(0.3f, 0.6f);
    Met(gpu, kernels, &(Run){.least = 50, .emitters = &emitter},
        "spheres meeting each other, some ending within the run");
    // Sizes from 0.1 to 1: the pair grid has levels. Masses up to 500
    // times one another's part more bodies (the CPU path against itself,
    // each body's size moved by a binary32 unit each step, parts 12). With
    // room for all their contacts: this scene is about sizes, and at 8 a
    // body the pool overflowed in one step of it and left a pile less
    // steady (on an RTX 5080 with Direct3D 12, over 33 runs shaken as
    // tools/pair_budgets.py does, up to 21 apart, and 9 with room).
    emitter = Thrown(mvfx_rigidBox, &s_floor, 16);
    emitter.size = (mvfxVectorSource){
        .kind = mvfx_sourceRange, .min = {0.1f, 0.1f, 0.1f}, .max = {1.0f, 0.6f, 0.8f}};
    // One contact that lets go moves a whole heap, and how near a heap is to
    // that hangs on the seed: shaken, one seed's 54 bodies may part none or
    // more than half. So the bound is on the bodies of eight seeds together,
    // and the four faults above part all but 2 of the 432 at least.
    int32_t apart = 0;
    for (uint32_t seed = 1; seed <= 8; ++seed)
    {
        Met(gpu, kernels,
            &(Run){.steps = PILE_STEPS,
                   .least = 50,
                   .emitters = &emitter,
                   .seed = seed,
                   .apartBefore = apart},
            "boxes of sizes apart meeting each other");
        apart += ApartCount();
    }
    // Capsules by their cores (the CPU path against itself, sizes moved
    // by a binary32 unit each step, parts 17).
    emitter = Thrown(mvfx_rigidCapsule, &s_floor, 8);
    Met(gpu, kernels, &(Run){.steps = PILE_STEPS, .least = 50, .emitters = &emitter},
        "capsules meeting the floor and each other");
    // Hulls as polytopes, over the first 8 steps: a hull's face against
    // another's turns on rounding, so shaken runs part 11 over 15 steps and
    // none over 8, where the least of the four faults parts 10.
    emitter = Thrown(mvfx_rigidHull, &s_floor, 8);
    Met(gpu, kernels, &(Run){.steps = 8, .least = 30, .emitters = &emitter, .mesh = &s_hull},
        "hulls meeting the floor and each other");
    // Turned at a rate falling over life from 2 to -1: they meet as they
    // turn.
    static const mvfxCurveKey falling[2] = {
        {.time = 0, .value = 2.0f, .interpolation = mvfx_interpolationLinear},
        {.time = 1, .value = -1.0f, .interpolation = mvfx_interpolationLinear}};
    emitter = Thrown(mvfx_rigidSphere, &s_floor, 8);
    emitter.overLife.rotation = (mvfxRotationOverLife){
        .enable = true, .scale = {.value = 1.0f, .curve = {.keys = falling, .keyCount = 2}}};
    Met(gpu, kernels, &(Run){.emitters = &emitter},
        "spheres meeting each other, turned at a rate over life");
    // Sleeping, over two seconds on a level floor: 15 boxes a second,
    // spread over 3 and living 3 seconds, sleep by islands once still a
    // tenth of a second, and those landing on them wake them by touch (on
    // lavapipe 31 asleep at most, 176 woken; the CPU path against itself
    // parts none, 2 without sleeping).
    emitter = Thrown(mvfx_rigidBox, &s_level, 8);
    emitter.shape.radius = 3.0f;
    emitter.rate = 15.0f;
    emitter.lifetime = mvfxMakeRangeSource(3.0f, 3.5f);
    emitter.rigid.sleepSpeed = 2.0f;
    emitter.rigid.sleepTime = 0.1f;
    Met(gpu, kernels,
        &(Run){
            .steps = 120, .least = 45, .emitters = &emitter, .leastAsleep = 10, .leastWoken = 20},
        "boxes meeting each other, sleeping by islands and woken by touch");
    // A burst of 100 spheres born overlapping at one place: a body meets
    // at most MVFX_MAX_BODY_CANDIDATES of the bodies after it, the first,
    // and one with more is counted. The first 13 find 64 pairs each and
    // fill the pool of 800, and the 87 after them look for none and are
    // counted, each substep while all overlap.
    static const mvfxBurst burst = {
        .time = 0.0f, .minCount = 100, .maxCount = 100, .cycles = 1, .probability = 1.0f};
    emitter = Thrown(mvfx_rigidSphere, &s_floor, 8);
    emitter.rate = 0.0f;
    emitter.bursts = &burst;
    emitter.burstCount = 1;
    emitter.shape.radius = 0.05f;
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    Met(gpu, kernels,
        &(Run){.steps = 3, .emitters = &emitter, .leastCandidatesCapped = 13, .leastPoolFull = 87},
        "spheres born at one place, each meeting the first of those within reach");
}

// A row of sleeping boxes, each in the next one's reach, their order running
// away from the box born beside the last after a second: all wake in the
// step it is born in, as on the CPU path. Waking one body a round would
// hold an Apple laptop for 4.4 s in that step at a row of 4,000.
static void TestRow(Gpu* gpu, mvfxGpu* kernels)
{
    enum
    {
        ROW = 120
    };
    static double places[3 * ROW];
    for (int32_t i = 0; i < ROW; ++i)
    {
        places[3 * i] = 0.55 * (ROW - i);
        places[3 * i + 1] = -0.4;
    }
    static const mvfxBurst burst = {
        .time = 1.0f, .minCount = 1, .maxCount = 1, .cycles = 1, .probability = 1.0f};
    mvfxEmitterDef emitter = Thrown(mvfx_rigidBox, &s_level, 8);
    emitter.rate = 0.0f;
    emitter.bursts = &burst;
    emitter.burstCount = 1;
    emitter.capacity = ROW + 1;
    emitter.hostSpawnCapacity = ROW;
    emitter.shape = (mvfxShape){.kind = mvfx_shapeSphere,
                                .rotation = {0, 0, 0, 1},
                                .offset = {0, -0.45f, 0},
                                .radius = 1e-3f};
    emitter.size = (mvfxVectorSource){
        .kind = mvfx_sourceRange, .min = {0.5f, 0.5f, 0.5f}, .max = {0.5f, 0.5f, 0.5f}};
    emitter.orientationMode = mvfx_orientationNone;
    emitter.angularVelocity = (mvfxVectorSource){0};
    emitter.velocity.speed = mvfxMakeRangeSource(0.0f, 0.0f);
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    emitter.rigid.sleepSpeed = 0.5f;
    emitter.rigid.sleepTime = 0.1f;
    const mvfxSpawnRequest row = {.count = ROW, .positions = places};
    Met(gpu, kernels,
        &(Run){.steps = 75,
               .least = ROW,
               .emitters = &emitter,
               .spawn = &row,
               .spawnsOnce = true,
               .leastAsleep = ROW,
               .leastWoken = ROW},
        "a row of sleeping boxes woken from its end");
}

// More bodies on one than their pairs find colours for (rigid_colour.h):
// 120 spheres of radius 0.1 just off one of radius 1, spread over half of
// it by the golden angle, strike it at once; 88 pairs at least are solved
// without a colour, with shares of the large one's mass.
static void TestCrowd(Gpu* gpu, mvfxGpu* kernels)
{
    enum
    {
        CROWD = 121
    };
    static double places[3 * CROWD];
    static float velocities[3 * CROWD];
    static float sizes[3 * CROWD];
    for (int32_t i = 0; i < CROWD - 1; ++i)
    {
        double y = 1.0 - ((double)i + 0.5) / (CROWD - 1);
        double r = sqrt(1.0 - y * y);
        double turn = 2.399963229728653 * (double)i;
        const double away[3] = {r * cos(turn), y, r * sin(turn)};
        for (int32_t k = 0; k < 3; ++k)
        {
            places[3 * i + k] = 1.101 * away[k];
            velocities[3 * i + k] = (float)(-2.0 * away[k]);
            sizes[3 * i + k] = 0.2f;
        }
    }
    for (int32_t k = 0; k < 3; ++k)
    {
        sizes[3 * (CROWD - 1) + k] = 2.0f;
    }
    const mvfxSpawnRequest request = {
        .count = CROWD, .positions = places, .velocities = velocities, .sizes = sizes};
    // The large one stands a millimetre in the floor and gravity holds it
    // there: just touching, it would be in contact on one path alone.
    static const mvfxCollider floor = {
        .kind = mvfx_colliderPlane, .center = {0, -0.999f, 0}, .normal = {0, 1, 0}};
    mvfxEmitterDef emitter = Thrown(mvfx_rigidSphere, &floor, 8);
    emitter.rate = 0.0f;
    emitter.capacity = CROWD;
    emitter.hostSpawnCapacity = CROWD;
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    emitter.events = 0;
    Met(gpu, kernels,
        &(Run){.steps = 10,
               .least = CROWD,
               .emitters = &emitter,
               .spawn = &request,
               .spawnsOnce = true},
        "spheres striking one that more touch than there are colours");
}

// Nine rows of nine boxes, each sunk a tenth into the next and driven
// together, two contacts a body in the pool: of the 288 there are at first it
// holds 162, the first by the bodies' order. The box that fills it has two
// dropped and counted, and the 35 after it look for none and are counted.
// Every two boxes meet clearly or not at all: where two only just touch, a
// rounding shifts which contacts are dropped after theirs and parts the
// bodies of them all. So the bound sees which are dropped: with the first
// dropped instead 72 boxes part, with a single one dropped wrongly 24.
// By the third step the boxes come apart, and some do just touch.
static void TestDropped(Gpu* gpu, mvfxGpu* kernels)
{
    enum
    {
        ROW = 9,
        BOXES = ROW * ROW
    };
    static double places[3 * BOXES];
    static float velocities[3 * BOXES];
    static float sizes[3 * BOXES];
    for (int32_t i = 0; i < BOXES; ++i)
    {
        int32_t along = i % ROW - ROW / 2;
        int32_t row = i / ROW;
        places[3 * i] = 0.18 * along;
        places[3 * i + 1] = 0.5 * (row % 3);
        places[3 * i + 2] = 0.5 * (row / 3 - 1);
        velocities[3 * i] = -0.72f * (float)along;
        sizes[3 * i] = 0.2f;
        sizes[3 * i + 1] = i % 2 != 0 ? 0.3f : 0.2f;
        sizes[3 * i + 2] = sizes[3 * i + 1];
    }
    const mvfxSpawnRequest request = {
        .count = BOXES, .positions = places, .velocities = velocities, .sizes = sizes};
    mvfxEmitterDef emitter = Thrown(mvfx_rigidBox, &s_floor, 2);
    emitter.rate = 0.0f;
    emitter.capacity = BOXES;
    emitter.hostSpawnCapacity = BOXES;
    emitter.orientationMode = mvfx_orientationNone;
    emitter.angularVelocity = (mvfxVectorSource){0};
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    emitter.events = 0;
    Met(gpu, kernels,
        &(Run){.steps = 2,
               .least = BOXES,
               .emitters = &emitter,
               .spawn = &request,
               .spawnsOnce = true,
               .leastRigidCapped = 2,
               .leastPoolFull = 35},
        "boxes meeting each other, the pool's contacts dropped");
}

// More bodies than one dispatch finds the pairs of (MVFX_RIGID_PART_BODIES,
// 4,096): 5,000 spheres born in a box, about one in two within another's
// reach, meeting each other in one substep a step.
static void TestMany(Gpu* gpu, mvfxGpu* kernels)
{
    static const mvfxBurst burst = {
        .time = 0.0f, .minCount = 5000, .maxCount = 5000, .cycles = 1, .probability = 1.0f};
    mvfxEmitterDef emitter = Thrown(mvfx_rigidSphere, &s_level, 1);
    emitter.capacity = 5000;
    emitter.rate = 0.0f;
    emitter.bursts = &burst;
    emitter.burstCount = 1;
    emitter.shape.kind = mvfx_shapeBox;
    emitter.shape.halfExtents[0] = 5.0f;
    emitter.shape.halfExtents[1] = 0.6f;
    emitter.shape.halfExtents[2] = 5.0f;
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    emitter.rigid.substeps = 1;
    emitter.events = 0;
    Met(gpu, kernels, &(Run){.steps = 3, .least = 5000, .emitters = &emitter},
        "more spheres than one dispatch finds the pairs of");
}

static void TestUnits(Gpu* gpu, mvfxGpu* kernels)
{
    // Bodies meeting each other with the whole scene's lengths (sizes,
    // places, speeds, gravity) times 2^-40 at density 1e-30: a pair's
    // masses, in the particles' units, passed binary32's range; in the
    // lighter body's units they are the scene at 1's, on both paths. The
    // spheres' floor is at 0.72, where none part: at 0.7 one contact was a
    // last place from its threshold, and 12 to 15 of them parted or none,
    // by the way the places were shaken.
    static const mvfxCollider floors[2] = {
        {.kind = mvfx_colliderPlane, .center = {0, -0.72f * 0x1p-40f, 0}, .normal = {0, 1, 0.2f}},
        {.kind = mvfx_colliderPlane, .center = {0, -0.7f * 0x1p-40f, 0}, .normal = {0, 1, 0.2f}}};
    static const char* const names[3] = {"spheres meeting each other at 2^-40",
                                         "capsules meeting each other at 2^-40",
                                         "boxes meeting each other at 2^-40"};
    for (int32_t shape = 0; shape < 3; ++shape)
    {
        mvfxEmitterDef emitter = Thrown((mvfxRigidShape)shape, &floors[shape > 0], 8);
        for (int32_t k = 0; k < 3; ++k)
        {
            emitter.size.min[k] *= 0x1p-40f;
            emitter.size.max[k] *= 0x1p-40f;
        }
        emitter.rigid.density = 1e-30f;
        emitter.shape.radius *= 0x1p-40f;
        emitter.velocity.speed.range.min *= 0x1p-40f;
        emitter.velocity.speed.range.max *= 0x1p-40f;
        emitter.motion.gravity[1] *= 0x1p-40f;
        bool pile = shape != mvfx_rigidSphere;
        Met(gpu, kernels,
            &(Run){.steps = pile ? PILE_STEPS : 0, .least = pile ? 50 : 0, .emitters = &emitter},
            names[shape]);
    }
}

static void Suite(Gpu* gpu, mvfxGpu* kernels)
{
    TestMeeting(gpu, kernels);
    TestMany(gpu, kernels);
    TestRow(gpu, kernels);
    TestCrowd(gpu, kernels);
    TestDropped(gpu, kernels);
    TestUnits(gpu, kernels);
}

int main(void)
{
    return RunSuite(Suite, &s_failures);
}
