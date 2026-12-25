// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Many simulations stepped by one call, their emitters sharing passes
// (mvfxGpu_AddSimPasses), beside the same instances each stepped in a
// frame of its own: the same bits in every particle and every record, also
// after frames dropped for one simulation of the list that was refused.
// Skips (77) without an adapter, unless MVFX_RHI_REQUIRED is set.

#include "rhi_harness.h"
#include "test_harness.h"

#include "maul-rhi/frame.h"
#include "maul-vfx-rhi/sim.h"
#include "maul-vfx/instance.h"

#include <string.h>

// More than two passes' worth of emitters: the effects have one to three.
#define SIMS    25
#define EFFECTS 5
#define ROOM    256
#define WORDS   (64 * ROOM)

// Where a list has the simulation that is refused: past a full pass of the
// emitters before it.
#define REFUSED 16

static uint32_t s_alone[WORDS];
static uint32_t s_together[WORDS];

// Rigid boxes that are born all the time and fall on a floor: two crowds that
// meet each other in unequal numbers of substeps, bodies that meet the floor
// alone, and a crowd with room for too many contacts to share its pass.
static void SetCrowds(mvfxEmitterDef crowds[4], const mvfxCollider* floor)
{
    static const int32_t capacities[4] = {64, 48, 64, ROOM};
    static const int32_t substeps[4] = {4, 2, 3, 2};
    static const int32_t contacts[4] = {8, 8, 0, 32};
    for (int32_t k = 0; k < 4; ++k)
    {
        crowds[k] = Sprite();
        crowds[k].capacity = capacities[k];
        crowds[k].rate = 120.0f;
        crowds[k].lifetime = mvfxMakeRangeSource(0.2f, 0.6f);
        crowds[k].shape.kind = mvfx_shapeSphere;
        crowds[k].shape.radius = 0.4f;
        crowds[k].size = (mvfxVectorSource){
            .kind = mvfx_sourceRange, .min = {0.1f, 0.1f, 0.1f}, .max = {0.2f, 0.2f, 0.2f}};
        crowds[k].orientationMode = mvfx_orientationRandom;
        crowds[k].colliders = floor;
        crowds[k].colliderCount = 1;
        crowds[k].collision = (mvfxCollision){.enable = true};
        crowds[k].rigid = (mvfxRigidDef){.enable = true,
                                         .shape = mvfx_rigidBox,
                                         .density = 500.0f,
                                         .substeps = substeps[k],
                                         .staticFriction = 0.5f,
                                         .dynamicFriction = 0.4f,
                                         .maxBodyContacts = contacts[k]};
    }
}

// The effects: plain sprites; sprites with a kill rule and colliders;
// ribbons beside sprites that burst and leave nothing alive for a while;
// a source whose deaths give births, which shares no pass, beside an
// emitter that does; and rigid bodies. All but the second and the last shade
// themselves, by one map or two: more of the simulations than share their
// covers' passes.
static bool CreateEffects(mvfxContext* context, mvfxEffectId effects[EFFECTS])
{
    static const mvfxCollider floor = {
        .kind = mvfx_colliderPlane, .center = {0, -0.5f, 0}, .normal = {0, 1, 0}};
    static const mvfxKillRule rule = {
        .kind = mvfx_killInsideSphere, .center = {0, 1, 0}, .radius = 0.3f};
    static const mvfxBurst burst = {
        .minCount = 40, .maxCount = 40, .cycles = 0, .interval = 0.3f, .probability = 1};
    mvfxEmitterDef plain = Sprite();
    plain.capacity = ROOM;
    plain.cover.covers = 1;
    mvfxEmitterDef meeting = plain;
    meeting.cover.covers = 0;
    meeting.killRules = &rule;
    meeting.killRuleCount = 1;
    meeting.colliders = &floor;
    meeting.colliderCount = 1;
    meeting.collision = (mvfxCollision){.enable = true, .restitution = 0.5f};
    mvfxEmitterDef pair[2] = {plain, plain};
    pair[0].ribbon.ids = mvfx_ribbonOne;
    pair[0].cover.covers = 0;
    pair[1].cover.covers = 3;
    pair[1].rate = 0.0f;
    pair[1].bursts = &burst;
    pair[1].burstCount = 1;
    pair[1].lifetime = mvfxMakeRangeSource(0.05f, 0.1f);
    mvfxEmitterDef family[3] = {plain, plain, plain};
    family[0].events = mvfx_eventMaskDeath;
    family[0].eventCapacity = ROOM;
    family[1].rate = 0.0f;
    family[1].burstCount = 0;
    family[1].eventSpawn = (mvfxEventSpawn){
        .enable = true, .kind = mvfx_eventDeath, .minCount = 1, .maxCount = 1, .capacity = 64};
    mvfxEmitterDef crowds[4];
    SetCrowds(crowds, &floor);
    const mvfxEmitterDef* emitters[EFFECTS] = {&plain, &meeting, pair, family, crowds};
    static const int32_t counts[EFFECTS] = {1, 1, 2, 3, 4};
    static const int32_t maps[EFFECTS] = {1, 0, 2, 1, 0};
    mvfxCoverDef covers[2] = {mvfxDefaultCoverDef(), mvfxDefaultCoverDef()};
    covers[1].direction[0] = 1.0f;
    covers[1].size = 32;
    covers[1].slices = 16;
    bool made = true;
    for (int32_t e = 0; made && e < EFFECTS; ++e)
    {
        mvfxEffectDef def = mvfxDefaultEffectDef();
        def.emitters = emitters[e];
        def.emitterCount = counts[e];
        def.covers = maps[e] > 0 ? covers : NULL;
        def.coverCount = maps[e];
        made = mvfxCreateEffect(context, &def, &effects[e], NULL) == mvfx_success;
    }
    return made;
}

// An instance of an effect, given out, and its simulation; NULL on failure.
static mvfxGpuSim* CreateSim(mvfxGpu* kernels, mvfxContext* context, mvfxEffectId effect, int32_t s,
                             mvfxInstanceId* instanceOut)
{
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.seed = (uint32_t)s + 1u;
    instanceDef.planned = true;
    mvfxGpuSimDef def = mvfxDefaultGpuSimDef();
    def.gpu = kernels;
    def.context = context;
    def.effect = effect;
    mvfxGpuSim* sim = NULL;
    mvfxGpuRefusal refusal;
    bool made = mvfxCreateInstance(context, &instanceDef, &def.instance) == mvfx_success &&
                ReadyFor(&def) && mvfxCreateGpuSim(&def, &sim, &refusal) == mvfx_success;
    *instanceOut = def.instance;
    return made ? sim : NULL;
}

// A simulation of particles that collide with a depth image, which its
// instance has and no frame gives it the texture of; NULL on failure.
static mvfxGpuSim* CreateRefused(mvfxGpu* kernels, mvfxContext* context)
{
    static const float orthographic[16] = {0.5f, 0,           0, 0, 0, 0.5f,         0, 0, 0,
                                           0,    -0.1010101f, 0, 0, 0, -0.01010101f, 1};
    mvfxEmitterDef emitter = Sprite();
    emitter.capacity = ROOM;
    emitter.collision = (mvfxCollision){
        .enable = true, .enableDepthImage = true, .depthThickness = 0.3f, .depthSamples = 16};
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = &emitter;
    def.emitterCount = 1;
    mvfxEffectId effect;
    mvfxInstanceId instance;
    mvfxDepthImage image = Terraces(orthographic, -3.6f, -3.3f, NULL, NULL);
    image.pixels = NULL;
    image.byteCount = 0;
    mvfxGpuSim* sim = mvfxCreateEffect(context, &def, &effect, NULL) == mvfx_success
                          ? CreateSim(kernels, context, effect, SIMS, &instance)
                          : NULL;
    CHECK(sim != NULL && mvfxInstance_SetDepthImage(context, instance, &image) == mvfx_success,
          "a simulation that needs a depth texture");
    return sim;
}

// The step of every simulation with the one refused among them, its index
// named, and the frame dropped.
static bool Refuse(Gpu* gpu, mvfxGpu* kernels, mvfxGpuSim* const* sims, mvfxGpuSim* refused)
{
    mvfxGpuSim* list[SIMS + 1];
    for (int32_t s = 0; s <= SIMS; ++s)
    {
        list[s] = s == REFUSED ? refused : sims[s < REFUSED ? s : s - 1];
    }
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    int32_t named = -2;
    bool begun = mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success;
    CHECK(begun && mvfxGpu_AddSimPasses(kernels, list, SIMS + 1, &named) == mvfx_errorState &&
              named == REFUSED,
          "the simulation without its depth texture named");
    return begun && mrhiDevice_DropFrame(gpu->device) == mrhi_success;
}

// One frame of every simulation's step.
static bool StepTogether(Gpu* gpu, mvfxGpu* kernels, mvfxGpuSim* const* sims)
{
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mrhiFrameUsage usage;
    int64_t most = 0;
    for (int32_t s = 0; s < SIMS; ++s)
    {
        int64_t bytes = 0;
        CHECK(mvfxGpuSim_GetCommandBytes(sims[s], &bytes) == mvfx_success, "a step's commands");
        most += bytes;
    }
    int32_t refused = 0;
    if (mrhiDevice_BeginFrame(gpu->device, &frame) != mrhi_success ||
        mvfxGpu_AddSimPasses(kernels, sims, SIMS, &refused) != mvfx_success || refused != -1 ||
        mrhiDevice_CompileFrame(gpu->device) != mrhi_success ||
        mvfxGpu_RecordSims(kernels, sims, SIMS) != mvfx_success)
    {
        printf("simulation %d refused\n", refused);
        (void)mrhiDevice_DropFrame(gpu->device);
        return false;
    }
    CHECK(mrhiDevice_GetFrameUsage(gpu->device, &usage) == mrhi_success &&
              (int64_t)usage.frameCommandBytes <= most,
          "shared passes' commands within the simulations' bytes");
    return Finish(gpu);
}

// Whether two simulations of one instance's twins hold the same particles
// and records; adds the first emitter's live count.
static bool Alike(Gpu* gpu, const mvfxGpuSim* alone, const mvfxGpuSim* together, int32_t emitters,
                  int64_t* live)
{
    bool alike = true;
    for (int32_t e = 0; alike && e < emitters; ++e)
    {
        mvfxGpuParticles a;
        mvfxGpuParticles b;
        uint32_t records[2][MVFX_GPU_STATISTICS_WORDS];
        alike = mvfxGpuSim_GetParticles(alone, e, &a) == mvfx_success &&
                mvfxGpuSim_GetParticles(together, e, &b) == mvfx_success &&
                ReadRange(gpu, a.statistics, 0, sizeof records[0], records[0], sizeof records[0]) &&
                ReadRange(gpu, b.statistics, 0, sizeof records[1], records[1], sizeof records[1]) &&
                memcmp(records[0], records[1], sizeof records[0]) == 0;
        uint64_t bytes = 4u * (uint64_t)a.words * (uint64_t)a.capacity;
        alike = alike && ReadRange(gpu, a.particles, 0, bytes, s_alone, sizeof s_alone) &&
                ReadRange(gpu, b.particles, 0, bytes, s_together, sizeof s_together);
        for (int32_t w = 0; alike && w < a.words; ++w)
        {
            size_t first = (size_t)w * (size_t)a.capacity;
            alike = memcmp(&s_alone[first], &s_together[first], 4u * (size_t)records[0][0]) == 0;
        }
        *live += records[0][0];
    }
    return alike;
}

static void TestTogether(Gpu* gpu, mvfxGpu* kernels)
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEffectId effects[EFFECTS];
    CHECK(CreateEffects(context, effects), "effects");
    static const int32_t counts[EFFECTS] = {1, 1, 2, 3, 4};
    mvfxGpuSim* alone[SIMS] = {0};
    mvfxGpuSim* together[SIMS] = {0};
    mvfxGpuSim* refused = CreateRefused(kernels, context);
    bool made = refused != NULL;
    for (int32_t s = 0; made && s < SIMS; ++s)
    {
        mvfxInstanceId instance;
        alone[s] = CreateSim(kernels, context, effects[s % EFFECTS], s, &instance);
        together[s] = CreateSim(kernels, context, effects[s % EFFECTS], s, &instance);
        made = alone[s] != NULL && together[s] != NULL;
    }
    CHECK(made, "simulations");
    bool alike = made;
    int64_t live = 0;
    for (int32_t step = 0; alike && step < 40; ++step)
    {
        alike = mvfxContext_StepTicks(context, StepTicks()) == mvfx_success;
        for (int32_t s = 0; alike && s < SIMS; ++s)
        {
            alike = Simulate(gpu, alone[s]);
        }
        alike = alike && (step % 10 != 5 || Refuse(gpu, kernels, together, refused)) &&
                StepTogether(gpu, kernels, together);
        for (int32_t s = 0; alike && step % 13 == 0 && s < SIMS; ++s)
        {
            alike = Alike(gpu, alone[s], together[s], counts[s % EFFECTS], &live);
            if (!alike)
            {
                printf("step %d: simulation %d differs\n", step, s);
            }
        }
    }
    printf("%lld particles compared\n", (long long)live);
    CHECK(alike && live > 5000, "the same bits, a frame each or all in one");
    mvfxDestroyGpuSim(refused);
    for (int32_t s = 0; s < SIMS; ++s)
    {
        mvfxDestroyGpuSim(alone[s]);
        mvfxDestroyGpuSim(together[s]);
    }
    mvfxDestroyContext(context);
}

int main(void)
{
    return RunSuite(TestTogether, &s_failures);
}
