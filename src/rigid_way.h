// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where a straight way (a capsule's core) lies deepest in a box.

#ifndef MAUL_VFX_SRC_RIGID_WAY_H
#define MAUL_VFX_SRC_RIGID_WAY_H

// The place from 0 to 1 where the way from a, d long, lies deepest in a box
// of half extents h about the origin, or nearest to one it does not enter:
// the middle of the stretch that lies within slack (above 0) of the
// deepest. The distance bends one way only along it, so the stretch's ends
// move without a leap as the way turns, where the deepest place itself
// leaps from one end of a level run to the other.
float mvfxDeepestOnWay(const float h[3], const float a[3], const float d[3], float slack);

#endif
