// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The limit of a moved particle's speed.

#ifndef MAUL_VFX_SRC_HOLD_SPEED_H
#define MAUL_VFX_SRC_HOLD_SPEED_H

#include "maul-vfx/base.h"

#include <stdbool.h>
#include <stdint.h>

// Holds velocity i of the arrays v (x, y, z) to a speed of at most
// fastest, keeping its heading: past it, scaled to fastest in binary64.
// A NaN or infinite component leaves it as it is, for the kill rules.
void mvfxHoldSpeed(float* const v[3], int32_t i, float fastest);

// Whether some of the velocities from first to end may need to be held: one
// has a component above half of fastest. A NaN is passed over, as its
// velocity is never held.
MVFX_NODISCARD bool mvfxMayBeFast(float* const v[3], int32_t first, int32_t end, float fastest);

#endif
