// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "kernels.h"

#include "allocator.h"
#include "kernel_needs.h"
#include "refusal.h"

#include "kernels/contacts_container.h"
#include "kernels/cover_cells_container.h"
#include "kernels/cover_container.h"
#include "kernels/cover_map_container.h"
#include "kernels/cover_read_container.h"
#include "kernels/gas_container.h"
#include "kernels/gas_read_container.h"
#include "kernels/gas_sample_container.h"
#include "kernels/grid_container.h"
#include "kernels/hash_container.h"
#include "kernels/liquid_container.h"
#include "kernels/liquid_gas_container.h"
#include "kernels/plexus_container.h"
#include "kernels/records_container.h"
#include "kernels/ribbon_records_container.h"
#include "kernels/self_container.h"
#include "kernels/sim_container.h"
#include "kernels/sort_container.h"
#include "kernels/splat_container.h"
#include "kernels/surface_gas_container.h"
#include "kernels/surface_mesh_container.h"
#include "kernels/water_container.h"
#include "kernels/water_read_container.h"
#include "kernels/water_sample_container.h"
#include "maul-rhi/shader.h"

#include <stdalign.h>
#include <string.h>

// The pipeline requests an object holds unanswered at once: each of its
// answers requests the next kernel's asked for, so a device answering into a queue
// of its own room (Maul RHI's mrhi_errorCapacity) or a driver holding a
// few creations at a time is never asked for every kernel at once.
#define PENDING_REQUESTS 32
static_assert(PENDING_REQUESTS <= MVFX_KERNEL_COUNT, "a window within the kernels");

// A container's bytes.
typedef struct Container
{
    const uint8_t* bytes;
    size_t size;
} Container;

static const Container s_containers[MVFX_CONTAINER_COUNT] = {
    {s_hashContainer, sizeof s_hashContainer},
    {s_simContainer, sizeof s_simContainer},
    {s_recordsContainer, sizeof s_recordsContainer},
    {s_sortContainer, sizeof s_sortContainer},
    {s_ribbonRecordsContainer, sizeof s_ribbonRecordsContainer},
    {s_gridContainer, sizeof s_gridContainer},
    {s_contactsContainer, sizeof s_contactsContainer},
    {s_plexusContainer, sizeof s_plexusContainer},
    {s_selfContainer, sizeof s_selfContainer},
    {s_gasContainer, sizeof s_gasContainer},
    {s_gasReadContainer, sizeof s_gasReadContainer},
    {s_splatContainer, sizeof s_splatContainer},
    {s_liquidContainer, sizeof s_liquidContainer},
    {s_liquidGasContainer, sizeof s_liquidGasContainer},
    {s_waterContainer, sizeof s_waterContainer},
    {s_waterReadContainer, sizeof s_waterReadContainer},
    {s_surfaceGasContainer, sizeof s_surfaceGasContainer},
    {s_waterSampleContainer, sizeof s_waterSampleContainer},
    {s_gasSampleContainer, sizeof s_gasSampleContainer},
    {s_surfaceMeshContainer, sizeof s_surfaceMeshContainer},
    {s_coverContainer, sizeof s_coverContainer},
    {s_coverMapContainer, sizeof s_coverMapContainer},
    {s_coverReadContainer, sizeof s_coverReadContainer},
    {s_coverCellsContainer, sizeof s_coverCellsContainer},
};

// A kernel's container and entry.
typedef struct Kernel
{
    mvfxContainer container;
    const char* entry;
} Kernel;

static const Kernel s_kernels[MVFX_KERNEL_COUNT] = {
    {mvfx_containerHash, "hash"},
    {mvfx_containerSim, "update"},
    {mvfx_containerSim, "room"},
    {mvfx_containerSim, "reduce"},
    {mvfx_containerSim, "offsets"},
    {mvfx_containerSim, "scatter"},
    {mvfx_containerSim, "measure"},
    {mvfx_containerSim, "killBirths"},
    {mvfx_containerRecords, "records"},
    {mvfx_containerRecords, "keys"},
    {mvfx_containerSort, "offsets"},
    {mvfx_containerSort, "scatter"},
    {mvfx_containerSim, "eventCount"},
    {mvfx_containerSim, "eventOffsets"},
    {mvfx_containerSim, "eventWrite"},
    {mvfx_containerRecords, "eventValues"},
    {mvfx_containerSim, "spawnCount"},
    {mvfx_containerSim, "spawnSort"},
    {mvfx_containerSim, "spawnScan"},
    {mvfx_containerSim, "spawnMerge"},
    {mvfx_containerSim, "ribbons"},
    {mvfx_containerRibbonRecords, "ribbonKeys"},
    {mvfx_containerRibbonRecords, "ribbonChains"},
    {mvfx_containerRibbonRecords, "ribbonPoints"},
    {mvfx_containerRibbonRecords, "ribbonPieces"},
    {mvfx_containerSim, "beam"},
    {mvfx_containerRecords, "lightCount"},
    {mvfx_containerRecords, "lightOffsets"},
    {mvfx_containerRecords, "lightWrite"},
    {mvfx_containerRibbonRecords, "spriteQuads"},
    {mvfx_containerGrid, "gridKeys"},
    {mvfx_containerGrid, "gridValues"},
    {mvfx_containerGrid, "neighbors"},
    {mvfx_containerContacts, "contactRadii"},
    {mvfx_containerContacts, "contactKeys"},
    {mvfx_containerContacts, "contactProject"},
    {mvfx_containerContacts, "contactCommit"},
    {mvfx_containerContacts, "contactImpulses"},
    {mvfx_containerContacts, "contactKick"},
    {mvfx_containerSim, "rebox"},
    {mvfx_containerPlexus, "plexusKeys"},
    {mvfx_containerPlexus, "plexusCount"},
    {mvfx_containerPlexus, "plexusOffsets"},
    {mvfx_containerPlexus, "plexusWrite"},
    {mvfx_containerSim, "units"},
    {mvfx_containerRibbonRecords, "sheetFit"},
    {mvfx_containerRibbonRecords, "sheetPoints"},
    {mvfx_containerSelf, "selfReach"},
    {mvfx_containerSelf, "selfKeys"},
    {mvfx_containerSelf, "selfGather"},
    {mvfx_containerSelf, "selfPart"},
    {mvfx_containerSelf, "selfCommit"},
    {mvfx_containerSim, "rigid"},
    {mvfx_containerSim, "rigidPairStart"},
    {mvfx_containerSim, "rigidPairFind"},
    {mvfx_containerSim, "rigidPairColour"},
    {mvfx_containerSim, "rigidPairPass"},
    {mvfx_containerSim, "rigidPairEnd"},
    {mvfx_containerGas, "gasAreas"},
    {mvfx_containerGas, "gasCoefficients"},
    {mvfx_containerGas, "gasPourCells"},
    {mvfx_containerGas, "gasFaces"},
    {mvfx_containerGas, "gasCurl"},
    {mvfx_containerGas, "gasConfine"},
    {mvfx_containerGas, "gasCarry"},
    {mvfx_containerGas, "gasCarryCells"},
    {mvfx_containerGas, "gasBurn"},
    {mvfx_containerGas, "gasMean"},
    {mvfx_containerGas, "gasDivergence"},
    {mvfx_containerGas, "gasJacobi"},
    {mvfx_containerGas, "gasRestrict"},
    {mvfx_containerGas, "gasProlong"},
    {mvfx_containerGas, "gasTail"},
    {mvfx_containerGas, "gasCorrect"},
    {mvfx_containerGas, "gasHolds"},
    {mvfx_containerGas, "gasMark"},
    {mvfx_containerGas, "gasEmpty"},
    {mvfx_containerGas, "gasMove"},
    {mvfx_containerGasRead, "gasRead"},
    {mvfx_containerSplat, "splatKeys"},
    {mvfx_containerSplat, "splatRuns"},
    {mvfx_containerSplat, "splatCells"},
    {mvfx_containerSplat, "splatFaces"},
    {mvfx_containerSim, "liquidMove"},
    {mvfx_containerSim, "liquidSlide"},
    {mvfx_containerLiquid, "liquidKeys"},
    {mvfx_containerLiquid, "liquidMultipliers"},
    {mvfx_containerLiquid, "liquidCorrections"},
    {mvfx_containerLiquid, "liquidGain"},
    {mvfx_containerLiquid, "liquidViscosity"},
    {mvfx_containerLiquid, "liquidCurls"},
    {mvfx_containerLiquid, "liquidConfine"},
    {mvfx_containerLiquid, "liquidKeep"},
    {mvfx_containerLiquidGas, "liquidGasKeys"},
    {mvfx_containerLiquidGas, "liquidGasRuns"},
    {mvfx_containerLiquidGas, "liquidGasMark"},
    {mvfx_containerLiquidGas, "liquidGasCoarse"},
    {mvfx_containerLiquidGas, "liquidGasGather"},
    {mvfx_containerLiquidGas, "liquidGasKeep"},
    {mvfx_containerLiquidGas, "liquidGasExtend"},
    {mvfx_containerLiquidGas, "liquidGasWalls"},
    {mvfx_containerLiquidGas, "liquidGasRead"},
    {mvfx_containerWater, "waterSink"},
    {mvfx_containerWater, "waterSubstep"},
    {mvfx_containerWater, "waterSettle"},
    {mvfx_containerWaterRead, "waterRead"},
    {mvfx_containerWater, "shallowStart"},
    {mvfx_containerWater, "shallowSpill"},
    {mvfx_containerWater, "shallowFaces"},
    {mvfx_containerWater, "shallowGiving"},
    {mvfx_containerWater, "shallowDepths"},
    {mvfx_containerWater, "shallowSettle"},
    {mvfx_containerWater, "waterCrossSum"},
    {mvfx_containerSurfaceGas, "surfaceKeys"},
    {mvfx_containerSurfaceGas, "surfaceRuns"},
    {mvfx_containerSurfaceGas, "surfaceField"},
    {mvfx_containerSurfaceGas, "surfaceSmooth"},
    {mvfx_containerWaterSample, "waterSample"},
    {mvfx_containerGasSample, "gasSample"},
    {mvfx_containerSurfaceMesh, "meshCount"},
    {mvfx_containerSurfaceMesh, "meshOffsets"},
    {mvfx_containerSurfaceMesh, "meshVertices"},
    {mvfx_containerSurfaceMesh, "meshRefuse"},
    {mvfx_containerSurfaceMesh, "meshIndices"},
    {mvfx_containerSim, "scatterBirths"},
    {mvfx_containerSim, "killRigidBirths"},
    {mvfx_containerSim, "scatterRigidBirths"},
    {mvfx_containerSim, "eventRigidWrite"},
    {mvfx_containerSim, "updateCarried"},
    {mvfx_containerSim, "updateColliding"},
    {mvfx_containerSim, "killCollidingBirths"},
    {mvfx_containerSim, "scatterCollidingBirths"},
    {mvfx_containerSim, "eventCollidingWrite"},
    {mvfx_containerCoverCells, "coverClear"},
    {mvfx_containerCover, "coverDiscs"},
    {mvfx_containerCover, "coverFit"},
    {mvfx_containerCover, "coverDraw"},
    {mvfx_containerCoverCells, "coverSum"},
    {mvfx_containerCoverRead, "coverRead"},
    {mvfx_containerCoverMap, "coverMap"},
    {mvfx_containerSim, "unitsColliding"},
    {mvfx_containerSim, "rigidHulls"},
    {mvfx_containerSim, "rigidPairStartHulls"},
    {mvfx_containerSim, "killHullBirths"},
};

// How far a kernel's pipeline is: nobody asked for it, it waits for room
// among the device's requests, it is requested, built, or failed (its
// status in failures) until an effect that needs it asks again.
typedef uint8_t KernelState;
enum
{
    KERNEL_IDLE = 0,
    KERNEL_ASKED,
    KERNEL_REQUESTED,
    KERNEL_BUILT,
    KERNEL_FAILED,
};

struct mvfxGpu
{
    mvfxAllocator allocator;
    mrhiDevice* device;
    mrhiShaderId shaders[MVFX_CONTAINER_COUNT];
    mrhiComputePipelineId pipelines[MVFX_KERNEL_COUNT];
    mrhiRequestId requests[MVFX_KERNEL_COUNT];
    KernelState states[MVFX_KERNEL_COUNT];
    // Why each failed kernel did.
    mvfxResult failures[MVFX_KERNEL_COUNT];
    // The device's requests unanswered.
    int32_t pending;
    // Whether the host builds the pipelines (mvfxGpuDef.hostBuilds), and
    // those of the requested it has taken to build.
    bool hostBuilds;
    bool taken[MVFX_KERNEL_COUNT];
};

// Creates container c's shader.
static mrhiResult CreateShader(mvfxGpu* gpu, int32_t c)
{
    mrhiShaderDef shader = mrhiDefaultShaderDef();
    shader.bytes = s_containers[c].bytes;
    shader.byteCount = s_containers[c].size;
    return mrhiCreateShader(gpu->device, &shader, &gpu->shaders[c]);
}

// Requests kernel k's pipeline from its container's shader.
static mrhiResult Request(mvfxGpu* gpu, int32_t k)
{
    mrhiComputePipelineDef pipeline = mrhiDefaultComputePipelineDef();
    pipeline.shader = gpu->shaders[s_kernels[k].container];
    pipeline.entry = s_kernels[k].entry;
    pipeline.entryLength = strlen(s_kernels[k].entry);
    pipeline.build = gpu->hostBuilds ? mrhi_buildByProgram : mrhi_buildAtCreation;
    gpu->taken[k] = false;
    return mrhiCreateComputePipeline(gpu->device, &pipeline, &gpu->pipelines[k], &gpu->requests[k]);
}

// Marks kernel k failed, by the device's refusal or its build's outcome.
static void Fail(mvfxGpu* gpu, int32_t k, mrhiResult why)
{
    gpu->states[k] = KERNEL_FAILED;
    gpu->failures[k] = mvfxRhiRefusal(why);
}

// Requests the kernels asked for, while the window has room. One the
// device refuses fails alone: the others go on.
static void RequestAsked(mvfxGpu* gpu)
{
    for (int32_t k = 0; gpu->pending < PENDING_REQUESTS && k < MVFX_KERNEL_COUNT; ++k)
    {
        if (gpu->states[k] == KERNEL_ASKED)
        {
            mrhiResult made = Request(gpu, k);
            if (made == mrhi_success)
            {
                gpu->states[k] = KERNEL_REQUESTED;
                ++gpu->pending;
            }
            else
            {
                Fail(gpu, k, made);
            }
        }
    }
}

// Asks for the kernels marked that are not built or on their way; one
// that failed anew, its failed pipeline destroyed.
static void Ask(mvfxGpu* gpu, const bool needs[MVFX_KERNEL_COUNT])
{
    for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
    {
        if (needs[k] && gpu->states[k] == KERNEL_FAILED && gpu->pipelines[k].index1 != 0)
        {
            (void)mrhiDestroyComputePipeline(gpu->device, gpu->pipelines[k]);
            gpu->pipelines[k] = (mrhiComputePipelineId){0};
        }
        if (needs[k] && (gpu->states[k] == KERNEL_IDLE || gpu->states[k] == KERNEL_FAILED))
        {
            gpu->states[k] = KERNEL_ASKED;
        }
    }
    RequestAsked(gpu);
}

// How far the kernels marked are together, and why the first that failed
// did (mvfx_success when none did).
static mvfxGpuReadiness Readiness(const mvfxGpu* gpu, const bool needs[MVFX_KERNEL_COUNT],
                                  mvfxResult* failureOut)
{
    bool has[KERNEL_FAILED + 1] = {0};
    *failureOut = mvfx_success;
    for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
    {
        has[gpu->states[k]] = has[gpu->states[k]] || needs[k];
        if (needs[k] && gpu->states[k] == KERNEL_FAILED && *failureOut == mvfx_success)
        {
            *failureOut = gpu->failures[k];
        }
    }
    if (has[KERNEL_FAILED])
    {
        return mvfx_gpuFailed;
    }
    if (has[KERNEL_IDLE])
    {
        return mvfx_gpuNotRequested;
    }
    return has[KERNEL_ASKED] || has[KERNEL_REQUESTED] ? mvfx_gpuBuilding : mvfx_gpuReady;
}

mvfxResult mvfxCreateGpu(const mvfxGpuDef* def, mvfxGpu** gpuOut)
{
    if (gpuOut != nullptr)
    {
        *gpuOut = nullptr;
    }
    if (def == nullptr || gpuOut == nullptr || def->cookie != MVFX_GPU_DEF_COOKIE)
    {
        return mvfx_errorInvalid;
    }
    if (def->version != MVFX_ABI_VERSION)
    {
        return mvfx_errorVersion;
    }
    if (def->device == nullptr || !mvfxRhiIsAllocatorValid(&def->allocator))
    {
        return mvfx_errorInvalid;
    }
    mvfxGpu* gpu = mvfxRhiAllocate(&def->allocator, sizeof *gpu, alignof(mvfxGpu));
    if (gpu == nullptr)
    {
        return mvfx_errorCapacity;
    }
    *gpu = (mvfxGpu){0};
    gpu->allocator = def->allocator;
    gpu->device = def->device;
    gpu->hostBuilds = def->hostBuilds;
    mrhiResult made = mrhi_success;
    for (int32_t c = 0; made == mrhi_success && c < MVFX_CONTAINER_COUNT; ++c)
    {
        made = CreateShader(gpu, c);
    }
    mvfxResult result = mvfxRhiRefusal(made);
    if (result == mvfx_success && def->allKernels)
    {
        bool all[MVFX_KERNEL_COUNT];
        memset(all, true, sizeof all);
        Ask(gpu, all);
        (void)Readiness(gpu, all, &result);
    }
    if (result != mvfx_success)
    {
        mvfxDestroyGpu(gpu);
        return result;
    }
    *gpuOut = gpu;
    return mvfx_success;
}

void mvfxDestroyGpu(mvfxGpu* gpu)
{
    if (gpu == nullptr)
    {
        return;
    }
    // Each was created, so its destruction is not refused; a creation that
    // failed left its id null.
    for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
    {
        if (gpu->pipelines[k].index1 != 0)
        {
            (void)mrhiDestroyComputePipeline(gpu->device, gpu->pipelines[k]);
        }
    }
    for (int32_t c = 0; c < MVFX_CONTAINER_COUNT; ++c)
    {
        if (gpu->shaders[c].index1 != 0)
        {
            (void)mrhiDestroyShader(gpu->device, gpu->shaders[c]);
        }
    }
    mvfxAllocator allocator = gpu->allocator;
    mvfxRhiRelease(&allocator, gpu, sizeof *gpu, alignof(mvfxGpu));
}

bool mvfxGpu_Notify(mvfxGpu* gpu, const mrhiDeviceNotification* notification)
{
    if (gpu == nullptr || notification == nullptr || notification->kind != mrhi_devicePipelineReady)
    {
        return false;
    }
    for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
    {
        if (notification->request.index1 == gpu->requests[k].index1 &&
            notification->request.generation == gpu->requests[k].generation &&
            notification->request.index1 != 0)
        {
            gpu->pending -= gpu->states[k] == KERNEL_REQUESTED ? 1 : 0;
            gpu->states[k] = KERNEL_BUILT;
            if (notification->outcome != mrhi_success)
            {
                Fail(gpu, k, notification->outcome);
            }
            RequestAsked(gpu);
            return true;
        }
    }
    return false;
}

bool mvfxGpu_TakeBuild(mvfxGpu* gpu, mrhiComputePipelineId* pipelineOut)
{
    if (pipelineOut != nullptr)
    {
        *pipelineOut = (mrhiComputePipelineId){0};
    }
    if (gpu == nullptr || pipelineOut == nullptr || !gpu->hostBuilds)
    {
        return false;
    }
    for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
    {
        if (gpu->states[k] == KERNEL_REQUESTED && !gpu->taken[k])
        {
            gpu->taken[k] = true;
            *pipelineOut = gpu->pipelines[k];
            return true;
        }
    }
    return false;
}

mvfxGpuBudgets mvfxGetGpuBudgets(void)
{
    return (mvfxGpuBudgets){.shaders = MVFX_CONTAINER_COUNT, .pipelines = MVFX_KERNEL_COUNT};
}

mvfxGpuReadiness mvfxGpu_GetReadiness(const mvfxGpu* gpu, mvfxResult* failureOut)
{
    mvfxResult failure = mvfx_errorInvalid;
    mvfxGpuReadiness readiness = mvfx_gpuFailed;
    if (gpu != nullptr)
    {
        bool asked[MVFX_KERNEL_COUNT];
        for (int32_t k = 0; k < MVFX_KERNEL_COUNT; ++k)
        {
            asked[k] = gpu->states[k] != KERNEL_IDLE;
        }
        readiness = Readiness(gpu, asked, &failure);
    }
    if (failureOut != nullptr)
    {
        *failureOut = failure;
    }
    return readiness;
}

mvfxResult mvfxGpu_RequestEffect(mvfxGpu* gpu, const mvfxContext* context, mvfxEffectId effect)
{
    if (gpu == nullptr || context == nullptr)
    {
        return mvfx_errorInvalid;
    }
    bool needs[MVFX_KERNEL_COUNT] = {0};
    mvfxResult result = mvfxAddKernelNeeds(context, effect, needs);
    if (result == mvfx_success)
    {
        Ask(gpu, needs);
        (void)Readiness(gpu, needs, &result);
    }
    return result;
}

mvfxGpuReadiness mvfxGpu_GetEffectReadiness(const mvfxGpu* gpu, const mvfxContext* context,
                                            mvfxEffectId effect, mvfxResult* failureOut)
{
    bool needs[MVFX_KERNEL_COUNT] = {0};
    mvfxResult failure = gpu != nullptr && context != nullptr
                             ? mvfxAddKernelNeeds(context, effect, needs)
                             : mvfx_errorInvalid;
    mvfxGpuReadiness readiness =
        failure == mvfx_success ? Readiness(gpu, needs, &failure) : mvfx_gpuFailed;
    if (failureOut != nullptr)
    {
        *failureOut = failure;
    }
    return readiness;
}

mvfxResult mvfxGpu_CountEffectPipelines(const mvfxGpu* gpu, const mvfxContext* context,
                                        mvfxEffectId effect, int32_t* builtOut, int32_t* neededOut)
{
    if (builtOut != nullptr)
    {
        *builtOut = 0;
    }
    if (neededOut != nullptr)
    {
        *neededOut = 0;
    }
    if (gpu == nullptr || context == nullptr || builtOut == nullptr || neededOut == nullptr)
    {
        return mvfx_errorInvalid;
    }
    bool needs[MVFX_KERNEL_COUNT] = {0};
    mvfxResult result = mvfxAddKernelNeeds(context, effect, needs);
    for (int32_t k = 0; result == mvfx_success && k < MVFX_KERNEL_COUNT; ++k)
    {
        *neededOut += needs[k] ? 1 : 0;
        *builtOut += needs[k] && gpu->states[k] == KERNEL_BUILT ? 1 : 0;
    }
    return result;
}

mvfxResult mvfxTakeKernels(const mvfxGpu* gpu, const mvfxContext* context, mvfxEffectId effect,
                           bool needs[MVFX_KERNEL_COUNT])
{
    mvfxResult result = mvfxAddKernelNeeds(context, effect, needs);
    if (result != mvfx_success)
    {
        return result;
    }
    mvfxGpuReadiness readiness = Readiness(gpu, needs, &result);
    return readiness == mvfx_gpuReady || readiness == mvfx_gpuFailed ? result : mvfx_errorState;
}

mrhiComputePipelineId mvfxGpuPipeline(const mvfxGpu* gpu, mvfxKernel kernel)
{
    return gpu->pipelines[kernel];
}

mrhiDevice* mvfxGpuDevice(const mvfxGpu* gpu)
{
    return gpu->device;
}
