// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "bench_sprite.h"
#include "gpu_differential.h"

#include "maul-rhi/encoder.h"
#include "maul-rhi/frame.h"
#include "maul-rhi/instance.h"
#include "maul-rhi/resources.h"
#include "maul-vfx-rhi/gpu.h"
#include "maul-vfx-rhi/sim.h"
#include "maul-vfx/context.h"
#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/output.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

enum
{
    WARM = 150,
    FRAMES = 120,
    RUNS = 3
};

#define WAIT_NS 600000000000ull

static double Now(void)
{
    struct timespec now = {0};
    (void)timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec * 1e-9;
}

typedef struct Gpu
{
    mrhiInstance* instance;
    mrhiDevice* device;
    mvfxGpu* kernels;
} Gpu;

static void Close(Gpu* gpu)
{
    mvfxDestroyGpu(gpu->kernels);
    if (gpu->device != NULL)
    {
        mrhiDestroyDevice(gpu->device);
    }
    if (gpu->instance != NULL)
    {
        mrhiDestroyInstance(gpu->instance);
    }
}

// The fastest adapter Maul RHI finds, software ones refused; its name into
// name.
static bool Open(Gpu* gpu, char* name, size_t nameBytes)
{
    *gpu = (Gpu){0};
    mrhiInstanceDef def = mrhiDefaultInstanceDef();
    mrhiAdapterRequestDef search = mrhiDefaultAdapterRequestDef();
    search.preference = mrhi_powerHigh;
    search.allowSoftware = false;
    mrhiRequestId request;
    mrhiInstanceNotification record;
    mrhiAdapterId adapter;
    mrhiAdapterInfo info;
    size_t count = 0;
    if (mrhiCreateInstance(&def, &gpu->instance) != mrhi_success ||
        mrhiInstance_RequestAdapters(gpu->instance, &search, &request) != mrhi_success ||
        mrhiInstance_TakeNotification(gpu->instance, &record) != mrhi_success ||
        record.outcome != mrhi_success ||
        mrhiInstance_GetAdapters(gpu->instance, &adapter, 1, &count) != mrhi_success ||
        count == 0 || mrhiAdapter_GetInfo(gpu->instance, adapter, &info) != mrhi_success)
    {
        return false;
    }
    (void)snprintf(name, nameBytes, "%.*s", (int)info.nameLength, info.name);
    mrhiDeviceDef deviceDef = mrhiDefaultDeviceDef();
    deviceDef.adapter = adapter;
    deviceDef.budgets.readbackBytes = 1u << 16u;
    if (mrhiCreateDevice(gpu->instance, &deviceDef, &gpu->device, &request) != mrhi_success ||
        mrhiInstance_TakeNotification(gpu->instance, &record) != mrhi_success ||
        record.outcome != mrhi_success)
    {
        return false;
    }
    mvfxGpuDef kernelsDef = mvfxDefaultGpuDef();
    kernelsDef.device = gpu->device;
    kernelsDef.allKernels = true;
    if (mvfxCreateGpu(&kernelsDef, &gpu->kernels) != mvfx_success)
    {
        return false;
    }
    // The kernels compile on the driver's threads; a minute at most.
    double deadline = Now() + 60.0;
    while (mvfxGpu_GetReadiness(gpu->kernels, NULL) == mvfx_gpuBuilding && Now() < deadline)
    {
        mrhiDeviceNotification note;
        while (mrhiDevice_TakeNotification(gpu->device, &note) == mrhi_success)
        {
            (void)mvfxGpu_Notify(gpu->kernels, &note);
        }
    }
    return mvfxGpu_GetReadiness(gpu->kernels, NULL) == mvfx_gpuReady;
}

// A vertex of a quad: place, colour in 8 bits, corner; 24 bytes.
static const mvfxLayoutField s_vertex[3] = {
    {.field = mvfx_recordPosition, .format = mvfx_formatFloat32, .components = 3, .offset = 0},
    {.field = mvfx_recordColor, .format = mvfx_formatUnorm8, .components = 4, .offset = 12},
    {.field = mvfx_recordCorner, .format = mvfx_formatFloat32, .components = 2, .offset = 16},
};

typedef struct Scene
{
    mvfxContext* context;
    mvfxInstanceId instance;
    mvfxEffectId effect;
    mvfxLayoutId layout;
    mvfxGpuSim* sim;
    mrhiBufferId vertices;
    mrhiBufferId indices;
    mrhiBufferId counts;
    int64_t capacity;
} Scene;

static void CloseScene(Gpu* gpu, Scene* scene)
{
    mvfxDestroyGpuSim(scene->sim);
    (void)mrhiDestroyBuffer(gpu->device, scene->vertices);
    (void)mrhiDestroyBuffer(gpu->device, scene->indices);
    (void)mrhiDestroyBuffer(gpu->device, scene->counts);
    mvfxDestroyContext(scene->context);
}

static bool OpenScene(Gpu* gpu, Scene* scene, int32_t capacity, float rate)
{
    *scene = (Scene){.capacity = capacity};
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    if (mvfxCreateContext(&contextDef, &scene->context) != mvfx_success)
    {
        return false;
    }
    mvfxEmitterDef emitter = Sprite(capacity, rate);
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.planned = true;
    instanceDef.seed = 7u;
    mvfxLayoutDef layoutDef = mvfxDefaultLayoutDef();
    layoutDef.fields = s_vertex;
    layoutDef.fieldCount = 3;
    layoutDef.stride = 24;
    mrhiBufferDef vertices = mrhiDefaultBufferDef();
    vertices.size = (uint64_t)capacity * 4u * 24u;
    vertices.usage = mrhi_bufferStorage | mrhi_bufferVertex;
    mrhiBufferDef indices = vertices;
    indices.size = (uint64_t)capacity * 6u * 4u;
    indices.usage = mrhi_bufferStorage | mrhi_bufferIndex;
    mrhiBufferDef counts = mrhiDefaultBufferDef();
    counts.size = 4u * MVFX_GPU_RIBBON_COUNTS;
    counts.usage = mrhi_bufferStorage | mrhi_bufferCopySource;
    bool made = mvfxCreateEffect(scene->context, &effectDef, &scene->effect, NULL) == mvfx_success;
    instanceDef.effect = scene->effect;
    made = made &&
           mvfxCreateInstance(scene->context, &instanceDef, &scene->instance) == mvfx_success &&
           mvfxCreateLayout(scene->context, &layoutDef, &scene->layout) == mvfx_success &&
           mrhiCreateBuffer(gpu->device, &vertices, &scene->vertices) == mrhi_success &&
           mrhiCreateBuffer(gpu->device, &indices, &scene->indices) == mrhi_success &&
           mrhiCreateBuffer(gpu->device, &counts, &scene->counts) == mrhi_success;
    mvfxGpuSimDef simDef = mvfxDefaultGpuSimDef();
    simDef.gpu = gpu->kernels;
    simDef.context = scene->context;
    simDef.effect = scene->effect;
    simDef.instance = scene->instance;
    return made && mvfxCreateGpuSim(&simDef, &scene->sim, NULL) == mvfx_success;
}

// A frame: the step, the simulation's passes and, with quads, the sprites
// expanded into the vertex and index buffers, their counts too when
// counted; submitted, its token into token.
static bool Submit(Gpu* gpu, Scene* scene, bool quads, bool counted, mrhiRequestId* token)
{
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    if (mvfxContext_StepTicks(scene->context, MVFX_TICKS_PER_SECOND / 60) != mvfx_success ||
        mrhiDevice_BeginFrame(gpu->device, &frame) != mrhi_success)
    {
        return false;
    }
    bool added = mvfxGpuSim_AddPasses(scene->sim) == mvfx_success;
    if (added && quads)
    {
        mvfxGpuExpandDef expand = mvfxDefaultGpuExpandDef();
        expand.layout = scene->layout;
        expand.view = (mvfxView){.eye = {0, 1, 8}, .forward = {0, 0, -1}, .up = {0, 1, 0}};
        expand.vertexCapacity = scene->capacity * 4;
        expand.indexCapacity = scene->capacity * 6;
        added = mrhiImportBuffer(gpu->device, scene->vertices, &expand.vertices) == mrhi_success &&
                mrhiImportBuffer(gpu->device, scene->indices, &expand.indices) == mrhi_success &&
                (!counted ||
                 mrhiImportBuffer(gpu->device, scene->counts, &expand.counts) == mrhi_success) &&
                mvfxGpuSim_AddSpriteExpansion(scene->sim, &expand) == mvfx_success;
    }
    if (!added || mrhiDevice_CompileFrame(gpu->device) != mrhi_success ||
        mvfxGpuSim_Record(scene->sim) != mvfx_success)
    {
        (void)mrhiDevice_DropFrame(gpu->device);
        return false;
    }
    bool submitted = mrhiDevice_SubmitFrame(gpu->device, token) == mrhi_success;
    mrhiDeviceNotification note;
    while (mrhiDevice_TakeNotification(gpu->device, &note) == mrhi_success)
    {
    }
    return submitted;
}

// Waits for a frame by checking it until it finishes, as Effekseer's side
// spins on its query: a wait that sleeps would add the time the system takes
// to wake the thread. False when the frame fails or a minute passes.
static bool Spin(Gpu* gpu, mrhiRequestId token)
{
    double deadline = Now() + 60.0;
    for (;;)
    {
        mrhiResult r = mrhiRequest_WaitFrame(gpu->device, token, 0);
        if (r != mrhi_timeout || Now() > deadline)
        {
            return r == mrhi_success;
        }
    }
}

// n frames, each from its step to its completion, waited for alone: the
// fastest's seconds, since another program's work on the same GPU only
// slows some frames.
static double Frames(Gpu* gpu, Scene* scene, bool quads, int32_t n)
{
    double best = -1.0;
    for (int32_t f = 0; f < n; ++f)
    {
        mrhiRequestId token = {0};
        double start = Now();
        if (!Submit(gpu, scene, quads, false, &token) || !Spin(gpu, token))
        {
            return -1.0;
        }
        double seconds = Now() - start;
        best = best < 0.0 || seconds < best ? seconds : best;
    }
    return best;
}

// The live particles, from a frame's quads counted on the device: four
// vertices a particle. -1 when a frame fails, with what failed printed.
static int32_t Live(Gpu* gpu, Scene* scene)
{
    mrhiRequestId token = {0};
    if (!Submit(gpu, scene, true, true, &token))
    {
        puts("counting: the counted frame failed");
        return -1;
    }
    mrhiResult r = mrhiRequest_WaitFrame(gpu->device, token, WAIT_NS);
    mrhiFrameDef frame = mrhiDefaultFrameDef();
    mrhiResourceId buffer = {0};
    mrhiPassId pass = {0};
    mrhiRequestId read = {0};
    const char* step = "waiting for the counted frame";
    if (r == mrhi_success)
    {
        step = "beginning the reading frame";
        r = mrhiDevice_BeginFrame(gpu->device, &frame);
    }
    bool open = r == mrhi_success;
    if (r == mrhi_success)
    {
        step = "importing the counts";
        r = mrhiImportBuffer(gpu->device, scene->counts, &buffer);
    }
    const mrhiAccess reading[1] = {{.resource = buffer, .kind = mrhi_accessCopySource}};
    mrhiPassDef def = mrhiDefaultPassDef();
    def.passClass = mrhi_passTransfer;
    def.accesses = reading;
    def.accessCount = 1;
    def.neverCull = true;
    if (r == mrhi_success)
    {
        step = "adding the pass";
        r = mrhiAddPass(gpu->device, &def, &pass);
    }
    if (r == mrhi_success)
    {
        step = "compiling";
        r = mrhiDevice_CompileFrame(gpu->device);
    }
    if (r == mrhi_success)
    {
        step = "beginning the pass";
        r = mrhiPass_Begin(gpu->device, pass);
    }
    if (r == mrhi_success)
    {
        step = "reading";
        r = mrhiPass_ReadBuffer(gpu->device, pass, buffer, 0, 4u * MVFX_GPU_RIBBON_COUNTS, &read);
    }
    if (r == mrhi_success)
    {
        step = "ending the pass";
        r = mrhiPass_End(gpu->device, pass);
    }
    if (r != mrhi_success)
    {
        if (open)
        {
            (void)mrhiDevice_DropFrame(gpu->device);
        }
        printf("counting: %s: %s\n", step, mrhiGetResultName(r));
        return -1;
    }
    uint32_t words[MVFX_GPU_RIBBON_COUNTS] = {0};
    size_t taken = 0;
    step = "submitting";
    r = mrhiDevice_SubmitFrame(gpu->device, &token);
    if (r == mrhi_success)
    {
        step = "waiting";
        r = mrhiRequest_WaitFrame(gpu->device, token, WAIT_NS);
    }
    // The readback is answered as the device's queue is drained.
    mrhiDeviceNotification note;
    while (mrhiDevice_TakeNotification(gpu->device, &note) == mrhi_success)
    {
    }
    if (r == mrhi_success)
    {
        step = "taking";
        r = mrhiRequest_TakeReadback(gpu->device, read, words, sizeof words, &taken);
    }
    if (r != mrhi_success || taken != sizeof words)
    {
        printf("counting: %s: %s\n", step, mrhiGetResultName(r));
        return -1;
    }
    return (int32_t)(words[0] / 4u);
}

bool GpuDiffLibrary(int32_t capacity, float rate, bool quads, GpuDiffResult* result)
{
    static Gpu gpu;
    static bool opened;
    static bool usable;
    if (!opened)
    {
        opened = true;
        usable = Open(&gpu, result->adapter, sizeof result->adapter);
        if (!usable)
        {
            Close(&gpu);
        }
    }
    if (!usable)
    {
        return false;
    }
    double best = -1.0;
    for (int32_t r = 0; r < RUNS; ++r)
    {
        Scene scene;
        bool made =
            OpenScene(&gpu, &scene, capacity, rate) && Frames(&gpu, &scene, quads, WARM) >= 0.0;
        double seconds = made ? Frames(&gpu, &scene, quads, FRAMES) : -1.0;
        result->live = made && seconds >= 0.0 ? Live(&gpu, &scene) : -1;
        CloseScene(&gpu, &scene);
        if (seconds < 0.0 || result->live < 0)
        {
            return false;
        }
        best = best < 0.0 || seconds < best ? seconds : best;
    }
    result->frameMs = 1e3 * best;
    return true;
}
