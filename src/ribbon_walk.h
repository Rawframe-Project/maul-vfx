// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A chain of particles walked along its curve: the places of its points
// and of the pieces between them, for the ribbons' output (ribbon.c).

#ifndef MAUL_VFX_SRC_RIBBON_WALK_H
#define MAUL_VFX_SRC_RIBBON_WALK_H

#include "output.h"

// The places about a segment, from the point before its start to the one
// after its end (each with a fourth number of 0, so that they are worked
// on four at once), and their distances' square roots (once a spline has
// needed them): the next segment's are these moved on by one.
typedef struct mvfxStretch
{
    int32_t segment;
    bool rooted;
    double places[4][4];
    double roots[3];
} mvfxStretch;

// The most places of a chain kept from its measuring: a trail behind a
// moving thing has some dozens.
#define MVFX_CHAIN_KEPT 256

// A chain being written: the source of its records, the particles of its
// ribbon in order, the view, its length in the world and its points.
typedef struct mvfxChain
{
    const mvfxRecordSource* source;
    const mvfxCompiledEmitter* compiled;
    const mvfxView* view;
    const uint32_t* particles;
    int32_t particleCount;
    // Its points through particles: the particles, and a pinned head
    // after them.
    int32_t count;
    bool head;
    double headPlace[3];
    double length;
    int64_t points;
    // A plexus link: straight, facing the eye, along from 0 to 1, of the
    // plexus width, its alpha times fade.
    bool link;
    float fade;
    // The segment last walked, or NULL for a link, whose two points are
    // read as they are.
    mvfxStretch* stretch;
    // The first MVFX_CHAIN_KEPT places measured, so that a chain no longer
    // is walked once; NULL keeps none.
    double (*kept)[3];
} mvfxChain;

// A place along a chain: segment s from particle s to s + 1, piece q of
// its pieces; the last particle as segment count - 1, piece 0.
typedef struct mvfxWalk
{
    int32_t s;
    int32_t q;
    int32_t pieces;
} mvfxWalk;

double mvfxPlaceDistance(const double a[3], const double b[3]);

// The particle point j takes its values from: its own, or for the head the
// youngest's.
int32_t mvfxChainParticle(const mvfxChain* chain, int32_t j);

// Point j's place in the world, j within the chain.
void mvfxChainPlace(const mvfxChain* chain, int32_t j, double out[3]);

// A chain's first place, and the next along; past the last particle, s is
// count.
mvfxWalk mvfxFirstWalk(const mvfxChain* chain);
void mvfxAdvanceWalk(const mvfxChain* chain, mvfxWalk* walk);

// How far along its segment a place lies.
double mvfxWalkFraction(const mvfxWalk* walk);

// The place in the world of a measured chain's point g, which walk is at.
void mvfxPointPlace(const mvfxChain* chain, const mvfxWalk* walk, int64_t g, double out[3]);

// Counts a chain's points and its length over them.
void mvfxMeasureChain(mvfxChain* chain);

#endif
