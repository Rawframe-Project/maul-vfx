// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "bounce.h"

#include "elementary.h"

#include <math.h>

// A particle lying on a surface loses its friction's share of its speed
// along it each so many seconds.
#define SLIDE_SECONDS (1.0f / 60.0f)

// What is left of a flight: where it goes on from and how fast, the seconds
// left, and the modules' share of the way over them.
typedef struct Leg
{
    float from[3];
    float velocity[3];
    float left;
    float moved[3];
} Leg;

static float Dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

float mvfxSlideDrag(float friction)
{
    return friction < 1.0f ? (float)(-60.0 * mvfxLogDouble(1.0 - (double)friction)) : INFINITY;
}

// How far off a surface at a point a particle goes on from, so that the next
// test does not meet it again.
static float HairAt(const float p[3])
{
    return 1e-6f * (1.0f + fabsf(p[0]) + fabsf(p[1]) + fabsf(p[2]));
}

// The seconds of a leg to its touch: where its way, bent by its mean
// acceleration, crosses the plane of the contact its chord has, d above it
// at a speed w away; the chord's own share where the way does not cross it
// within the leg.
static float TouchTime(float d, float w, float a, float left, float chord)
{
    float inside = w * w - 2.0f * a * d;
    float root = sqrtf(inside);
    float t = w > 0.0f ? (w + root) / -a : 2.0f * d / (root - w);
    t = w == 0.0f && d == 0.0f ? 0.0f : t;
    // A NaN fails too.
    return t >= 0.0f && t <= left ? t : chord;
}

// Whether a leg lies on the surface of its hit from the start: held there by
// its acceleration, and no higher above it, nor rising or sinking faster,
// than a few hairs' fall.
MVFX_NODISCARD static bool LiesFrom(const Leg* leg, const mvfxContact* hit, const float a[3])
{
    const float* n = hit->normal;
    const float off[3] = {leg->from[0] - hit->point[0], leg->from[1] - hit->point[1],
                          leg->from[2] - hit->point[2]};
    float share = leg->left > 0.0f ? 1.0f / leg->left : 0.0f;
    float into = Dot(leg->velocity, n) + Dot(leg->moved, n) * share;
    float pull = -Dot(a, n);
    float fallen = into * into + 2.0f * pull * Dot(off, n);
    return pull > 0.0f && fallen <= 8.0f * pull * HairAt(leg->from);
}

// Takes a leg, whose velocity at the span's end is ending, to its touch of
// hit: its place on the surface, its velocity and the seconds left there.
static void GoToTouch(Leg* leg, const float ending[3], const mvfxContact* hit)
{
    const float* n = hit->normal;
    float share = leg->left > 0.0f ? 1.0f / leg->left : 0.0f;
    float a[3];
    float v[3];
    float off[3];
    for (int32_t k = 0; k < 3; ++k)
    {
        a[k] = (ending[k] - leg->velocity[k]) * share;
        v[k] = leg->velocity[k] + leg->moved[k] * share;
        off[k] = leg->from[k] - hit->point[k];
    }
    float d = Dot(off, n);
    float chord = hit->t * leg->left;
    // A start behind the surface touches at once, where the test put it.
    bool bends = hit->t > 0.0f && d >= 0.0f;
    float t = bends ? TouchTime(d, Dot(v, n), Dot(a, n), leg->left, chord) : chord;
    float rest = leg->left - t;
    for (int32_t k = 0; k < 3; ++k)
    {
        off[k] += v[k] * t + 0.5f * a[k] * t * t;
    }
    float above = Dot(off, n);
    for (int32_t k = 0; k < 3; ++k)
    {
        leg->from[k] = hit->point[k] + (t != chord ? off[k] - above * n[k] : 0.0f);
        leg->velocity[k] += a[k] * t;
        leg->moved[k] *= rest * share;
    }
    leg->left = rest;
}

// A vector bounced off a surface: its part into it reversed by
// restitution, its part along it kept by a share.
static void Bounce(float restitution, float keep, const float n[3], float v[3])
{
    float into = Dot(v, n);
    float normal = into < 0.0f ? -restitution * into : into;
    for (int32_t k = 0; k < 3; ++k)
    {
        float along = v[k] - into * n[k];
        v[k] = normal * n[k] + keep * along;
    }
}

// Takes a vector's part along a normal out.
static void Flatten(const float n[3], float v[3])
{
    float part = Dot(v, n);
    for (int32_t k = 0; k < 3; ++k)
    {
        v[k] -= part * n[k];
    }
}

// The drag of a particle that lies on a surface, whose own is drag: with the
// slide's, which holds it at INFINITY.
static double LyingDrag(const mvfxSurface* surface, double drag)
{
    return drag + (isinf(surface->slideDrag) ? 0.0 : (double)surface->slideDrag);
}

void mvfxShareLying(mvfxSurface* surface, double drag, double seconds)
{
    surface->lyingDrag = LyingDrag(surface, drag);
    // As a flight's seconds are held.
    surface->lying = mvfxDragFactorsOf(surface->lyingDrag, (double)(float)seconds);
}

// Flies a leg to the span's end by its drag's factors: its place and
// velocity there.
static void FlyOn(const Leg* leg, const float a[3], mvfxDragFactors f, float place[3],
                  float velocity[3])
{
    for (int32_t k = 0; k < 3; ++k)
    {
        place[k] = leg->from[k] + (leg->velocity[k] * f.carry + a[k] * f.push + leg->moved[k]);
        velocity[k] = leg->velocity[k] * f.decay + a[k] * f.carry;
    }
}

// Lets a leg lie on a surface: nothing of it goes into or off it, and
// along it the slide's drag slows it, all of it at INFINITY.
static void LieOn(Leg* leg, const float n[3], float slideDrag, float a[3])
{
    Flatten(n, leg->velocity);
    Flatten(n, leg->moved);
    Flatten(n, a);
    bool held = isinf(slideDrag);
    for (int32_t k = 0; k < 3; ++k)
    {
        leg->velocity[k] = held ? 0.0f : leg->velocity[k];
        leg->moved[k] = held ? 0.0f : leg->moved[k];
        a[k] = held ? 0.0f : a[k];
    }
}

// What a touch keeps of the speed along a surface: 1 - friction, but no
// more lost than a particle lying there loses over the flight from its last
// touch: so the ever shorter bounces before it lies lose together what
// lying as long would.
static float KeptAlong(const mvfxSurface* surface, float flight)
{
    return flight >= SLIDE_SECONDS || surface->response->friction == 1.0f
               ? 1.0f - surface->response->friction
               : (float)mvfxExpDouble(-(double)surface->slideDrag * (double)flight);
}

// Whether a leg that has touched a surface comes to lie on it within the
// span: its bounces off a pull, each a restitution of the last one's time,
// end after the first's over 1 - restitution.
MVFX_NODISCARD static bool Settles(float restitution, float away, float pull, float left)
{
    return pull > 0.0f && restitution < 1.0f && 2.0f * away <= (1.0f - restitution) * pull * left;
}

// Puts a leg a hair off the plane of a contact.
static void PutOn(Leg* leg, const mvfxContact* hit)
{
    const float* n = hit->normal;
    const float off[3] = {leg->from[0] - hit->point[0], leg->from[1] - hit->point[1],
                          leg->from[2] - hit->point[2]};
    float up = HairAt(hit->point) - Dot(off, n);
    for (int32_t k = 0; k < 3; ++k)
    {
        leg->from[k] += up * n[k];
    }
}

// Bounces a leg off a surface it touches; whether its bounces end, so that
// it lies there, within what is left of it.
MVFX_NODISCARD static bool BounceOff(const mvfxSurface* surface, const float n[3], const float a[3],
                                     Leg* leg)
{
    float restitution = surface->response->restitution;
    float share = leg->left > 0.0f ? 1.0f / leg->left : 0.0f;
    float into = Dot(leg->velocity, n) + Dot(leg->moved, n) * share;
    float pull = -Dot(a, n);
    float keep = KeptAlong(surface, pull > 0.0f ? 2.0f * fmaxf(-into, 0.0f) / pull : INFINITY);
    Bounce(restitution, keep, n, leg->velocity);
    Bounce(restitution, keep, n, leg->moved);
    float away = Dot(leg->velocity, n) + Dot(leg->moved, n) * share;
    return into < 0.0f && Settles(restitution, away, pull, leg->left);
}

int32_t mvfxFollowFlight(const mvfxResolvedCollider* colliders, int32_t count,
                         const mvfxOwnColliders* own, const mvfxSurface* surface,
                         const mvfxFlight* flight, const float start[3], float place[3],
                         float velocity[3], mvfxContact* first)
{
    Leg leg = {.left = (float)flight->seconds};
    for (int32_t k = 0; k < 3; ++k)
    {
        leg.from[k] = start[k];
        leg.velocity[k] = flight->velocity[k];
        leg.moved[k] = flight->moved[k];
    }
    float whole = leg.left;
    int32_t contacts = 0;
    mvfxContact hit;
    while (contacts < MVFX_MAX_CONTACTS)
    {
        if (!mvfxFirstContact(colliders, count, own, leg.from, place, &hit))
        {
            return contacts;
        }
        float a[3] = {flight->acceleration[0], flight->acceleration[1], flight->acceleration[2]};
        bool lies = LiesFrom(&leg, &hit, a);
        if (!lies)
        {
            GoToTouch(&leg, velocity, &hit);
        }
        if (contacts == 0)
        {
            *first = (mvfxContact){.t = whole > 0.0f ? (whole - leg.left) / whole : 0.0f,
                                   .point = {leg.from[0], leg.from[1], leg.from[2]},
                                   .normal = {hit.normal[0], hit.normal[1], hit.normal[2]}};
        }
        contacts += 1;
        PutOn(&leg, &hit);
        lies = lies || BounceOff(surface, hit.normal, a, &leg);
        if (Dot(leg.velocity, leg.velocity) < surface->restSpeed * surface->restSpeed)
        {
            for (int32_t k = 0; k < 3; ++k)
            {
                place[k] = leg.from[k];
                velocity[k] = 0.0f;
            }
            return contacts;
        }
        double drag = flight->drag;
        if (lies)
        {
            LieOn(&leg, hit.normal, surface->slideDrag, a);
            drag = LyingDrag(surface, drag);
        }
        bool shared = lies && leg.left == whole && drag == surface->lyingDrag;
        FlyOn(&leg, a, shared ? surface->lying : mvfxDragFactorsOf(drag, (double)leg.left), place,
              velocity);
    }
    if (mvfxFirstContact(colliders, count, own, leg.from, place, &hit))
    {
        // Out of touches with a way still into a surface: held on it.
        float into = Dot(velocity, hit.normal);
        for (int32_t k = 0; k < 3; ++k)
        {
            place[k] = hit.point[k];
            velocity[k] -= into < 0.0f ? into * hit.normal[k] : 0.0f;
        }
    }
    return contacts;
}

void mvfxSlideAlong(const mvfxResolvedCollider* colliders, int32_t count,
                    const mvfxOwnColliders* own, const float start[3], float place[3])
{
    float from[3] = {start[0], start[1], start[2]};
    mvfxContact hit;
    for (int32_t touch = 0; touch < MVFX_MAX_CONTACTS; ++touch)
    {
        if (!mvfxFirstContact(colliders, count, own, from, place, &hit))
        {
            return;
        }
        float rest[3];
        for (int32_t k = 0; k < 3; ++k)
        {
            rest[k] = (place[k] - from[k]) * (1.0f - hit.t);
        }
        if (Dot(rest, hit.normal) < 0.0f)
        {
            Flatten(hit.normal, rest);
        }
        float hair = HairAt(hit.point);
        for (int32_t k = 0; k < 3; ++k)
        {
            from[k] = hit.point[k] + hair * hit.normal[k];
            place[k] = from[k] + rest[k];
        }
    }
    if (mvfxFirstContact(colliders, count, own, from, place, &hit))
    {
        // Out of touches with a way still into a surface: stopped at it.
        for (int32_t k = 0; k < 3; ++k)
        {
            place[k] = hit.point[k];
        }
    }
}
