# Collision

How particles meet colliders, the host's scene and the depth image, and why each test follows the whole step. The user's view is [collision.md](../user/collision.md).

## Along the step, not at its end

A particle's step is a segment from where it was to where the integrator put it. Collision finds the segment's first contact with any collider ([src/collide.c](../../src/collide.c)). Testing only the end place would let a fast particle, or any particle in a long step, pass through a thin wall; testing the segment meets it at any step length.

## A bounce at the time of its touch

What the particle does there is worked out at the time of the touch ([src/bounce.c](../../src/bounce.c)), up to four touches a step:

1. **When.** The way bends within the step, so the touch is where a parabola of the step's mean acceleration crosses the plane of the contact, which is exact for a flat surface without drag. Where it does not cross it, the segment's own share is taken.
2. **The bounce.** The velocity the particle has at that time is turned by `restitution` and slowed along the surface by `friction`.
3. **The rest of the step** is flown from the surface under the same acceleration and drag, solved exactly as any step.

Turning the velocity the step ends with, as this library did before, gives a particle the whole step's gravity before it bounces: from 1 unit at a restitution of 1 and 30 steps a second it came back to 1.14.

**Lying on a surface.** Bounces off a pull get shorter by `restitution` each, so all of them together end after the first one's time over 1 - `restitution`. When that is within the step, the particle lies on the surface for the rest of it: nothing of its velocity goes into or off the surface. One that starts a step within a few hairs of the surface, no faster across it than a fall over them, lies there from the start. One that starts behind the surface, born there or passed by a moving collider, counts as on it: it lies there only when it is as slow, and rises when it leaves. So a particle comes to rest without a speed below which bounces are weakened.

**Friction by time.** A contact takes `friction`'s share of the speed along the surface. A particle that lies there has no contacts to count, so it loses that share each 1/60 s, as a drag of -60 ln(1 - `friction`) a second. The short bounces before it lies would each take the whole share, and shorter steps have more of them; so a touch takes no more than lying would over the flight from the last one.

**What is left.** The normal is the one where the segment meets the surface, up to g h^2 / 8 beside the true way: 1.3 mm at 30 steps a second. On a flat surface that changes nothing; off a ball of radius 0.24 the ways of 32 and 256 steps a second were 0.3 mm apart a tenth of a second after the bounce.

Colliders are compiled when the effect is made and resolved each step into the space the emitter's particles are stored in, with the instance's transform at the step's start. A particle's radius grows every collider by it (a box's corners stay square, a conservative and cheap growth), so particles rest on a surface rather than in it. A particle slower than the rest speed after a contact stops where it hit. What the pull along the surface adds in 1/60 s counts with its speed, a fixed time and not the step's, so a slope steep enough, or a wind that starts later, moves it again.

A run of particles is first tested against the colliders its bounds can reach; a particle with no contact there has none at all, and one with a contact is tested again against all of them, so the shortcut never changes a contact. Those of a run that lie on a plane with no other collider in reach, as most sparks and gravel do, are moved in one loop of the same operations, several at once, to the same bits; where a contact writes an event, takes life or kills, each is moved on its own.

## Grids

Heightfields and signed distance grids sample one of the context's grids ([src/grid.c](../../src/grid.c)) trilinearly over the collider's box. A contact along a segment is found by marching the segment against the sampled surface and bisecting the crossing, a bounded number of times, so its cost per particle is fixed. The host may give a grid new values between steps; colliders read them from the next step.

## The host's scene

The library has no view of the host's world, and asking the host during a step would put host code, possibly a physics engine's locks, inside the step's tasks. Scene queries ([src/scene_query.c](../../src/scene_query.c)) turn that around: at the end of an emitter's step each moving particle writes a query, its place and the segment it will cover in the lookahead, and the host answers each with a plane between steps. The next step collides the particle's segment with its plane, as with a plane collider. A particle keeps its last plane until an answer replaces it, so a host may answer a share of the queries each frame and the particles still meet something. A step's answers are inputs like any other: the same answers give the same particles.

## The depth image

[src/depth.c](../../src/depth.c) collides particles with the camera's depth buffer, as screen-space collision on a GPU does, on the CPU path and the GPU path alike. The image is checked once when the host sets it and its projection inverted. A particle's step is projected into the image and sampled at its end and at up to a number of points along it, one a pixel it crosses, nearest pixel each; a particle behind the surface by less than the thickness has met it, at a plane from the pixel's normal (given by the host, or made from the depth). The thickness is what tells a surface the particle passed in front of from one it went behind. Outside the image there is no depth, so particles there either pass freely or die, as the host chooses.

## Kill rules

Kill rules ([src/kill.c](../../src/kill.c)) test the same segment against their shapes, so a particle crossing a kill plane within a step dies even if it ends the step on the other side. A killed particle is taken out at the end of the step, after the host modules, so modules after motion still see it.

## Rigid particles

Rigid bodies do not use this path: they meet colliders at their shapes' surfaces in their own substeps ([interaction.md](interaction.md#rigid-bodies-by-xpbd)), against the same compiled colliders, scene planes and depth image.
