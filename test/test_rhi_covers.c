// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Covers on a real device (lavapipe on CI) beside the CPU path's, through
// what a host reads: the light each particle's record says is left, and the
// map for the ground with its place, after every step. One scene holds what
// can go apart: a body of two emitters that spreads, one that only reads,
// an instance far away, turned and scaled, a light that turns, one that
// goes out as another comes on, a step of no length, and a restart, after
// which no size of cell is held; and more in one cell than it holds.
// Skips (77) without an adapter, unless MVFX_RHI_REQUIRED is set.

#include "particles.h"
#include "rhi_harness.h"
#include "test_harness.h"

#include "maul-rhi/frame.h"
#include "maul-rhi/resources.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define MOST 1500

// A particle's record on the device.
typedef struct Covered
{
    uint32_t serial;
    float cover[4];
} Covered;

static mrhiBufferId s_buffer;

// The cells of the largest map here, and where a map and its entry go in
// buffers of their own: past words nothing may touch.
#define CELLS        (64 * 64)
#define CELLS_AT     28
#define ENTRY_AT     32
#define ENTRY_FLOATS (MVFX_GPU_COVER_ENTRY_BYTES / 4)
static mrhiBufferId s_cells;
static mrhiBufferId s_entries;
static mvfxLayoutId s_layout;
static uint32_t s_draw;

// The largest difference of the light left over the suite, and the most of
// the light any particle lost.
static double s_worst;
static double s_darkest;

// Past DEEP no light is left, so depths there are compared as a share of
// themselves, and the deepest told.
#define DEEP 5.0
static double s_worstDeep;
static double s_deepest;

// The same of the ground's map, and of its place, in cells.
static double s_worstGround;
static double s_worstPlace;

// A number drawn from low to high.
static float Drawn(float low, float high)
{
    s_draw = s_draw * 747796405u + 2891336453u;
    uint32_t w = ((s_draw >> ((s_draw >> 28u) + 4u)) ^ s_draw) * 277803737u;
    return low + (high - low) * ((float)(((w >> 22u) ^ w) >> 8u) * 0x1p-24f);
}

// An emitter of the host's particles alone, in covers 0 to 2.
static mvfxEmitterDef Hosted(int32_t capacity, mvfxSimulationSpace space, float opacity)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = capacity;
    emitter.hostSpawnCapacity = capacity;
    emitter.space = space;
    emitter.rate = 0.0f;
    emitter.lifetime = mvfxMakeRangeSource(1000.0f, 1000.0f);
    // Drawn, so that each particle keeps what the host gives it.
    emitter.size = (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1}, .max = {1, 1, 1}};
    emitter.color =
        (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {1, 1, 1, 1}, .max = {1, 1, 1, 1}};
    emitter.cover.covers = 7;
    emitter.cover.opacity = opacity;
    return emitter;
}

// Gives both instances' emitter so many particles in a flat cloud of a
// half width about a place, drifting apart.
static void Fill(int32_t emitter, int32_t count, const double at[3], float half)
{
    static double positions[3 * MOST];
    static float velocities[3 * MOST];
    static float sizes[3 * MOST];
    static float colors[4 * MOST];
    for (int32_t i = 0; i < count; ++i)
    {
        float size = Drawn(0.2f, 0.8f);
        for (int32_t k = 0; k < 3; ++k)
        {
            float reach = k == 1 ? 0.5f * half : half;
            float offset = Drawn(-reach, reach);
            positions[3 * i + k] = at[k] + (double)offset;
            velocities[3 * i + k] = 0.5f * offset;
            sizes[3 * i + k] = size;
        }
        for (int32_t k = 0; k < 4; ++k)
        {
            colors[4 * i + k] = k == 3 ? Drawn(0.05f, 0.7f) : 1.0f;
        }
    }
    const mvfxSpawnRequest request = {.count = count,
                                      .positions = positions,
                                      .velocities = velocities,
                                      .colors = colors,
                                      .sizes = sizes};
    CHECK(mvfxInstance_Spawn(RunContext(), CpuInstance(), emitter, &request) == mvfx_success &&
              mvfxInstance_Spawn(RunContext(), PlannedInstance(), emitter, &request) ==
                  mvfx_success,
          "a cloud");
}

// Stacks more black discs at one place of the first emitter than a cell of
// the map holds.
static void Stack(const double at[3])
{
    enum
    {
        DISCS = 300
    };
    static double positions[3 * DISCS];
    static float still[3 * DISCS];
    static float sizes[3 * DISCS];
    static float colors[4 * DISCS];
    for (int32_t i = 0; i < DISCS; ++i)
    {
        for (int32_t k = 0; k < 4; ++k)
        {
            colors[4 * i + k] = 100.0f;
        }
        for (int32_t k = 0; k < 3; ++k)
        {
            positions[3 * i + k] = at[k];
            sizes[3 * i + k] = 1.0f;
        }
    }
    const mvfxSpawnRequest request = {.count = DISCS,
                                      .positions = positions,
                                      .velocities = still,
                                      .colors = colors,
                                      .sizes = sizes};
    CHECK(mvfxInstance_Spawn(RunContext(), CpuInstance(), 0, &request) == mvfx_success &&
              mvfxInstance_Spawn(RunContext(), PlannedInstance(), 0, &request) == mvfx_success,
          "a stack");
}

static void SetLight(int32_t parameter, float x, float y, float z)
{
    const float value[4] = {x, y, z, 0.0f};
    CHECK(mvfxInstance_SetParameter(RunContext(), CpuInstance(), parameter, value) ==
                  mvfx_success &&
              mvfxInstance_SetParameter(RunContext(), PlannedInstance(), parameter, value) ==
                  mvfx_success,
          "a light set");
}

// Writes an emitter's records on the device in a frame of its own and reads
// them back.
static bool ReadCovered(Gpu* gpu, mvfxGpuSim* sim, int32_t emitter, Covered* out, int32_t count)
{
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mvfxGpuRecordsDef def = mvfxDefaultGpuRecordsDef();
    def.emitter = emitter;
    def.layout = s_layout;
    def.capacity = MOST;
    return mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
           mrhiImportBuffer(gpu->device, s_buffer, &def.records) == mrhi_success &&
           mvfxGpuSim_AddRecords(sim, &def) == mvfx_success &&
           mrhiDevice_CompileFrame(gpu->device) == mrhi_success &&
           mvfxGpuSim_Record(sim) == mvfx_success && Finish(gpu) &&
           ReadRange(gpu, s_buffer, 0, (uint64_t)count * sizeof(Covered), out,
                     MOST * sizeof(Covered));
}

// Whether an emitter's particles have the light left them on both paths, a
// particle by its serial; the lights of the mask are out.
static bool SameLight(Gpu* gpu, mvfxGpuSim* sim, int32_t emitter, uint32_t out)
{
    static TestParticle cpu[MOST];
    static Covered device[MOST];
    static int32_t placeOf[2 * MOST];
    int32_t count = ReadParticles(RunContext(), CpuInstance(), emitter, cpu, MOST);
    if (count <= 0 || !ReadCovered(gpu, sim, emitter, device, count))
    {
        return false;
    }
    memset(placeOf, 0xFF, sizeof placeOf);
    bool same = true;
    for (int32_t i = 0; same && i < count; ++i)
    {
        same = device[i].serial < 2 * MOST;
        if (same)
        {
            placeOf[device[i].serial] = i;
        }
    }
    for (int32_t i = 0; same && i < count; ++i)
    {
        int32_t place = cpu[i].serial < 2 * MOST ? placeOf[cpu[i].serial] : -1;
        same = place >= 0;
        for (uint32_t c = 0; same && c < 4u; ++c)
        {
            double left = exp(-(double)cpu[i].cover[c]);
            double apart = fabs(exp(-(double)device[place].cover[c]) - left);
            same = c == 3u || (out >> c & 1u) != 0u
                       ? cpu[i].cover[c] == 0.0f && device[place].cover[c] == 0.0f
                       : isfinite(device[place].cover[c]);
            s_worst = apart > s_worst ? apart : s_worst;
            double depth = (double)cpu[i].cover[c];
            double deep = depth > DEEP ? fabs((double)device[place].cover[c] - depth) / depth : 0.0;
            s_worstDeep = deep > s_worstDeep ? deep : s_worstDeep;
            s_deepest = depth > s_deepest ? depth : s_deepest;
            s_darkest = 1.0 - left > s_darkest ? 1.0 - left : s_darkest;
        }
    }
    return same;
}

static float HalfOf(uint32_t half)
{
    float fraction = (float)(half & 0x3FFu) / 1024.0f;
    int32_t exponent = (int32_t)(half >> 10u & 31u);
    return exponent == 0 ? ldexpf(fraction, -14) : ldexpf(1.0f + fraction, exponent - 15);
}

// Adds a cover's map to the frame open, told from an origin.
static bool AddMap(Gpu* gpu, mvfxGpuSim* sim, int32_t cover, const double origin[3])
{
    mvfxGpuCoverMapDef def = mvfxDefaultGpuCoverMapDef();
    def.cover = cover;
    def.cellsOffset = CELLS_AT;
    def.entryOffset = ENTRY_AT;
    memcpy(def.origin, origin, sizeof def.origin);
    if (mrhiImportBuffer(gpu->device, s_cells, &def.cells) != mrhi_success ||
        mrhiImportBuffer(gpu->device, s_entries, &def.entry) != mrhi_success)
    {
        return false;
    }
    mvfxGpuCoverMapDef bad[5] = {def, def, def, def, def};
    bad[0].cookie = 0;
    bad[1].cover = 3;
    bad[2].cellsOffset = 2;
    bad[3].entryOffset = 8;
    bad[4].entry = def.cells;
    bool refused = mvfxGpuSim_AddCoverMap(sim, NULL) == mvfx_errorInvalid;
    for (int32_t b = 0; b < 5; ++b)
    {
        refused = refused && mvfxGpuSim_AddCoverMap(sim, &bad[b]) == mvfx_errorInvalid;
    }
    return refused && mvfxGpuSim_AddCoverMap(sim, &def) == mvfx_success &&
           mvfxGpuSim_AddCoverMap(sim, &def) == mvfx_errorLimit;
}

// Whether a cover's map and its place, read back, are the CPU path's.
static bool SameGround(Gpu* gpu, int32_t cover, const double origin[3])
{
    static uint32_t cells[CELLS];
    static _Alignas(16) float ground[2 * CELLS];
    float entry[ENTRY_FLOATS];
    mvfxCoverInfo info;
    const mvfxCoverRead read = {.format = mvfx_formatFloat32};
    if (!ReadRange(gpu, s_cells, CELLS_AT, sizeof cells, cells, sizeof cells) ||
        !ReadRange(gpu, s_entries, ENTRY_AT, sizeof entry, entry, sizeof entry) ||
        mvfxInstance_GetCoverInfo(RunContext(), CpuInstance(), cover, &info) != mvfx_success ||
        mvfxInstance_ReadCover(RunContext(), CpuInstance(), cover, &read, ground, sizeof ground) !=
            mvfx_success)
    {
        return false;
    }
    bool same = info.filled == (entry[3] == 1.0f) && entry[7] == (float)info.size;
    double cell = info.filled ? sqrt((double)info.edgeX[0] * (double)info.edgeX[0] +
                                     (double)info.edgeX[1] * (double)info.edgeX[1] +
                                     (double)info.edgeX[2] * (double)info.edgeX[2]) /
                                    info.size
                              : 1.0;
    for (int32_t k = 0; k < 3; ++k)
    {
        double corner = info.filled ? info.corner[k] - origin[k] : 0.0;
        const double apart[4] = {(double)entry[k] - corner,
                                 (double)entry[4 + k] - (double)info.edgeX[k],
                                 (double)entry[8 + k] - (double)info.edgeY[k],
                                 (double)entry[12 + k] - (double)info.away[k]};
        for (int32_t a = 0; a < 4; ++a)
        {
            s_worstPlace = fmax(s_worstPlace, fabs(apart[a]) / cell);
        }
    }
    for (int32_t i = 0; i < info.size * info.size; ++i)
    {
        double depth = (double)HalfOf(cells[i] & 0xFFFFu);
        double mean = (double)HalfOf(cells[i] >> 16u);
        double left = exp(-(double)ground[2 * i]);
        s_worstGround = fmax(s_worstGround, fabs(exp(-depth) - left));
        // The mean's part weighs as the light its depth holds back does.
        s_worstGround = fmax(s_worstGround, fabs(mean - (double)ground[2 * i + 1]) * left);
    }
    return same;
}

// Steps the simulation, the sun's map written in the step's own frame or
// in one after it, from what the step left.
static bool StepAndMap(Gpu* gpu, mvfxGpuSim* sim, int32_t cover, const double origin[3],
                       bool together)
{
    if (!together && !Simulate(gpu, sim))
    {
        return false;
    }
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    return mrhiDevice_BeginFrame(gpu->device, &frame) == mrhi_success &&
           (!together || mvfxGpuSim_AddPasses(sim) == mvfx_success) &&
           AddMap(gpu, sim, cover, origin) &&
           mrhiDevice_CompileFrame(gpu->device) == mrhi_success &&
           mvfxGpuSim_Record(sim) == mvfx_success && Finish(gpu) && ReportGases(gpu, sim) &&
           SameGround(gpu, cover, origin);
}

// Compares the scene's steps, whole or beside a liquid gas that splits each
// into several.
static void CompareCovers(Gpu* gpu, mvfxGpu* kernels, bool split)
{
    // Gravity's pull over the box alone crosses more than a share of a cell
    // a step.
    mvfxGasDef gas = mvfxDefaultGasDef();
    gas.kind = mvfx_gasLiquid;
    gas.size[0] = 16;
    gas.size[1] = 16;
    gas.size[2] = 1;
    gas.cellSize = 0.1f;
    gas.closedWalls = 63;
    gas.courant = 0.2f;
    // The instance's, and the second emitter's in the instance's space.
    static const double places[2][3] = {{4.0e6, 1.0e3, -2.5e5}, {0.5, 0.0, 0.0}};
    static const float turn[4] = {0.0f, 0.38268343f, 0.0f, 0.92387953f};
    static const float parameters[8] = {0.6f, 0.7f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    mvfxEmitterDef emitters[4] = {
        Hosted(MOST, mvfx_spaceWorld, 0.8f), Hosted(400, mvfx_spaceLocal, 0.5f),
        Hosted(300, mvfx_spaceWorld, 0.0f), Hosted(4, mvfx_spaceLocal, 0.0f)};
    // The gas's own, poured down fast enough to split the steps.
    emitters[3].capacity = 512;
    emitters[3].rate = 300.0f;
    emitters[3].shape =
        (mvfxShape){.kind = mvfx_shapeSphere, .rotation = {0, 0, 0, 1}, .radius = 0.1f};
    emitters[3].velocity = (mvfxVelocity){.mode = mvfx_directionFixed,
                                          .direction = {0, -1, 0},
                                          .speed = mvfxMakeRangeSource(1.0f, 1.5f)};
    emitters[3].motion.gravity[1] = -9.8f;
    emitters[3].cover.covers = 0;
    emitters[3].liquid.enable = true;
    emitters[3].liquid.solver = mvfx_liquidGrid;
    emitters[3].liquid.gas = 0;
    emitters[3].liquid.spacing = 0.05f;
    // The second hides nothing of the sky's light.
    emitters[1].cover.readOnly = 4;
    // Two along the sun, one of them on at a time, and the sky's.
    mvfxCoverDef covers[3] = {mvfxDefaultCoverDef(), mvfxDefaultCoverDef(), mvfxDefaultCoverDef()};
    covers[0].directionParameter = 0;
    covers[1].directionParameter = 1;
    covers[2].size = 32;
    covers[2].slices = 16;
    mvfxEffectId effect = {0};
    mvfxGpuSim* sim = OpenRun(kernels,
                              &(Run){.emitters = emitters,
                                     .emitterCount = split ? 4 : 3,
                                     .covers = covers,
                                     .coverCount = 3,
                                     .gases = split ? &gas : NULL,
                                     .gasCount = split ? 1 : 0,
                                     .parameters = parameters,
                                     .parameterCount = 2,
                                     .scale = 1.5f},
                              &effect);
    static const mvfxLayoutField fields[2] = {{.field = mvfx_recordSerial,
                                               .format = mvfx_formatUint32,
                                               .components = 1,
                                               .offset = offsetof(Covered, serial)},
                                              {.field = mvfx_recordCover,
                                               .format = mvfx_formatFloat32,
                                               .components = 4,
                                               .offset = offsetof(Covered, cover)}};
    mvfxLayoutDef layout = mvfxDefaultLayoutDef();
    layout.fields = fields;
    layout.fieldCount = 2;
    layout.stride = sizeof(Covered);
    mrhiBufferDef buffer = mrhiDefaultBufferDef();
    buffer.size = MOST * sizeof(Covered);
    buffer.usage = mrhi_bufferStorage | mrhi_bufferCopySource;
    bool same = sim != NULL && mvfxCreateLayout(RunContext(), &layout, &s_layout) == mvfx_success &&
                mrhiCreateBuffer(gpu->device, &buffer, &s_buffer) == mrhi_success;
    buffer.size = CELLS_AT + 4 * CELLS;
    same = same && mrhiCreateBuffer(gpu->device, &buffer, &s_cells) == mrhi_success;
    buffer.size = ENTRY_AT + MVFX_GPU_COVER_ENTRY_BYTES;
    same = same && mrhiCreateBuffer(gpu->device, &buffer, &s_entries) == mrhi_success;
    CHECK(same && mvfxGpuSim_GetCoverPasses(sim) == 7 && mvfxGpuSim_GetCoverPasses(NULL) == 0,
          "opened, with the covers' passes");
    int32_t failed = -1;
    int32_t most = 0;
    for (int32_t s = 0; same && s < 24; ++s)
    {
        if (s == 0 || s == 16)
        {
            // Restarted a little smaller: a size of cell held from before
            // would stay a step too large.
            for (int32_t i = 0; i < 2; ++i)
            {
                mvfxInstanceId instance = i == 0 ? CpuInstance() : PlannedInstance();
                CHECK(mvfxInstance_Restart(RunContext(), instance) == mvfx_success &&
                          mvfxInstance_SetTransform(RunContext(), instance, places[0], turn, 1.5f,
                                                    true) == mvfx_success,
                      "placed");
            }
            float half = s == 0 ? 3.0f : 2.8f;
            Fill(0, 1200, places[0], half);
            Fill(1, 300, places[1], 0.5f * half);
            Fill(2, 200, places[0], 1.5f * half);
        }
        if (s == 20)
        {
            Stack(places[0]);
        }
        // The sun turns a little each step, then goes over to the second.
        float way = 0.02f * (float)s;
        SetLight(0, s < 8 ? 0.6f + way : 0.0f, s < 8 ? 0.7f : 0.0f, s < 8 ? 0.2f : 0.0f);
        SetLight(1, 0.0f, s < 8 ? 0.0f : 0.5f, s < 8 ? 0.0f : -0.8f - way);
        // The map of the sun that is on, or of the one that is out, told
        // from a place beside the body.
        static const double eye[3] = {4.0e6 + 9.0, 1.0e3 + 3.0, -2.5e5 - 4.0};
        int32_t map = (s < 8) == (s % 4 != 3) ? 0 : 1;
        // One step has no length: the world stands still, the sun turns.
        int64_t ticks = s == 5 ? 0 : StepTicks();
        int32_t steps = 0;
        same = mvfxContext_StepTicks(RunContext(), ticks) == mvfx_success &&
               mvfxInstance_GetPlanSteps(RunContext(), PlannedInstance(), &steps) == mvfx_success &&
               StepAndMap(gpu, sim, map, eye, s % 2 == 0);
        for (int32_t e = 0; same && e < 3; ++e)
        {
            same = SameLight(gpu, sim, e, s < 8 ? 2u : 1u);
        }
        failed = same ? failed : s;
        most = steps > most ? steps : most;
    }
    printf(
        "  the light left: at most %.2g apart, at most %.2f lost; a depth to %.0f, at most %.2g of "
        "itself apart\n",
        s_worst, s_darkest, s_deepest, s_worstDeep);
    if (failed >= 0)
    {
        printf("  step %d\n", failed);
    }
    CHECK((most > 1) == split, "the steps a frame takes");
    CHECK(same, "the covers of every particle, and none of a light that is out");
    printf("  the ground's light: at most %.2g apart, its map at most %.2g cells\n", s_worstGround,
           s_worstPlace);
    CHECK(s_worst <= 3.0e-4 && s_darkest > 0.9, "the light left as on the CPU path");
    // A cell holds a depth of 1,024 at most.
    CHECK(s_worstDeep <= 1.0e-3 && s_deepest > 900.0 && s_deepest <= 1024.0,
          "a cell's ceiling as on the CPU path");
    CHECK(s_worstGround <= 1.0e-3 && s_worstPlace <= 1.0e-3, "the ground's map as on the CPU path");
    const mrhiBufferId buffers[3] = {s_buffer, s_cells, s_entries};
    for (int32_t b = 0; b < 3; ++b)
    {
        if (buffers[b].index1 != 0)
        {
            (void)mrhiDestroyBuffer(gpu->device, buffers[b]);
        }
    }
    mvfxDestroyGpuSim(sim);
    mvfxDestroyContext(RunContext());
}

// The map of the one cover of an effect whose emitter is in none, or that
// holds a gas and no emitter: that of no body, in a step's own frame and in
// one after it.
static void MapEmptyCover(Gpu* gpu, mvfxGpu* kernels, bool gas)
{
    mvfxGasDef smoke = mvfxDefaultGasDef();
    smoke.size[0] = 8;
    smoke.size[1] = 8;
    smoke.size[2] = 1;
    mvfxEmitterDef emitter = Hosted(4, mvfx_spaceWorld, 0.0f);
    emitter.cover.covers = 0;
    mvfxCoverDef cover = mvfxDefaultCoverDef();
    mvfxEffectId effect = {0};
    mvfxGpuSim* sim = OpenRun(kernels,
                              &(Run){.emitters = gas ? NULL : &emitter,
                                     .emitterCount = gas ? 0 : 1,
                                     .gases = gas ? &smoke : NULL,
                                     .gasCount = gas ? 1 : 0,
                                     .covers = &cover,
                                     .coverCount = 1},
                              &effect);
    mrhiBufferDef buffer = mrhiDefaultBufferDef();
    buffer.usage = mrhi_bufferStorage | mrhi_bufferCopySource;
    buffer.size = CELLS_AT + 4 * CELLS;
    bool same = sim != NULL && mrhiCreateBuffer(gpu->device, &buffer, &s_cells) == mrhi_success;
    buffer.size = ENTRY_AT + MVFX_GPU_COVER_ENTRY_BYTES;
    same = same && mrhiCreateBuffer(gpu->device, &buffer, &s_entries) == mrhi_success;
    static const double origin[3] = {0};
    for (int32_t s = 0; same && s < 2; ++s)
    {
        same = mvfxContext_StepTicks(RunContext(), StepTicks()) == mvfx_success &&
               StepAndMap(gpu, sim, 0, origin, s == 0);
    }
    CHECK(same && s_worstGround == 0.0,
          gas ? "the map of a cover beside a gas alone" : "the map of a cover no emitter is in");
    (void)mrhiDestroyBuffer(gpu->device, s_cells);
    (void)mrhiDestroyBuffer(gpu->device, s_entries);
    mvfxDestroyGpuSim(sim);
    mvfxDestroyContext(RunContext());
}

static void TestCovers(Gpu* gpu, mvfxGpu* kernels)
{
    MapEmptyCover(gpu, kernels, false);
    MapEmptyCover(gpu, kernels, true);
    CompareCovers(gpu, kernels, false);
    CompareCovers(gpu, kernels, true);
}

int main(void)
{
    return RunSuite(TestCovers, &s_failures);
}
