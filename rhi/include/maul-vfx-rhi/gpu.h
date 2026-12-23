// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The GPU part, the optional target maul-vfx-rhi: effects simulated with
// Maul RHI on the host's device. A GPU object holds the part's kernels,
// whose pipelines a native driver builds on the calling thread, inside
// mvfxGpu_RequestEffect and mvfxGpu_Notify, and a browser on its own: the
// host requests an effect's, then passes the device's notifications to
// mvfxGpu_Notify until mvfxGpu_IsEffectReady. The core never depends on it; it is a static library,
// whose functions MVFX_RHI_API marks.

#ifndef MAUL_VFX_RHI_GPU_H
#define MAUL_VFX_RHI_GPU_H

#include "maul-rhi/device.h"
#include "maul-rhi/frame.h"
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
    } mvfxGpuDef;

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
    ///         status where the family shares it (`mvfx_errorCapacity`,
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
    /// asked for, which a native driver builds before this returns. A
    /// request the device refuses here leaves the object never ready, as a
    /// pipeline that failed does.
    ///
    /// @param gpu           The object.
    /// @param notification  A notification from mrhiDevice_TakeNotification.
    /// @return Whether it answered one of the object's requests (another
    ///         owner's notifications are the host's to route).
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API bool mvfxGpu_Notify(mvfxGpu* gpu, const mrhiDeviceNotification* notification);

    /// Returns whether every pipeline asked for is built: with nothing asked
    /// for, true.
    ///
    /// @param gpu  The object.
    /// @return Whether it is ready; false for NULL, a pipeline that failed,
    ///         or a request the device refused.
    /// @par Thread safety
    /// Safe from any thread; the device is used by one thread at a time.
    MVFX_RHI_API bool mvfxGpu_IsReady(const mvfxGpu* gpu);

    /// Requests the pipelines an effect needs and no earlier request asked
    /// for. The object holds at most 32 of the device's requests
    /// unanswered: each answer mvfxGpu_Notify takes requests the next.
    /// A native driver builds a pipeline inside its request, so this
    /// returns once those it requests are built. Without a kept pipeline
    /// cache that takes seconds or more: call it where the program may
    /// wait, not in a frame. A browser builds them while the page runs.
    ///
    /// @param gpu      The object.
    /// @param context  The context of the effect.
    /// @param effect   The effect.
    /// @return `mvfx_success`, also when nothing was left to request;
    ///         `mvfx_errorInvalid` for a NULL argument; `mvfx_errorStale`
    ///         for an effect that is gone; when the device refuses a
    ///         pipeline, as mvfxCreateGpu, and the object is never ready
    ///         then.
    /// @par Thread safety
    /// Safe from any thread; the context and the device are used by
    /// one thread at a time.
    MVFX_NODISCARD MVFX_RHI_API mvfxResult mvfxGpu_RequestEffect(mvfxGpu* gpu,
                                                                 const mvfxContext* context,
                                                                 mvfxEffectId effect);

    /// Returns whether every pipeline an effect needs is built, so that
    /// mvfxCreateGpuSim takes an instance of it.
    ///
    /// @param gpu      The object.
    /// @param context  The context of the effect.
    /// @param effect   The effect.
    /// @return Whether they are; false for a NULL argument, an effect that
    ///         is gone or was not requested, or a pipeline that failed.
    /// @par Thread safety
    /// Safe from any thread; the context is used by one thread at a time.
    MVFX_RHI_API bool mvfxGpu_IsEffectReady(const mvfxGpu* gpu, const mvfxContext* context,
                                            mvfxEffectId effect);

    // What a GPU object holds of its device's budgets (mrhiDeviceBudgets)
    // from its creation to its destruction. A later release may add fields
    // at the end.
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
