// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Convex hulls meeting colliders as rigid hull bodies show it, each body
// against a binary64 oracle of its gap from its hull's faces after every
// step: a ball's hull and a turned cube's rolling over big spheres, never
// sinking into them by more than 2e-5 and touching them at the end; a
// cube's hull dropped on its edge, a ball's hull, and both scaled
// unevenly, falling onto a box collider, never under its top by more than
// 2e-5 and resting on it; a tetrahedron inside a sphere, found nearest it
// across a triangle's edge, pushed out in one step.

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/context.h"
#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/mesh.h"
#include "maul-vfx/plan.h"

#include <math.h>
#include <string.h>

// The most a body sinks into its collider, and is off it at the end. Every
// body here stays within 3e-6 of its collider; a nearest-point search
// ended a hundredth short sinks one by 8.5e-4 or more.
#define GAP 2e-5

static const float s_cube[24] = {-0.5f, -0.5f, -0.5f, 0.5f,  -0.5f, -0.5f, -0.5f, 0.5f,
                                 -0.5f, 0.5f,  0.5f,  -0.5f, -0.5f, -0.5f, 0.5f,  0.5f,
                                 -0.5f, 0.5f,  -0.5f, 0.5f,  0.5f,  0.5f,  0.5f,  0.5f};

// 60 points on a ball of radius 0.5 (a Fibonacci sphere): every one a
// vertex of their hull.
static float s_ball[3 * 60];

static void MakeBall(void)
{
    for (int32_t i = 0; i < 60; ++i)
    {
        float y = 1.0f - (2.0f * (float)i + 1.0f) / 60.0f;
        float r = sqrtf(1.0f - y * y);
        float angle = 2.3999632f * (float)i;
        s_ball[3 * i] = 0.5f * r * cosf(angle);
        s_ball[3 * i + 1] = 0.5f * y;
        s_ball[3 * i + 2] = 0.5f * r * sinf(angle);
    }
}

static double Dot(const double a[3], const double b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// The squared distance from p to the segment from a along way.
static double SegmentDistance(const double p[3], const double a[3], const double way[3])
{
    const double off[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    double t = fmin(fmax(Dot(off, way) / Dot(way, way), 0.0), 1.0);
    const double left[3] = {off[0] - t * way[0], off[1] - t * way[1], off[2] - t * way[2]};
    return Dot(left, left);
}

// The squared distance from p to triangle a b c: the least to its edges, or
// to a + u ab + w ac where the way there is square to both, if that is
// within; the two equations solved for u and w.
static double TriangleDistance(const double p[3], const double a[3], const double b[3],
                               const double c[3])
{
    const double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double ac[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double bc[3] = {c[0] - b[0], c[1] - b[1], c[2] - b[2]};
    const double ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    double least =
        fmin(SegmentDistance(p, a, ab), fmin(SegmentDistance(p, a, ac), SegmentDistance(p, b, bc)));
    double area = Dot(ab, ab) * Dot(ac, ac) - Dot(ab, ac) * Dot(ab, ac);
    double u = (Dot(ap, ab) * Dot(ac, ac) - Dot(ap, ac) * Dot(ab, ac)) / area;
    double w = (Dot(ap, ac) * Dot(ab, ab) - Dot(ap, ab) * Dot(ab, ac)) / area;
    if (u >= 0.0 && w >= 0.0 && u + w <= 1.0)
    {
        const double off[3] = {ap[0] - u * ab[0] - w * ac[0], ap[1] - u * ab[1] - w * ac[1],
                               ap[2] - u * ab[2] - w * ac[2]};
        least = fmin(least, Dot(off, off));
    }
    return least;
}

// v turned by quaternion q (x, y, z, w).
static void Rotate(const float q[4], const double v[3], double out[3])
{
    const double x = (double)q[0];
    const double y = (double)q[1];
    const double z = (double)q[2];
    const double w = (double)q[3];
    const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]),
                         2.0 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + (y * t[2] - z * t[1]);
    out[1] = v[1] + w * t[1] + (z * t[0] - x * t[2]);
    out[2] = v[2] + w * t[2] + (x * t[1] - y * t[0]);
}

// A body's gap from a collider: for a sphere, the distance from its center
// to the hull's faces less its radius; for a box (unturned), the hull's
// lowest vertex over its top. The hull is the view's, scaled by the body's
// size, turned by its orientation and placed at its position.
static double Gap(const mvfxEmitterView* view, const TestParticle* body,
                  const mvfxCollider* collider)
{
    double world[MVFX_MAX_HULL_VERTICES][3];
    for (int32_t v = 0; v < view->hullVertexCount; ++v)
    {
        double local[3];
        for (int32_t k = 0; k < 3; ++k)
        {
            local[k] = (double)(view->hullVertices[3 * v + k] * body->size[k]);
        }
        Rotate(body->orientation, local, world[v]);
        for (int32_t k = 0; k < 3; ++k)
        {
            world[v][k] += (double)body->position[k];
        }
    }
    if (collider->kind == mvfx_colliderBox)
    {
        double lowest = (double)INFINITY;
        for (int32_t v = 0; v < view->hullVertexCount; ++v)
        {
            lowest = fmin(lowest, world[v][1]);
        }
        return lowest - (double)(collider->center[1] + collider->halfExtents[1]);
    }
    const double center[3] = {(double)collider->center[0], (double)collider->center[1],
                              (double)collider->center[2]};
    double nearest = (double)INFINITY;
    for (int32_t f = 0; f < view->hullFaceCount; ++f)
    {
        const int32_t first = view->hullFaceStart[f];
        for (int32_t j = first + 1; j + 1 < view->hullFaceStart[f + 1]; ++j)
        {
            nearest = fmin(nearest, TriangleDistance(center, world[view->hullLoop[first]],
                                                     world[view->hullLoop[j]],
                                                     world[view->hullLoop[j + 1]]));
        }
    }
    return sqrt(nearest) - (double)collider->radius;
}

static mvfxContext* s_context;
static mvfxInstanceId s_instance;
static mvfxEmitterView s_view;

// A context of its own, a hull of points sized and turned, as one rigid
// body at place, still, meeting a collider with or without gravity; the
// hull's center in mesh coordinates in center when it is not NULL. The
// context stays open for the caller to step and destroy.
static void Play(const float* points, int32_t count, const float size[3], const float turn[3],
                 const mvfxCollider* collider, bool gravity, const double place[3])
{
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &s_context) == mvfx_success, "context");
    mvfxMeshDef meshDef = mvfxDefaultMeshDef();
    meshDef.positions = points;
    meshDef.vertexCount = count;
    mvfxMeshId mesh = {0};
    CHECK(mvfxCreateMesh(s_context, &meshDef, &mesh) == mvfx_success, "mesh");
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.rate = 0.0f;
    emitter.capacity = 1;
    emitter.hostSpawnCapacity = 1;
    emitter.lifetime = mvfxMakeRangeSource(1000.0f, 1000.0f);
    emitter.motion.gravity[1] = gravity ? -9.81f : 0.0f;
    emitter.size = (mvfxVectorSource){.kind = mvfx_sourceRange,
                                      .min = {size[0], size[1], size[2]},
                                      .max = {size[0], size[1], size[2]}};
    emitter.orientationMode = mvfx_orientationEuler;
    emitter.orientation = (mvfxVectorSource){.kind = mvfx_sourceRange,
                                             .min = {turn[0], turn[1], turn[2]},
                                             .max = {turn[0], turn[1], turn[2]}};
    emitter.rigid = (mvfxRigidDef){.enable = true,
                                   .shape = mvfx_rigidHull,
                                   .density = 1.0f,
                                   .substeps = 8,
                                   .staticFriction = 0.6f,
                                   .dynamicFriction = 0.4f,
                                   .hull = mesh};
    emitter.collision.enable = true;
    emitter.colliders = collider;
    emitter.colliderCount = 1;
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = &emitter;
    def.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(s_context, &def, &effect, NULL) == mvfx_success, "effect");
    CHECK(mvfxEffect_GetEmitterView(s_context, effect, 0, &s_view) == mvfx_success, "view");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    CHECK(mvfxCreateInstance(s_context, &instanceDef, &s_instance) == mvfx_success, "instance");
    const float still[3] = {0.0f, 0.0f, 0.0f};
    mvfxSpawnRequest request = {.count = 1, .positions = place, .velocities = still};
    CHECK(mvfxInstance_Spawn(s_context, s_instance, 0, &request) == mvfx_success, "spawned");
}

// The body's gap from the collider after a step of 1/60 s.
static double StepGap(const mvfxCollider* collider)
{
    CHECK(mvfxContext_StepTicks(s_context, MVFX_TICKS_PER_SECOND / 60) == mvfx_success, "step");
    TestParticle body;
    CHECK(ReadParticles(s_context, s_instance, 0, &body, 1) == 1, "a body");
    return Gap(&s_view, &body, collider);
}

// A hull of points, sized and turned, dropped from 0.6 onto a collider with
// gravity and stepped 5 s: whether it never sank more than GAP into it and
// ended within GAP of it.
static bool Drops(const float* points, int32_t count, const float size[3], const float turn[3],
                  const mvfxCollider* collider)
{
    static const double place[3] = {0.0, 0.6, 0.0};
    Play(points, count, size, turn, collider, true, place);
    double deepest = 0.0;
    double gap = (double)INFINITY;
    for (int32_t i = 0; i < 300; ++i)
    {
        gap = StepGap(collider);
        deepest = fmin(deepest, gap);
    }
    mvfxDestroyContext(s_context);
    return deepest >= -GAP && fabs(gap) <= GAP;
}

static void TestOnSpheres(void)
{
    // A ball's hull and a turned cube's on spheres of radius 8 and 16,
    // their tops at the origin: each rolls but stays on.
    static const float unit[3] = {1.0f, 1.0f, 1.0f};
    static const float turn[3] = {0.2f, 0.3f, 0.1f};
    bool held = true;
    for (int32_t radius = 8; radius <= 16; radius *= 2)
    {
        const mvfxCollider sphere = {.kind = mvfx_colliderSphere,
                                     .center = {0.0f, -(float)radius, 0.0f},
                                     .radius = (float)radius};
        held = held && Drops(s_ball, 60, unit, turn, &sphere);
        held = held && Drops(s_cube, 8, unit, turn, &sphere);
    }
    CHECK(held, "on spheres by the distance to their centers");
}

static void TestOnATable(void)
{
    // A cube's hull turned onto its edge, a ball's hull, and each scaled to
    // 1.5 by 0.7 by 1 (a hull's planes scale by the inverse), dropped onto
    // a box whose top is at the origin.
    static const mvfxCollider table = {.kind = mvfx_colliderBox,
                                       .center = {0.0f, -0.5f, 0.0f},
                                       .halfExtents = {4.0f, 0.5f, 4.0f},
                                       .rotation = {0.0f, 0.0f, 0.0f, 1.0f}};
    static const float unit[3] = {1.0f, 1.0f, 1.0f};
    static const float uneven[3] = {1.5f, 0.7f, 1.0f};
    static const float edge[3] = {0.2f, 0.3f, 0.785398f};
    static const float turn[3] = {0.2f, 0.3f, 0.1f};
    bool held = Drops(s_cube, 8, unit, edge, &table) && Drops(s_ball, 60, unit, turn, &table) &&
                Drops(s_cube, 8, uneven, turn, &table) && Drops(s_ball, 60, uneven, turn, &table);
    CHECK(held, "on a table by its top");
}

static void TestThroughAnEdge(void)
{
    // A tetrahedron A B C E 0.106 inside a sphere of radius 1, unturned,
    // without gravity: its face A B C is nearest the center, at a point of
    // its edge A C 0.894 away. Pushed out in one step. A nearest-point
    // search that took edge A B for A C found it farther than the radius
    // and left it inside.
    static const float points[12] = {-2.0f, 2.0f, 0.0f, 2.2f, 1.5f,  0.0f,
                                     1.0f,  0.5f, 0.0f, 0.4f, 1.33f, 3.0f};
    static const mvfxCollider sphere = {
        .kind = mvfx_colliderSphere, .center = {0.0f, 0.0f, 0.0f}, .radius = 1.0f};
    static const float unit[3] = {1.0f, 1.0f, 1.0f};
    static const float square[3] = {0.0f, 0.0f, 0.0f};
    // The body's place, the hull's center: its points where the mesh has
    // them.
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxMeshDef meshDef = mvfxDefaultMeshDef();
    meshDef.positions = points;
    meshDef.vertexCount = 4;
    mvfxMeshId mesh = {0};
    CHECK(mvfxCreateMesh(context, &meshDef, &mesh) == mvfx_success, "mesh");
    bool hull = false;
    float center[3] = {0.0f, 0.0f, 0.0f};
    CHECK(mvfxMesh_GetHullCenter(context, mesh, &hull, center) == mvfx_success && hull, "center");
    mvfxDestroyContext(context);
    const double place[3] = {(double)center[0], (double)center[1], (double)center[2]};
    Play(points, 4, unit, square, &sphere, false, place);
    const TestParticle start = {.position = {center[0], center[1], center[2]},
                                .size = {1.0f, 1.0f, 1.0f},
                                .orientation = {0.0f, 0.0f, 0.0f, 1.0f}};
    const double inside = Gap(&s_view, &start, &sphere);
    const double out = StepGap(&sphere);
    mvfxDestroyContext(s_context);
    CHECK(fabs(inside + 0.1056) <= 1e-3 && out >= -GAP, "pushed out across a triangle's edge");
}

int main(void)
{
    MakeBall();
    TestOnSpheres();
    TestOnATable();
    TestThroughAnEdge();
    return s_failures == 0 ? 0 : 1;
}
