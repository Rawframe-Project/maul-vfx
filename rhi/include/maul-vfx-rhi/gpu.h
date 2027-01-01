// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The GPU part, the optional target maul-vfx-rhi: effects simulated with
// Maul RHI on the host's device. A GPU object holds the part's kernels,
// whose pipelines a native driver builds on the calling thread, inside
// mvfxGpu_RequestEffect and mvfxGpu_Notify, or on threads the host chooses
// (mvfxGpuDef.hostBuilds), and a browser on its own: the host requests an effect's, then passes the
// device's notifications to mvfxGpu_Notify while mvfxGpu_GetEffectReadiness says they are building.
// The core never depends on it; it is a static library, whose functions
// MVFX_RHI_API marks.

#ifndef MAUL_VFX_RHI_GPU_H
#define MAUL_VFX_RHI_GPU_H

#include "maul-rhi/device.h"
#include "maul-rhi/frame.h"
#include "maul-rhi/pipeline.h"
#include "maul-vfx/base.h"
#include "maul-vfx/effect.h"

#include <stdbool.h>
#include <stdint.h>

#define MVFX_RHI_API extern

#ifdef __cplusplus
extern "C"
{
#endif

    // The part's kernels on a device.
    typedef struct mvfxGpu mvfxGpu;

    // How a GPU object is made. Build it with mvfxDefaultGpuDef. It is a
    // root def: mvfxCreateGpu takes no other object of the library, so the
    // def carries the ABI version.
    typedef struct mvfxGpuDef
    {
        uint32_t cookie;
        // MVFX_ABI_VERSION of the headers the program was built with; the
        // cookie and this stay the first two fields in every version, so
        // that mvfxCreateGpu can refuse a def of another layout.
        uint32_t version;
        // Its memory, taken at creation and given back at destruction; its
        // functions call none of the part's functions.
        mvfxAllocator allocator;
        // The device it runs on; the object does not own it, and the device
        // outlives it.
        mrhiDevice* device;
        // Whether creation requests every kernel's pipeline, rather than
        // each effect's as mvfxGpu_RequestEffect names it. A driver that
        // keeps no cache takes minutes for all of them.
        bool allKernels;
        // Whether the host builds the pipelines, on threads it chooses:
        // the object then only makes them, and mvfxGpu_TakeBuild hands them
        // out. Without it a native driver builds each inside the call that
        // requests it.
        bool hostBuilds;
    } mvfxGpuDef;

    // How far the pipelines of an effect, or of a whole object, are.
    typedef int32_t mvfxGpuReadiness;
    enum
    {
        // Some were never asked for (mvfxGpu_RequestEffect).
        mvfx_gpuNotRequested = 0,
        // All were asked for, and the device has not answered for each.
        mvfx_gpuBuilding = 1,
        // All are built.
        mvfx_gpuReady = 2,
        // One failed to build, or the device refused it. It stays failed
        // until an effect that needs it is requested again; effects that
        // do not need it are not touched.
        mvfx_gpuFailed = 3
    };

// The cookie of a GPU def, which its default sets and mvfxCreateGpu
// checks.
#define MVFX_GPU_DEF_COOKIE 0x6D766770u

    /// Returns the default GPU def: the C library's allocation, no device.
    ///
    /// The default is built in the program from the headers it includes,
    /// so the version it stamps is the program's.
    ///
    /// @return The def, with a valid cookie and version.
    /// @par Thread safety
    /// Safe from any thread.
    static inline mvfxGpuDef mvfxDefaultGpuDef(void)
    {
#ifdef __cplusplus
        mvfxGpuDef def = {};
#else
    mvfxGpuDef def = {0};
#endif
        def.cookie = MVFX_GPU_DEF_COOKIE;
        def.version = MVFX_ABI_VERSION;
        return def;
    }

    /// Creates a GPU object: the part's kernels as shaders. Their pipelines
    /// come with the effects that need them (mvfxGpu_RequestEffect), or all
    /// at once for a def with `allKernels`, as if every effect were
    /// requested here.
    ///
    /// @param def     The def, from mvfxDefaultGpuDef, naming a device.
    /// @param gpuOut  Receives the object; NULL on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument or a
    ///         def without its cookie; then `mvfx_errorVersion` for a def
    ///         stamped by headers of another ABI version than the
    ///         library's, before anything else of it is read;
    ///         `mvfx_errorInvalid` for a def without a device or an
    ///         allocator with one of its two functions alone;
    ///         `mvfx_errorCapacity` when the allocator fails; when the
    ///         device refuses a kernel's shader or pipeline, Maul RHI's
    ///         status where the family shares it (`mvfx_errorCapacity` for a
    ///         budget or memory that ran out,
    ///         `mvfx_errorUnsupported`, `mvfx_errorState` for a device not
    ///         ready yet, `mvfx_errorBusy` for a call from inside the
    ///         device's allocator), `mvfx_errorPlatform` otherwise.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxCreateGpu(const mvfxGpuDef* def, mvfxGpu** gpuOut);

    /// Destroys a GPU object: its pipelines and shaders. No frame of the
    /// device may still use them.
    ///
    /// @param gpu  The object; NULL does nothing.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API void mvfxDestroyGpu(mvfxGpu* gpu);

    /// Takes a device notification: a pipeline of the object built, or
    /// failed to build; then requests the next kernels' pipelines of those
    /// asked for, which a native driver builds before this returns unless
    /// the host builds them (mvfxGpu_TakeBuild hands them out). A
    /// pipeline that failed, or a request the device refuses here, shows in
    /// the readiness of the effects that need it, and of no other.
    ///
    /// @param gpu           The object.
    /// @param notification  A notification from mrhiDevice_TakeNotification.
    /// @return Whether it answered one of the object's requests (another
    ///         owner's notifications are the host's to route).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API bool mvfxGpu_Notify(mvfxGpu* gpu, const mrhiDeviceNotification* notification);

    /// Takes the next pipeline the host is to build, of an object made with
    /// `hostBuilds`: the host gives its id to a thread of its own, which
    /// calls mrhiComputePipeline_Build with it and the device. That may run
    /// while this thread uses the device and beside other builds. The answer
    /// comes as any other, through mvfxGpu_Notify. Call it until it gives
    /// none, after mvfxGpu_RequestEffect and again after answers came: the
    /// object makes at most 32 ahead. A pipeline taken and never built keeps
    /// its effects building. End the builds before the device is destroyed;
    /// destroying the object does not wait for them, and one that begins
    /// after it only returns a status.
    ///
    /// @param gpu          The object.
    /// @param pipelineOut  Receives the pipeline; a null id when none waits.
    /// @return Whether it gave one; false for a NULL argument and for an
    ///         object without `hostBuilds`.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API bool mvfxGpu_TakeBuild(mvfxGpu* gpu, mrhiComputePipelineId* pipelineOut);

    /// Returns how far the pipelines asked for so far are, together: with
    /// nothing asked for, ready. For a def with `allKernels`, and to know
    /// when the device's pipeline cache is worth keeping.
    ///
    /// @param gpu         The object.
    /// @param failureOut  Optional: receives why the first that failed did,
    ///                    as mvfxGpu_RequestEffect gives it; `mvfx_success`
    ///                    when none did; `mvfx_errorInvalid` for a NULL gpu.
    /// @return The readiness, never `mvfx_gpuNotRequested`;
    ///         `mvfx_gpuFailed` for NULL.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API mvfxGpuReadiness mvfxGpu_GetReadiness(const mvfxGpu* gpu, mvfxResult* failureOut);

    /// Requests the pipelines an effect needs that are not built or on their
    /// way. One that failed is requested anew, so a host calls this again
    /// once it has mended the reason, such as a full pipeline budget. The
    /// object holds at most 32 of the device's requests unanswered: each
    /// answer mvfxGpu_Notify takes requests the next. Without `hostBuilds`
    /// a native driver builds a pipeline inside its request, so this
    /// returns once those it requests are built. Without a kept pipeline
    /// cache that takes seconds or more: call it where the program may
    /// wait, not in a frame. With `hostBuilds` it returns at once, and
    /// mvfxGpu_TakeBuild hands the pipelines out. A browser builds them
    /// while the page runs.
    ///
    /// @param gpu      The object.
    /// @param context  The context of the effect.
    /// @param effect   The effect.
    /// @return `mvfx_success`, also when nothing was left to request;
    ///         `mvfx_errorInvalid` for a NULL argument; `mvfx_errorStale`
    ///         for an effect that is gone; when the device refuses one of
    ///         its pipelines, a status as mvfxCreateGpu's, the others
    ///         requested still. One that fails to build later, as the
    ///         device answers, shows in mvfxGpu_GetEffectReadiness.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by
    /// one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpu_RequestEffect(mvfxGpu* gpu,
                                                                 const mvfxContext* context,
                                                                 mvfxEffectId effect);

    /// Returns how far the pipelines an effect needs are. Once it is ready
    /// mvfxCreateGpuSim takes an instance of it. A host waits only while it
    /// says building: a failure stays until the effect is requested again.
    ///
    /// @param gpu         The object.
    /// @param context     The context of the effect.
    /// @param effect      The effect.
    /// @param failureOut  Optional: receives why the first that failed did,
    ///                    as mvfxGpu_RequestEffect gives it; `mvfx_success`
    ///                    when none did.
    /// @return The readiness; `mvfx_gpuFailed` with `mvfx_errorInvalid` for
    ///         a NULL gpu or context, or `mvfx_errorStale` for an effect
    ///         that is gone.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by
    /// one thread at a time.
    MVFX_RHI_API mvfxGpuReadiness mvfxGpu_GetEffectReadiness(const mvfxGpu* gpu,
                                                             const mvfxContext* context,
                                                             mvfxEffectId effect,
                                                             mvfxResult* failureOut);

    /// Counts the pipelines an effect needs and those of them built, for a
    /// loading screen to show. A pipeline counts as built once mvfxGpu_Notify
    /// has taken the device's answer; one that failed or was never built does
    /// not count. Call this on the thread that calls mvfxGpu_RequestEffect and
    /// mvfxGpu_Notify. The count tells how many are left and not how
    /// long they take: without a kept pipeline cache a few take seconds each,
    /// most a fraction of one. Whether the effect may run is for
    /// mvfxGpu_GetEffectReadiness to say, which also tells of a failure.
    ///
    /// @param gpu        The object.
    /// @param context    The context of the effect.
    /// @param effect     The effect.
    /// @param builtOut   Receives how many are built; 0 on failure.
    /// @param neededOut  Receives how many it needs, those it shares with
    ///                   other effects among them; 0 on failure.
    /// @return `mvfx_success`; `mvfx_errorInvalid` for a NULL argument;
    ///         `mvfx_errorStale` for an effect that is gone.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by
    /// one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpu_CountEffectPipelines(const mvfxGpu* gpu,
                                                                        const mvfxContext* context,
                                                                        mvfxEffectId effect,
                                                                        int32_t* builtOut,
                                                                        int32_t* neededOut);

    // What a GPU object holds of its device's budgets (mrhiDeviceBudgets)
    // from its creation to its destruction; a pipeline a thread of the
    // host's still builds then keeps its place until that build has ended
    // and the device has begun a frame or its notifications were taken. A
    // later release may add fields at the end.
    typedef struct mvfxGpuBudgets
    {
        // Shaders, of mrhiDeviceBudgets' shaders.
        uint32_t shaders;
        // Compute pipelines, of mrhiDeviceBudgets' pipelines.
        uint32_t pipelines;
    } mvfxGpuBudgets;

    /// Returns what a GPU object of this library holds of its device's
    /// budgets: a device that holds n objects needs n times each, beside
    /// what the host makes on it. A call rather than constants, so a host
    /// sizes its budgets for the library it runs with.
    ///
    /// @return The object's shaders and pipelines.
    /// @par Thread safety
    /// Safe from any thread.
    MVFX_RHI_API mvfxGpuBudgets mvfxGetGpuBudgets(void);

#ifdef __cplusplus
}
#endif

#endif
