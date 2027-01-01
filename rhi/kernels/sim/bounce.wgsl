// The sim kernel's bounces (spliced into sim.wgsl), as the core's
// src/bounce.c writes them: a flight over the plan met with the colliders,
// each bounce at the time of its touch, the rest flown from the surface.

// What is left of a flight: where it goes on from and how fast, the seconds
// left, and the modules' share of the way over them.
struct Leg {
    start: vec3<f32>,
    velocity: vec3<f32>,
    left: f32,
    moved: vec3<f32>,
}

// A particle lying on a surface loses its friction's share of its speed
// along it each so many seconds.
const SLIDE_SECONDS: f32 = 1.0 / 60.0;

// The bits of the slide's drag that holds a particle where it lies: an
// infinity, which no kernel may compute with.
const SLIDE_HOLDS: u32 = 0x7F800000u;

// How far off a surface at a point a particle goes on from, so that the next
// test does not meet it again.
fn hairAt(p: vec3<f32>) -> f32 {
    return 1e-6 * (1.0 + abs(p.x) + abs(p.y) + abs(p.z));
}

// A leg's velocity with the modules' share of it.
fn speedOf(leg: Leg) -> vec3<f32> {
    if (!(leg.left > 0.0)) {
        return leg.velocity;
    }
    return leg.velocity + leg.moved * (1.0 / leg.left);
}

// The seconds of a leg to its touch: where its way, bent by its mean
// acceleration a, crosses the plane of the contact its chord has, d above it
// at a speed w away; the chord's own where it does not cross it within the
// leg.
fn touchTime(d: f32, w: f32, a: f32, left: f32, chord: f32) -> f32 {
    let inside = w * w - 2.0 * a * d;
    if (!(inside >= 0.0) || (w > 0.0 && !(a < 0.0))) {
        return chord;
    }
    if (w == 0.0 && d == 0.0) {
        return 0.0;
    }
    let root = sqrt(inside);
    var t = 0.0;
    if (w > 0.0) {
        t = (w + root) / -a;
    } else {
        t = 2.0 * d / (root - w);
    }
    return select(chord, t, t >= 0.0 && t <= left);
}

// Whether a leg lies on the surface of its hit from the start: held there by
// its acceleration, and no higher above it, nor rising or sinking faster,
// than a few hairs' fall. One that starts behind it counts as on it.
fn liesFrom(leg: Leg, hit: Hit, a: vec3<f32>) -> bool {
    let into = dot3(speedOf(leg), hit.normal);
    let pull = -dot3(a, hit.normal);
    let fallen = into * into + 2.0 * pull * max(dot3(leg.start - hit.point, hit.normal), 0.0);
    return pull > 0.0 && fallen <= 8.0 * pull * hairAt(leg.start);
}

// A leg, whose velocity at the plan's end is ending, taken to its touch of
// hit: its place on the surface, its velocity and the seconds left there.
fn goToTouch(leg: Leg, ending: vec3<f32>, hit: Hit) -> Leg {
    let share = select(0.0, 1.0 / leg.left, leg.left > 0.0);
    let a = (ending - leg.velocity) * share;
    let v = speedOf(leg);
    let off = leg.start - hit.point;
    let d = dot3(off, hit.normal);
    let chord = hit.t * leg.left;
    // A start behind the surface touches at once, where the test put it.
    var t = chord;
    if (hit.t > 0.0 && d >= 0.0) {
        t = touchTime(d, dot3(v, hit.normal), dot3(a, hit.normal), leg.left, chord);
    }
    let on = off + (v * t + 0.5 * a * t * t);
    var out = leg;
    out.start = hit.point;
    if (t != chord) {
        out.start += on - dot3(on, hit.normal) * hit.normal;
    }
    out.velocity += a * t;
    out.left = leg.left - t;
    out.moved *= out.left * share;
    return out;
}

// A vector bounced off a surface: its part into it reversed by
// restitution, its part along it kept by a share.
fn bounce(n: vec3<f32>, v: vec3<f32>, restitution: f32, keep: f32) -> vec3<f32> {
    let into = dot3(v, n);
    let normal = select(into, -restitution * into, into < 0.0);
    return normal * n + keep * (v - into * n);
}

// What a touch keeps of the speed along a surface: 1 - friction, but no more
// lost than a particle lying there loses over the flight from its last
// touch, a bounce as fast as it comes in.
fn keptAlong(into: f32, pull: f32) -> f32 {
    if (pull > 0.0 && params.collisionHead.w != SLIDE_HOLDS) {
        let flight = 2.0 * max(-into, 0.0) / pull;
        if (flight < SLIDE_SECONDS) {
            return factors(bitcast<f32>(params.collisionHead.w), flight).x;
        }
    }
    return 1.0 - params.response.y;
}

// A leg put a hair off its contact's plane, and unless it lies there
// bounced off it; whether it lies there then: its bounces off a pull, each a
// restitution of the last one's time, end within what is left of it.
fn bounceOff(leg: ptr<function, Leg>, hit: Hit, a: vec3<f32>, lay: bool) -> bool {
    let n = hit.normal;
    var l = *leg;
    l.start += (hairAt(hit.point) - dot3(l.start - hit.point, n)) * n;
    if (lay) {
        *leg = l;
        return true;
    }
    let restitution = params.response.x;
    let into = dot3(speedOf(l), n);
    let pull = -dot3(a, n);
    let keep = keptAlong(into, pull);
    l.velocity = bounce(n, l.velocity, restitution, keep);
    l.moved = bounce(n, l.moved, restitution, keep);
    *leg = l;
    return into < 0.0 && pull > 0.0 && restitution < 1.0 &&
           2.0 * dot3(speedOf(l), n) <= (1.0 - restitution) * pull * l.left;
}

// A flight from start that ends at place with velocity, met with the
// colliders: place and velocity become what the contacts make them, and
// first the first contact's, its t a share of the flight. It returns the
// contacts.
fn followFlight(flight: Flight, start: vec3<f32>, place: ptr<function, vec3<f32>>,
                velocity: ptr<function, vec3<f32>>, first: ptr<function, Hit>) -> u32 {
    var leg = Leg(start, flight.velocity, flight.seconds, flight.moved);
    var contacts = 0u;
    var hit: Hit;
    let most = turns(MAX_CONTACTS);
    while (contacts < most && firstHit(leg.start, *place, &hit)) {
        var a = flight.acceleration;
        let lay = liesFrom(leg, hit, a);
        if (!lay) {
            leg = goToTouch(leg, *velocity, hit);
        }
        if (contacts == 0u) {
            let share = select(0.0, (flight.seconds - leg.left) / flight.seconds,
                               flight.seconds > 0.0);
            *first = Hit(share, leg.start, hit.normal);
        }
        let lies = bounceOff(&leg, hit, a, lay);
        // Below the rest speed with what the pull along the surface adds in a
        // moment, so what has stopped goes again when it is pushed.
        let soon = leg.velocity + (a - dot3(a, hit.normal) * hit.normal) * SLIDE_SECONDS;
        if (dot3(soon, soon) < params.response.w * params.response.w) {
            *velocity = vec3<f32>(0.0);
            *place = leg.start;
            return contacts + 1u;
        }
        var drag = flight.drag;
        if (lies) {
            // Nothing of it goes into or off the surface, and along it the
            // slide's drag slows it, all of it at a friction of 1.
            let holds = params.collisionHead.w == SLIDE_HOLDS;
            let along = select(1.0, 0.0, holds);
            let n = hit.normal;
            leg.velocity = along * (leg.velocity - dot3(leg.velocity, n) * n);
            leg.moved = along * (leg.moved - dot3(leg.moved, n) * n);
            a = along * (a - dot3(a, n) * n);
            if (!holds) {
                drag += bitcast<f32>(params.collisionHead.w);
            }
        }
        let f = factors(drag, leg.left);
        *place = leg.start + (leg.velocity * f.y + a * f.z + leg.moved);
        *velocity = leg.velocity * f.x + a * f.y;
        // Counted last: HLSL that reads a stepped count later in the loop
        // trips Maul RHI's check for SPIRV-Cross's stale loop reads.
        contacts += 1u;
    }
    if (contacts == MAX_CONTACTS && firstHit(leg.start, *place, &hit)) {
        // Out of touches with a way still into a surface: held on it.
        *place = hit.point;
        *velocity -= min(dot3(*velocity, hit.normal), 0.0) * hit.normal;
    }
    return contacts;
}

// A way from start to place followed along the colliders, as the core's
// mvfxSlideAlong: at each touch the rest of it loses its part into the
// surface.
fn slideAlong(start: vec3<f32>, place: ptr<function, vec3<f32>>) {
    var s = start;
    var touches = 0u;
    var hit: Hit;
    let most = turns(MAX_CONTACTS);
    while (touches < most && firstHit(s, *place, &hit)) {
        let rest = (*place - s) * (1.0 - hit.t);
        s = hit.point + hairAt(hit.point) * hit.normal;
        *place = s + (rest - min(dot3(rest, hit.normal), 0.0) * hit.normal);
        touches += 1u;
    }
    if (touches == MAX_CONTACTS && firstHit(s, *place, &hit)) {
        // Out of touches with a way still into a surface: stopped at it.
        *place = hit.point;
    }
}
