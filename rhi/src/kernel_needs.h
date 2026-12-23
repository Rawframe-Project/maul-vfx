// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Which kernels a simulation of an effect may run, from the effect's views
// alone, so that their pipelines can be asked for before one is made.

#ifndef MAUL_VFX_RHI_SRC_KERNEL_NEEDS_H
#define MAUL_VFX_RHI_SRC_KERNEL_NEEDS_H

#include "kernels.h"

#include "maul-vfx/plan.h"

// Whether an emitter's rigid bodies meet each other: they collide and
// keep body contacts.
MVFX_NODISCARD bool mvfxMeetsBodies(const mvfxEmitterView* view);

// Marks the kernels a simulation of the effect may run, whatever the
// instance, the step and the record passes the host adds; the others are
// left as they are. mvfx_success, or the status the effect is refused with.
mvfxResult mvfxAddKernelNeeds(const mvfxContext* context, mvfxEffectId effect,
                              bool needs[MVFX_KERNEL_COUNT]);

#endif
