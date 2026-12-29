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

// The form of a kernel an emitter runs: update and those of the births
// have one for particles that collide (updateColliding and the like), one
// for rigid emitters' births (killRigidBirths and the like), and update one
// for the particles a liquid gas carries (updateCarried); units have one for
// points that collide (unitsColliding), and rigid, rigidPairStart and
// killRigidBirths one for bodies of a hull (rigidHulls and the like); the kernel itself for
// any other emitter, and for a kernel without forms.
mvfxKernel mvfxFormOf(const mvfxEmitterView* view, mvfxKernel kernel);

#endif
