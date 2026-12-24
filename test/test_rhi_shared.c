// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Many simulations stepped by one call, their emitters sharing passes
// (mvfxGpu_AddSimPasses), beside the same instances each stepped in a
// frame of its own: the same bits in every particle and every record.
// Skips (77) without an adapter, unless MVFX_RHI_REQUIRED is set.

#include "rhi_harness.h"
#include "test_harness.h"

#include "maul-rhi/frame.h"
#include "maul-vfx-rhi/sim.h"
#include "maul-vfx/instance.h"

#include <string.h>

// More than two passes' worth of emitters: the effects have one to three.
#define SIMS    24
#define EFFECTS 4
#define ROOM    256
#define WORDS   (64 * ROOM)

static uint32_t s_alone[WORDS];
static uint32_t s_together[WORDS];

// The effects: plain sprites; sprites with a kill rule and colliders;
// ribbons beside sprites that burst and leave nothing alive for a while;
// and a source whose deaths give births, which shares no pass, beside an
// emitter that does.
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
    mvfxEmitterDef meeting = plain;
    meeting.killRules = &rule;
    meeting.killRuleCount = 1;
    meeting.colliders = &floor;
    meeting.colliderCount = 1;
    meeting.collision = (mvfxCollision){.enable = true, .restitution = 0.5f};
    mvfxEmitterDef pair[2] = {plain, plain};
    pair[0].ribbon.ids = mvfx_ribbonOne;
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
    const mvfxEmitterDef* emitters[EFFECTS] = {&plain, &meeting, pair, family};
    static const int32_t counts[EFFECTS] = {1, 1, 2, 3};
    bool made = true;
    for (int32_t e = 0; made && e < EFFECTS; ++e)
    {
        mvfxEffectDef def = mvfxDefaultEffectDef();
        def.emitters = emitters[e];
        def.emitterCount = counts[e];
        made = mvfxCreateEffect(context, &def, &effects[e], NULL) == mvfx_success;
    }
    return made;
}

// An instance of an effect and its simulation; NULL on failure.
static mvfxGpuSim* CreateSim(mvfxGpu* kernels, mvfxContext* context, mvfxEffectId effect, int32_t s)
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
    return mvfxCreateInstance(context, &instanceDef, &def.instance) == mvfx_success &&
                   ReadyFor(&def) && mvfxCreateGpuSim(&def, &sim, &refusal) == mvfx_success
               ? sim
               : NULL;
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
    static const int32_t counts[EFFECTS] = {1, 1, 2, 3};
    mvfxGpuSim* alone[SIMS] = {0};
    mvfxGpuSim* together[SIMS] = {0};
    bool made = true;
    for (int32_t s = 0; made && s < SIMS; ++s)
    {
        alone[s] = CreateSim(kernels, context, effects[s % EFFECTS], s);
        together[s] = CreateSim(kernels, context, effects[s % EFFECTS], s);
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
        alike = alike && StepTogether(gpu, kernels, together);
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
