// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The bytes a step of the GPU part uploads, on Maul RHI's test driver
// (mvfxGpuSim_GetUploadBytes): after the first step, each emitter's as
// mvfxGpuSim_Record states them, from its plan's forces, colliders, kill
// rules, births and host births, for a plain emitter, one with forces,
// colliders and kill rules, one the host spawns into, and one writing
// events with another spawning from them, and one of a mesh shape, its mesh
// uploaded at the first step alone; a surface's of waves and one's of
// shallow water beside one. And the passes a step runs, none for an emitter
// with nothing alive.

#include "test_harness.h"

#include "maul-rhi/encoder.h"
#include "maul-rhi/instance.h"
#include "maul-rhi/test.h"
#include "maul-vfx-rhi/gpu.h"
#include "maul-vfx-rhi/sim.h"
#include "maul-vfx/context.h"
#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/modules.h"
#include "maul-vfx/plan.h"

#define STEPS      30
#define STEP_TICKS (MVFX_TICKS_PER_SECOND / 60)

static mrhiTestAdapter s_adapter;
static mrhiTestDriverDef s_driver;
static mrhiTestFrameLog s_frames;

typedef struct Gpu
{
    mrhiInstance* instance;
    mrhiDevice* device;
} Gpu;

// A device on the test driver, logging its frames.
static bool Open(Gpu* gpu)
{
    *gpu = (Gpu){0};
    s_adapter = (mrhiTestAdapter){
        .info = {.driver = mrhi_driverTest, .kind = mrhi_adapterDiscrete},
        .limits = mrhiDefaultLimits(),
        .frameLog = &s_frames,
    };
    s_driver = (mrhiTestDriverDef){
        .chain = {.next = NULL, .type = mrhi_structTestDriver},
        .adapters = &s_adapter,
        .adapterCount = 1,
    };
    mrhiInstanceDef def = mrhiDefaultInstanceDef();
    def.next = &s_driver.chain;
    mrhiAdapterRequestDef search = mrhiDefaultAdapterRequestDef();
    mrhiRequestId request;
    mrhiInstanceNotification record;
    mrhiAdapterId adapter;
    size_t count = 0;
    if (mrhiCreateInstance(&def, &gpu->instance) != mrhi_success ||
        mrhiInstance_RequestAdapters(gpu->instance, &search, &request) != mrhi_success ||
        mrhiInstance_TakeNotification(gpu->instance, &record) != mrhi_success ||
        mrhiInstance_GetAdapters(gpu->instance, &adapter, 1, &count) != mrhi_success || count != 1)
    {
        return false;
    }
    mrhiDeviceDef deviceDef = mrhiDefaultDeviceDef();
    deviceDef.adapter = adapter;
    deviceDef.budgets.frameUploadBytes = 4u << 20u;
    return mrhiCreateDevice(gpu->instance, &deviceDef, &gpu->device, &request) == mrhi_success &&
           mrhiInstance_TakeNotification(gpu->instance, &record) == mrhi_success &&
           record.outcome == mrhi_success;
}

static void Close(Gpu* gpu)
{
    if (gpu->device != NULL)
    {
        mrhiDestroyDevice(gpu->device);
    }
    if (gpu->instance != NULL)
    {
        mrhiDestroyInstance(gpu->instance);
    }
}

// Hands the object the device's notifications until it is ready.
static bool AwaitReady(Gpu* gpu, mvfxGpu* kernels)
{
    for (int32_t poll = 0; poll < 100 && mvfxGpu_GetReadiness(kernels, NULL) == mvfx_gpuBuilding;
         ++poll)
    {
        mrhiDeviceNotification record;
        while (mrhiDevice_TakeNotification(gpu->device, &record) == mrhi_success)
        {
            (void)mvfxGpu_Notify(kernels, &record);
        }
    }
    return mvfxGpu_GetReadiness(kernels, NULL) == mvfx_gpuReady;
}

static const mvfxBurst s_burst = {
    .time = 0, .minCount = 50, .maxCount = 50, .cycles = 1, .probability = 1};

// A sprite emitter: a burst, then 600 a second, a sphere's shell.
static mvfxEmitterDef Sprite(void)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 600.0f;
    emitter.bursts = &s_burst;
    emitter.burstCount = 1;
    emitter.lifetime = mvfxMakeRangeSource(0.2f, 0.4f);
    emitter.shape = (mvfxShape){.kind = mvfx_shapeSphere, .rotation = {0, 0, 0, 1}, .radius = 0.5f};
    emitter.velocity = (mvfxVelocity){.mode = mvfx_directionCone,
                                      .direction = {0, 1, 0},
                                      .coneAngle = 0.4f,
                                      .speed = mvfxMakeRangeSource(2, 4)};
    emitter.motion.gravity[1] = -9.8f;
    return emitter;
}

// The bytes an emitter's grid numbers upload a step after the first:
// the clock's and the shift's, and for one that steers its targets.
static int64_t GridBytes(const mvfxEmitterDef* emitter)
{
    const mvfxSteeringDef* s = &emitter->steering;
    if (s->enable || emitter->pairForce.enable)
    {
        return 160 + 16 * (s->path.weight > 0.0f ? s->path.pointCount : 0);
    }
    return emitter->neighbors.enable ? 32 : 0;
}

// The bytes an emitter's step uploads after the first, from its plan,
// whether it writes events, whether it is a beam, whether it has contacts
// and its grid numbers', as mvfxGpuSim_Record states them.
static int64_t StepBytes(const mvfxEmitterPlan* plan, bool events, bool beam, bool contacts,
                         int64_t grid)
{
    return 2216 + (events ? 104 : 0) + (beam ? 96 : 0) + (contacts ? 96 : 0) + grid +
           432 * (int64_t)plan->forceCount + 128 * (int64_t)plan->colliderCount +
           80 * (int64_t)plan->killRuleCount + 48 * (int64_t)plan->birthCount +
           64 * (int64_t)plan->hostBirthCount;
}

// A frame of a simulation's step, its answers taken, so that a run's
// frames never fill the device's queue.
static bool StepFrame(Gpu* gpu, mvfxGpu* kernels, mvfxGpuSim* sim)
{
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mrhiRequestId token = {0};
    bool stepped = mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
                   mvfxGpuSim_AddPasses(sim) == mvfx_success &&
                   mrhiDevice_CompileFrame(gpu->device) == mrhi_success &&
                   mvfxGpuSim_Record(sim) == mvfx_success &&
                   mrhiDevice_SubmitFrame(gpu->device, &token) == mrhi_success &&
                   mrhiRequest_WaitFrame(gpu->device, token, 1000000000ull) == mrhi_success;
    mrhiDeviceNotification record;
    while (mrhiDevice_TakeNotification(gpu->device, &record) == mrhi_success)
    {
        (void)mvfxGpu_Notify(kernels, &record);
    }
    return stepped;
}

// A water surface the measured effect holds beside its emitters (none for
// NULL): its numbers and its record, 1,132 bytes a step for waves, 2,540
// for shallow water.
static const mvfxWaterDef* s_water;

// Steps an effect's planned instance on the device, the host spawning
// into the first emitter each step when it may; whether every frame after
// the first uploaded what its emitters' plans say, and some step had
// births.
static void Measure(Gpu* gpu, mvfxGpu* kernels, const mvfxEmitterDef* emitters, int32_t count,
                    const char* what)
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    // A mesh shape's emitter spawns from a triangle pair made here.
    static const float corners[12] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
    static const uint32_t triangles[6] = {0, 1, 2, 1, 3, 2};
    mvfxMeshDef meshDef = mvfxDefaultMeshDef();
    meshDef.positions = corners;
    meshDef.vertexCount = 4;
    meshDef.triangles = triangles;
    meshDef.triangleCount = 2;
    mvfxEmitterDef own[4];
    for (int32_t e = 0; e < count; ++e)
    {
        own[e] = emitters[e];
        if (own[e].shape.kind == mvfx_shapeMesh)
        {
            CHECK(mvfxCreateMesh(context, &meshDef, &own[e].shape.mesh) == mvfx_success, "mesh");
        }
    }
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = own;
    effectDef.emitterCount = count;
    effectDef.waters = s_water;
    effectDef.waterCount = s_water != NULL ? 1 : 0;
    mvfxEffectId effect;
    CHECK(mvfxCreateEffect(context, &effectDef, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.planned = true;
    mvfxInstanceId instance;
    CHECK(mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success, "instance");
    mvfxGpuSimDef simDef = mvfxDefaultGpuSimDef();
    simDef.gpu = kernels;
    simDef.context = context;
    simDef.effect = effect;
    simDef.instance = instance;
    mvfxGpuSim* sim = NULL;
    mvfxGpuRefusal refusal;
    CHECK(mvfxCreateGpuSim(&simDef, &sim, &refusal) == mvfx_success, "simulation");
    int64_t none = -1;
    CHECK(mvfxGpuSim_GetUploadBytes(sim, &none) == mvfx_success && none == 0,
          "none before a record");
    static const double places[3 * 4] = {0, 0, 0, 0.1, 0, 0, 0, 0.1, 0, 0, 0, 0.1};
    const mvfxSpawnRequest spawn = {.positions = places, .count = 4};
    bool exact = true;
    int64_t births = 0;
    int64_t last = 0;
    for (int32_t s = 0; exact && s < STEPS; ++s)
    {
        if (emitters[0].hostSpawnCapacity > 0)
        {
            CHECK(mvfxInstance_Spawn(context, instance, 0, &spawn) == mvfx_success, "spawned");
        }
        CHECK(mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success, "stepped");
        exact = StepFrame(gpu, kernels, sim);
        int64_t expected =
            s_water == NULL ? 0 : (s_water->model == mvfx_waterShallow ? 2540 : 1132);
        for (int32_t e = 0; exact && e < count; ++e)
        {
            mvfxEmitterPlan plan;
            exact = mvfxInstance_GetEmitterPlan(context, instance, e, &plan) == mvfx_success;
            expected += StepBytes(&plan, emitters[e].events != 0, emitters[e].beam.enable,
                                  emitters[e].contacts.enable, GridBytes(&emitters[e]));
            births += plan.birthCount + plan.hostBirthCount;
        }
        int64_t uploaded = -1;
        exact = exact && mvfxGpuSim_GetUploadBytes(sim, &uploaded) == mvfx_success;
        if (exact && s > 0 && uploaded != expected)
        {
            printf("step %d: %lld bytes uploaded, %lld stated\n", s, (long long)uploaded,
                   (long long)expected);
            exact = false;
        }
        last = uploaded;
    }
    printf("%s: %lld bytes the last step\n", what, (long long)last);
    CHECK(exact && births > 0, what);
    mvfxDestroyGpuSim(sim);
    mvfxDestroyContext(context);
}

// The passes a step runs: all nine where births may meet a kill rule,
// eight without one, six without births, and none, with nothing uploaded,
// from the second step in which nothing lives until the next birth.
static void TestPasses(Gpu* gpu, mvfxGpu* kernels, bool kills)
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    static const mvfxBurst burst = {
        .minCount = 20, .maxCount = 20, .cycles = 3, .interval = 0.25f, .probability = 1};
    static const mvfxKillRule rule = {
        .kind = mvfx_killInsideSphere, .center = {0, 3, 0}, .radius = 0.5f};
    mvfxEmitterDef emitter = Sprite();
    emitter.rate = 0.0f;
    emitter.bursts = &burst;
    emitter.lifetime = mvfxMakeRangeSource(0.05f, 0.1f);
    emitter.killRules = &rule;
    emitter.killRuleCount = kills ? 1 : 0;
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.planned = true;
    mvfxInstanceId instance = {0};
    CHECK(mvfxCreateEffect(context, &effectDef, &instanceDef.effect, NULL) == mvfx_success &&
              mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success,
          "instance");
    mvfxGpuSimDef simDef = mvfxDefaultGpuSimDef();
    simDef.gpu = kernels;
    simDef.context = context;
    simDef.effect = instanceDef.effect;
    simDef.instance = instance;
    mvfxGpuSim* sim = NULL;
    mvfxGpuRefusal refusal;
    CHECK(mvfxCreateGpuSim(&simDef, &sim, &refusal) == mvfx_success, "simulation");
    bool right = true;
    bool idle = false;
    int32_t left = 0;
    int32_t bursts = 0;
    for (int32_t s = 0; right && s < 60; ++s)
    {
        mvfxEmitterPlan plan;
        int64_t bytes = -1;
        right = mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
                mvfxInstance_GetEmitterPlan(context, instance, 0, &plan) == mvfx_success &&
                StepFrame(gpu, kernels, sim) &&
                mvfxGpuSim_GetUploadBytes(sim, &bytes) == mvfx_success;
        bool none = idle && plan.idle;
        uint32_t passes = none ? 0u : (plan.birthCount == 0 ? 6u : (kills ? 9u : 8u));
        // The first frame zeroes the device's new buffers in one more.
        if (right && s > 0 && (s_frames.passes != passes || (bytes == 0) != none))
        {
            printf("step %d: %u passes, %u expected, %lld bytes\n", s, s_frames.passes, passes,
                   (long long)bytes);
            right = false;
        }
        left += none ? 1 : 0;
        bursts += plan.birthCount > 0 ? 1 : 0;
        idle = plan.idle;
    }
    CHECK(right && left > 20 && bursts == 3, "only the passes with something to do");
    mvfxDestroyGpuSim(sim);
    mvfxDestroyContext(context);
}

// A clear the device was not given: its step's frame dropped before the
// record, then no frame at all. The next step recorded clears in its
// place, its whole record written, and only then may steps be left out.
static void TestLostClear(Gpu* gpu, mvfxGpu* kernels)
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEmitterDef emitter = Sprite();
    emitter.rate = 0.0f;
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.planned = true;
    mvfxInstanceId instance = {0};
    CHECK(mvfxCreateEffect(context, &effectDef, &instanceDef.effect, NULL) == mvfx_success &&
              mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success,
          "instance");
    mvfxGpuSimDef simDef = mvfxDefaultGpuSimDef();
    simDef.gpu = kernels;
    simDef.context = context;
    simDef.effect = instanceDef.effect;
    simDef.instance = instance;
    mvfxGpuSim* sim = NULL;
    mvfxGpuRefusal refusal;
    CHECK(mvfxCreateGpuSim(&simDef, &sim, &refusal) == mvfx_success, "simulation");
    int64_t bytes[4] = {0};
    bool stepped = true;
    for (int32_t s = 0; s < 2; ++s)
    {
        stepped = stepped && mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
                  StepFrame(gpu, kernels, sim) &&
                  mvfxGpuSim_GetUploadBytes(sim, &bytes[0]) == mvfx_success;
    }
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    CHECK(stepped && mvfxInstance_Stop(context, instance, mvfx_stopAndClear) == mvfx_success &&
              mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
              mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
              mvfxGpuSim_AddPasses(sim) == mvfx_success &&
              mrhiDevice_DropFrame(gpu->device) == mrhi_success &&
              mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success,
          "the clear's frame dropped, the next step given none");
    for (int32_t s = 1; s < 4; ++s)
    {
        stepped = stepped && mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
                  StepFrame(gpu, kernels, sim) &&
                  mvfxGpuSim_GetUploadBytes(sim, &bytes[s]) == mvfx_success;
    }
    int64_t whole = 4 * MVFX_GPU_STATISTICS_WORDS - 72;
    CHECK(stepped && bytes[1] == bytes[0] + whole && bytes[2] == bytes[0] && bytes[3] == 0,
          "cleared by the next step recorded, then one empty step, then none");
    mvfxDestroyGpuSim(sim);
    mvfxDestroyContext(context);
}

static void TestUploads(Gpu* gpu, mvfxGpu* kernels)
{
    mvfxEmitterDef plain = Sprite();
    Measure(gpu, kernels, &plain, 1, "a plain emitter");

    static const mvfxForce forces[2] = {
        {.kind = mvfx_forceConstant,
         .vector = {1, 0, 0},
         .strength = {.kind = mvfx_sourceRange, .range = {2.0f, 2.0f}}},
        {.kind = mvfx_forceAttractor,
         .point = {0, 1, 0},
         .strength = {.kind = mvfx_sourceRange, .range = {1.0f, 1.0f}},
         .softening = 0.2f}};
    static const mvfxCollider colliders[3] = {
        {.kind = mvfx_colliderPlane, .center = {0, -1, 0}, .normal = {0, 1, 0}},
        {.kind = mvfx_colliderPlane, .center = {0, 2, 0}, .normal = {0, -1, 0}},
        {.kind = mvfx_colliderPlane, .center = {2, 0, 0}, .normal = {-1, 0, 0}}};
    static const mvfxKillRule rule = {
        .kind = mvfx_killInsideSphere, .center = {0, 3, 0}, .radius = 0.5f};
    mvfxEmitterDef modules = Sprite();
    modules.forces = forces;
    modules.forceCount = 2;
    modules.colliders = colliders;
    modules.colliderCount = 3;
    modules.collision = (mvfxCollision){.enable = true, .restitution = 0.5f};
    modules.killRules = &rule;
    modules.killRuleCount = 1;
    Measure(gpu, kernels, &modules, 1, "forces, colliders and a kill rule");

    mvfxEmitterDef hosted = Sprite();
    hosted.hostSpawnCapacity = 64;
    Measure(gpu, kernels, &hosted, 1, "the host's particles");

    mvfxEmitterDef pair[2] = {Sprite(), Sprite()};
    pair[0].events = mvfx_eventMaskDeath;
    pair[0].eventCapacity = 4096;
    pair[1].rate = 0.0f;
    pair[1].burstCount = 0;
    pair[1].eventSpawn = (mvfxEventSpawn){
        .enable = true, .kind = mvfx_eventDeath, .minCount = 1, .maxCount = 2, .capacity = 512};
    Measure(gpu, kernels, pair, 2, "events and births from them");

    // A mesh shape's mesh goes up at the first step alone while it stays
    // the same.
    mvfxEmitterDef meshed = Sprite();
    meshed.shape =
        (mvfxShape){.kind = mvfx_shapeMesh, .rotation = {0, 0, 0, 1}, .meshMode = mvfx_meshSurface};
    Measure(gpu, kernels, &meshed, 1, "a mesh shape's emitter");

    mvfxEmitterDef beam = mvfxDefaultEmitterDef();
    beam.rate = 0.0f;
    beam.capacity = 9;
    beam.lifetime = mvfxMakeRangeSource(0.05f, 0.1f);
    beam.ribbon.ids = mvfx_ribbonOne;
    beam.beam = (mvfxBeamDef){
        .enable = true, .segments = 8, .start = {.point = {0, 0, 0}}, .end = {.point = {4, 0, 0}}};
    Measure(gpu, kernels, &beam, 1, "a beam");
    mvfxEmitterDef neighbors = Sprite();
    neighbors.neighbors =
        (mvfxNeighborDef){.enable = true, .source = -1, .radius = 0.2f, .maxNeighbors = 8};
    Measure(gpu, kernels, &neighbors, 1, "an emitter finding its neighbors");
    static const float path[9] = {0, 0, 0, 1, 1, 0, 2, 0, 1};
    neighbors.steering = (mvfxSteeringDef){
        .enable = true,
        .cruiseSpeed = 2.0f,
        .path = {.weight = 1.0f, .points = path, .pointCount = 3, .lookahead = 0.2f}};
    Measure(gpu, kernels, &neighbors, 1, "an emitter steering along a path");
    mvfxEmitterDef touching = Sprite();
    touching.contacts =
        (mvfxContactDef){.enable = true, .radiusScale = 0.02f, .iterations = 2, .maxContacts = 8};
    Measure(gpu, kernels, &touching, 1, "an emitter keeping its particles apart");
    // Its plexus numbers go up at the first step alone.
    mvfxEmitterDef linked = Sprite();
    linked.plexus = (mvfxPlexusDef){
        .enable = true, .distance = 0.2f, .maxLinks = 256, .maxPerParticle = 4, .width = 1.0f};
    Measure(gpu, kernels, &linked, 1, "an emitter linking its particles");
    mvfxWaterDef water = mvfxDefaultWaterDef();
    s_water = &water;
    Measure(gpu, kernels, &plain, 1, "a water surface beside an emitter");
    water.model = mvfx_waterShallow;
    Measure(gpu, kernels, &plain, 1, "a shallow water surface beside an emitter");
    s_water = NULL;
}

// Twenty simulations stepped by one call: their emitters share each
// kernel's pass, sixteen at most, and the list is held to its order.
static void TestShared(Gpu* gpu, mvfxGpu* kernels)
{
    enum
    {
        COUNT = 20
    };
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEmitterDef emitter = Sprite();
    emitter.capacity = 64;
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.planned = true;
    CHECK(mvfxCreateEffect(context, &effectDef, &instanceDef.effect, NULL) == mvfx_success,
          "effect");
    mvfxGpuSim* sims[COUNT] = {0};
    bool made = true;
    for (int32_t s = 0; made && s < COUNT; ++s)
    {
        mvfxGpuSimDef def = mvfxDefaultGpuSimDef();
        def.gpu = kernels;
        def.context = context;
        def.effect = instanceDef.effect;
        mvfxGpuRefusal refusal;
        made = mvfxCreateInstance(context, &instanceDef, &def.instance) == mvfx_success &&
               mvfxCreateGpuSim(&def, &sims[s], &refusal) == mvfx_success;
    }
    CHECK(made, "simulations");
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mrhiRequestId token = {0};
    int32_t refused = 0;
    bool stepped = made;
    for (int32_t s = 0; stepped && s < 3; ++s)
    {
        stepped = mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
                  mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
                  mvfxGpu_AddSimPasses(kernels, sims, COUNT, &refused) == mvfx_success &&
                  refused == -1 && mrhiDevice_CompileFrame(gpu->device) == mrhi_success &&
                  mvfxGpu_RecordSims(kernels, sims, COUNT) == mvfx_success &&
                  mrhiDevice_SubmitFrame(gpu->device, &token) == mrhi_success &&
                  mrhiRequest_WaitFrame(gpu->device, token, 1000000000ull) == mrhi_success;
    }
    printf("%u passes for %d simulations\n", s_frames.passes, (int)COUNT);
    CHECK(stepped && s_frames.passes == 2 * 8, "two groups of eight passes");
    // One named twice, one of none, and another order than the passes'.
    mvfxGpuSim* twice[2] = {sims[0], sims[0]};
    mvfxGpuSim* none[2] = {sims[0], NULL};
    CHECK(mvfxGpu_AddSimPasses(kernels, twice, 2, &refused) == mvfx_errorInvalid &&
              mvfxGpu_AddSimPasses(kernels, none, 2, NULL) == mvfx_errorInvalid &&
              mvfxGpu_AddSimPasses(NULL, sims, 1, NULL) == mvfx_errorInvalid &&
              mvfxGpu_AddSimPasses(kernels, sims, -1, NULL) == mvfx_errorInvalid &&
              mvfxGpu_RecordSims(kernels, twice, 2) == mvfx_errorInvalid &&
              mvfxGpu_AddSimPasses(kernels, NULL, 0, NULL) == mvfx_success,
          "lists refused");
    mvfxGpuSim* turned[COUNT];
    for (int32_t s = 0; s < COUNT; ++s)
    {
        turned[s] = sims[COUNT - 1 - s];
    }
    CHECK(mvfxContext_StepTicks(context, STEP_TICKS) == mvfx_success &&
              mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
              mvfxGpu_AddSimPasses(kernels, sims, COUNT, &refused) == mvfx_success &&
              mrhiDevice_CompileFrame(gpu->device) == mrhi_success &&
              mvfxGpu_RecordSims(kernels, turned, COUNT) == mvfx_errorState &&
              mrhiDevice_DropFrame(gpu->device) == mrhi_success,
          "another order refused");
    for (int32_t s = 0; s < COUNT; ++s)
    {
        mvfxDestroyGpuSim(sims[s]);
    }
    mvfxDestroyContext(context);
}

static void TestRefusals(void)
{
    int64_t bytes = -1;
    CHECK(mvfxGpuSim_GetUploadBytes(NULL, &bytes) == mvfx_errorInvalid && bytes == 0 &&
              mvfxGpuSim_GetUploadBytes((const mvfxGpuSim*)&bytes, NULL) == mvfx_errorInvalid,
          "NULL arguments refused");
}

int main(void)
{
    TestRefusals();
    Gpu gpu;
    CHECK(Open(&gpu), "a device");
    mvfxGpuDef def = mvfxDefaultGpuDef();
    def.device = gpu.device;
    def.allKernels = true;
    mvfxGpu* kernels = NULL;
    CHECK(mvfxCreateGpu(&def, &kernels) == mvfx_success && AwaitReady(&gpu, kernels), "kernels");
    TestUploads(&gpu, kernels);
    TestPasses(&gpu, kernels, false);
    TestPasses(&gpu, kernels, true);
    TestLostClear(&gpu, kernels);
    TestShared(&gpu, kernels);
    mvfxDestroyGpu(kernels);
    Close(&gpu);
    return s_failures == 0 ? 0 : 1;
}
