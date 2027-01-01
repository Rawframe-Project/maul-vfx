// The sim kernel's rigid particles (spliced into sim.wgsl), as the core's
// mvfxStepRigid (src/rigid.c) for bodies that meet no other: an
// invocation a body (striding over them), the ended (marked by update)
// skipped, each of its substeps
//  - moving it as a particle over the substep (forces, drag, the speed
//    limit, the velocity modules, kills, its angular velocity slowed by
//    the angular drag), as the unit pass moves a point, then turning an
//    awake one by its free flow (sim/rigid_flow.wgsl);
//  - holding a sleeping body at its start pose, woken where its forces
//    changed by more than the sleep speed over the sleep time;
//  - meeting the world, an awake body, when it collides
//    (sim/rigid_contacts.wgsl);
// then its still time over the step and, alone (its own island: it meets
// no other), its sleep once it has been still the sleep time.
// A body's mass and inertia come from its shape at its size at the step's
// end (taken each substep: a size over life at the speed changes with it),
// in binary32 where the core takes binary64, so they and the square roots
// differ from the core's within their rounding; in the body's units, as
// the core's, so they stay in binary32's range at any size and density.

const RIGID_SPHERE: u32 = 0u;
const RIGID_CAPSULE: u32 = 1u;
const RIGID_BOX: u32 = 2u;
const RIGID_HULL: u32 = 3u;
// A body's sleep word asleep: before its first sleeping substep, after
// (the core's MVFX_SLEEP_NEW and MVFX_SLEEP_HELD).
const SLEEP_NEW: f32 = -1.0;
const SLEEP_HELD: f32 = -2.0;
// The input of a size over life at the speed (the core's mvfx_overSpeed).
const SIZE_AT_SPEED: u32 = 1u;

// A body's mass: its inertia and inverse inertia about its own axes (xx,
// yy, zz, xy, xz, yz), its inverse mass (1 for a shape of no volume), in
// its units, as the core's mvfxBodyMass: a mass of 2^massUnit and a
// length of 2^lengthUnit, each a power of two near its own.
struct Mass {
    inertia: array<f32, 6>,
    inverse: array<f32, 6>,
    inverseMass: f32,
    massUnit: i32,
    lengthUnit: i32,
}

// A size over life k (0 to 2) at an input, as the core's mvfxLifeAt.
fn rigidLifeAt(k: u32, t: f32) -> f32 {
    let life = params.rigidLives[k / 2u];
    let value = bitcast<f32>(life[2u * (k % 2u)]);
    let first = life[2u * (k % 2u) + 1u];
    if (first == NONE) {
        return value;
    }
    return value * curveAt(first, t);
}

// A rigid body as its substeps hold it: what a span's move changes of
// it, its stored size (ones for none), and its sleep words (its still
// time, or below 0 asleep; the acceleration its forces gave it as it fell
// asleep), none where it does not sleep.
struct Body {
    moving: Moving,
    size: vec3<f32>,
    sleep: f32,
    rest: vec3<f32>,
}

// Live body i of the current buffer.
fn loadBody(i: u32) -> Body {
    let c = params.counts.x;
    var b = Body();
    b.moving = loadMoving(0u, i);
    b.size = vec3<f32>(1.0);
    if (params.words.size != NONE) {
        b.size = readVector(0u, i, params.words.size);
    }
    if (params.rigid.z != NONE) {
        b.sleep = bitcast<f32>(source[params.rigid.z * c + i]);
        b.rest = readVector(0u, i, params.rigid.z + 1u);
    }
    return b;
}

fn storeBody(i: u32, b: Body) {
    let c = params.counts.x;
    storeMoving(0u, i, b.moving);
    if (params.rigid.z != NONE) {
        source[params.rigid.z * c + i] = bitcast<u32>(b.sleep);
        setVector(params.rigid.z + 1u, i, b.rest);
    }
}

// A body's size at the step's end, as the core's mvfxSizeOf: its stored
// size times its sizes over life at its age then or at its speed's share
// of their range.
fn rigidSizeOf(b: Body) -> vec3<f32> {
    var size = b.size;
    if (params.rigidSize.x == 0u) {
        return size;
    }
    var t = 0.0;
    if (params.rigidSize.y == SIZE_AT_SPEED) {
        let v = b.moving.velocity;
        var speed = sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        let scale = select(1.0, params.toOrigin.w, params.start.w == 0u);
        if (scale != 1.0) {
            speed = quotient(speed, scale);
        }
        let range = params.rigidSizeRange;
        let share = quotient(speed - range.x, range.y - range.x);
        t = select(min(share, 1.0), 0.0, !(share > 0.0));
    } else {
        t = spanAge(planTick(params.counts.z), b.moving.birth, b.moving.inverseLife);
    }
    let scale = rigidLifeAt(0u, t);
    for (var k = 0u; k < 3u; k++) {
        size[k] *= select(scale, rigidLifeAt(k, t), params.rigidSize.z != 0u);
    }
    return size;
}

// A hull's vertex v scaled by a size along its axes.
fn hullVertex(v: u32, scale: vec3<f32>) -> vec3<f32> {
    let at = params.rigidSize.w + 3u * v;
    return vec3<f32>(tableAt(at), tableAt(at + 1u), tableAt(at + 2u)) * scale;
}

// The radius of the least sphere about a body's center that holds its
// shape at a size, as the core's mvfxBodyReach.
fn rigidReach(size: vec3<f32>) -> f32 {
    let a = abs(size);
    switch (params.rigid.x) {
        case RIGID_HULL: {
            var reach = 0.0;
            for (var v = 0u; v < params.rigid.w; v++) {
                let p = hullVertex(v, a);
                reach = max(reach, dot3(p, p));
            }
            return sqrt(reach);
        }
        case RIGID_BOX: {
            let half = 0.5 * a;
            return sqrt(dot3(half, half));
        }
        case RIGID_CAPSULE: {
            let r = 0.5 * a.x;
            return 0.5 * max(a.y - 2.0 * r, 0.0) + r;
        }
        default: {
            return 0.5 * a.x;
        }
    }
}

// A number as a fraction from 1/2 to 1 (0 for 0) and a power of two, so a
// product of sizes keeps its exponent past binary32's range.
struct Split {
    fract: f32,
    exp: i32,
}

fn splitOf(x: f32) -> Split {
    let s = frexp(x);
    return Split(s.fract, s.exp);
}

fn splitTimes(a: Split, b: Split) -> Split {
    let s = frexp(a.fract * b.fract);
    return Split(s.fract, a.exp + b.exp + s.exp);
}

fn splitPlus(a: Split, b: Split) -> Split {
    let e = max(a.exp, b.exp);
    let s = frexp(ldexp(a.fract, a.exp - e) + ldexp(b.fract, b.exp - e));
    return Split(s.fract, e + s.exp);
}

// x over y, both positive, as a binary32 (y the larger or near it).
fn splitOver(x: Split, y: Split) -> f32 {
    return ldexp(x.fract / y.fract, x.exp - y.exp);
}

// A shape's mass and its inertia per unit mass about its own axes at a
// size, as the core's PrimitiveInertia and HullInertia (xx, yy, zz, xy,
// xz, yz) over its mass: the mass in units of density times length cubed,
// apart from its power of two, and the inertia in length squared, from the
// density's share from 1/2 to 1 and the sizes over length (each from 0 to
// 1), so a needle's mass stays in range however thin it is.
fn shapeInertia(a: vec3<f32>, density: f32, inertia: ptr<function, array<f32, 6>>) -> Split {
    let pi = 3.14159265358979;
    let r = 0.5 * a.x;
    let rs = splitOf(r);
    var mass = splitTimes(splitTimes(splitOf(density * 4.0 / 3.0 * pi), rs), splitTimes(rs, rs));
    for (var k = 0u; k < 6u; k++) {
        (*inertia)[k] = select(0.0, 0.4 * r * r, k < 3u);
    }
    switch (params.rigid.x) {
        case RIGID_HULL: {
            let m = params.rigidMoments;
            let moments = array<f32, 6>(m[0].x, m[0].y, m[0].z, m[0].w, m[1].x, m[1].y);
            var c = array<f32, 6>();
            for (var k = 0u; k < 6u; k++) {
                let row = select(select(0u, 1u, k == 5u), k, k < 3u);
                let column = select(select(2u, 1u, k == 3u), k, k < 3u);
                c[k] = a[row] * a[column] * moments[k] / params.rigidMass.w;
            }
            (*inertia)[0] = c[1] + c[2];
            (*inertia)[1] = c[0] + c[2];
            (*inertia)[2] = c[0] + c[1];
            (*inertia)[3] = -c[3];
            (*inertia)[4] = -c[4];
            (*inertia)[5] = -c[5];
            let volume = splitTimes(splitTimes(splitOf(a.x), splitOf(a.y)), splitOf(a.z));
            mass = splitTimes(splitTimes(splitOf(density), volume), splitOf(params.rigidMass.w));
        }
        case RIGID_BOX: {
            let volume = splitTimes(splitTimes(splitOf(a.x), splitOf(a.y)), splitOf(a.z));
            mass = splitTimes(splitOf(density), volume);
            (*inertia)[0] = (a.y * a.y + a.z * a.z) / 12.0;
            (*inertia)[1] = (a.x * a.x + a.z * a.z) / 12.0;
            (*inertia)[2] = (a.x * a.x + a.y * a.y) / 12.0;
        }
        case RIGID_CAPSULE: {
            let length = max(a.y - 2.0 * r, 0.0);
            let tube = splitTimes(splitTimes(splitOf(density * pi), splitTimes(rs, rs)),
                                  splitOf(length));
            let ends = mass;
            mass = splitPlus(tube, ends);
            if (mass.fract > 0.0) {
                // Each part's share of the mass.
                let t = splitOver(tube, mass);
                let e = splitOver(ends, mass);
                (*inertia)[1] = t * r * r / 2.0 + e * 0.4 * r * r;
                (*inertia)[0] = t * (length * length / 12.0 + r * r / 4.0) +
                                e * (0.4 * r * r + length * length / 4.0 + 3.0 * length * r / 8.0);
                (*inertia)[2] = (*inertia)[0];
            }
        }
        default: {
        }
    }
    return mass;
}

// The exponent of a body's length unit at a size, as the core's
// mvfxBodyShapeOf: of the largest of the sizes its shape takes (a
// sphere's x, a capsule's x and y, a box's three, a hull's vertices'
// coordinates at its size), the power of two that leaves it from 1/2 to 1.
fn rigidLengthUnit(a: vec3<f32>) -> i32 {
    var largest = a.x;
    if (params.rigid.x == RIGID_CAPSULE) {
        largest = max(a.x, a.y);
    }
    if (params.rigid.x == RIGID_BOX) {
        largest = max(a.x, max(a.y, a.z));
    }
    if (params.rigid.x == RIGID_HULL) {
        largest = 0.0;
        for (var v = 0u; v < params.rigid.w; v++) {
            let p = abs(hullVertex(v, a));
            largest = max(largest, max(p.x, max(p.y, p.z)));
        }
    }
    return frexp(largest).exp;
}

// The least moment a body's inertia keeps about any axis, as a share of
// its trace before the hold, as the core's MVFX_MIN_INERTIA_SHARE (2^-18).
const MIN_INERTIA_SHARE: f32 = 0.000003814697265625;

// The inverse of a symmetric matrix (xx, yy, zz, xy, xz, yz), as the
// core's Invert: zero when it has none.
fn invertSymmetric(m: array<f32, 6>) -> array<f32, 6> {
    let c = array<f32, 6>(m[1] * m[2] - m[5] * m[5], m[0] * m[2] - m[4] * m[4],
                          m[0] * m[1] - m[3] * m[3], m[4] * m[5] - m[3] * m[2],
                          m[3] * m[5] - m[4] * m[1], m[3] * m[4] - m[0] * m[5]);
    let det = m[0] * c[0] + m[3] * c[3] + m[4] * c[4];
    var out = array<f32, 6>();
    for (var k = 0u; k < 6u; k++) {
        out[k] = select(0.0, c[k] / det, det > 0.0);
    }
    return out;
}

// A body's mass at a size in its units, as the core's mvfxBodyShapeOf:
// its inertia and the inverse (zero where it has none); a shape of no
// volume does not turn, in units of 1.
fn rigidMass(size: vec3<f32>) -> Mass {
    let lengthUnit = rigidLengthUnit(abs(size));
    let density = frexp(params.rigidMass.x);
    var m = array<f32, 6>();
    let share = shapeInertia(ldexp(abs(size), vec3<i32>(-lengthUnit)), density.fract, &m);
    var out = Mass();
    out.inverseMass = 1.0;
    if (!(share.fract > 0.0)) {
        return out;
    }
    for (var k = 0u; k < 6u; k++) {
        m[k] = m[k] * share.fract;
    }
    // The least moment raised to the least share of the trace by its
    // shortfall, as the core's HoldInertia: the inverse's trace is from one
    // to three times the least moment's reciprocal.
    out.inverse = invertSymmetric(m);
    let inverseTrace = out.inverse[0] + out.inverse[1] + out.inverse[2];
    var least = 0.0;
    if (inverseTrace > 0.0) {
        least = 1.0 / inverseTrace;
    }
    let lift = MIN_INERTIA_SHARE * (m[0] + m[1] + m[2]) - least;
    if (lift > 0.0) {
        for (var k = 0u; k < 3u; k++) {
            m[k] += lift;
        }
        out.inverse = invertSymmetric(m);
    }
    out.inverseMass = 1.0 / share.fract;
    for (var k = 0u; k < 6u; k++) {
        out.inertia[k] = m[k];
    }
    out.massUnit = density.exp + 3 * lengthUnit + share.exp;
    out.lengthUnit = lengthUnit;
    return out;
}

// The inverse inertia (xx, yy, zz, xy, xz, yz) times v, in the body's
// frame.
fn inverseTimes(b: Solid, v: vec3<f32>) -> vec3<f32> {
    return vec3<f32>(b.inverse[0] * v.x + b.inverse[3] * v.y + b.inverse[4] * v.z,
                     b.inverse[3] * v.x + b.inverse[1] * v.y + b.inverse[5] * v.z,
                     b.inverse[4] * v.x + b.inverse[5] * v.y + b.inverse[2] * v.z);
}

// The inverse inertia times v, in the world.
fn inverseInertiaTimes(b: Solid, v: vec3<f32>) -> vec3<f32> {
    return rotate(b.q, inverseTimes(b, rotate(conjugate(b.q), v)));
}

fn isAsleep(b: Body) -> bool {
    return params.rigid.z != NONE && b.sleep < 0.0;
}

// A body's rotation speed over life at a tick of the plan, 1 without one,
// as the core's mvfxTurnScale.
fn turnScale(b: Body, tick: u32) -> f32 {
    return lifeAt(LIFE_ROTATION, spanAge(planTick(tick), b.moving.birth, b.moving.inverseLife));
}

// A body's own angular velocity after its contacts, which met it as it
// turned, by scale times its own, and left it turning by turned: what they
// changed taken over the scale, as the core's TakeTurning.
const LEAST_SCALE: f32 = 0.125;
fn ownTurning(own: vec3<f32>, turned: vec3<f32>, scale: f32) -> vec3<f32> {
    if (scale == 1.0) {
        return turned;
    }
    let change = turned - own * scale;
    if (abs(scale) >= LEAST_SCALE) {
        return own + vec3<f32>(quotient(change.x, scale), quotient(change.y, scale),
                               quotient(change.z, scale));
    }
    return own + change * scale / (LEAST_SCALE * LEAST_SCALE);
}

// A body moved as a particle over a substep since a tick of the plan for
// ticks (moveState), then, awake, turned by its free flow from its
// orientation q0 at the substep's start (flowBody) over the substep scaled
// by rotation speed over life, as the core's Substep and Flow.
fn rigidMove(b: ptr<function, Body>, since: u32, ticks: u32, q0: vec4<f32>) {
    // Through a variable of its own: a pointer to a member is not passed.
    var moving = (*b).moving;
    moveState(&moving, since, ticks);
    (*b).moving = moving;
    if (!isAsleep(*b)) {
        flowBody(b, rigidMass(rigidSizeOf(*b)), q0,
                 secondsOf(vec2<u32>(ticks, 0u)) * turnScale(*b, since));
    }
}

// Holds a sleeping body at its start pose over a substep of h, its
// velocities none, as the core's mvfxHoldSleeping: its forces'
// acceleration (its velocity over h, from rest) taken as it first sleeps,
// and a change past the sleep speed over the sleep time wakes it.
fn holdSleeping(b: ptr<function, Body>, x0: vec3<f32>, q0: vec4<f32>, h: f32) {
    let change = quotient(params.rigidMass.y, params.rigidMass.z);
    var a = vec3<f32>(0.0);
    var moved = 0.0;
    for (var k = 0u; k < 3u; k++) {
        a[k] = quotient((*b).moving.velocity[k], h);
        let d = a[k] - (*b).rest[k];
        moved += d * d;
    }
    if ((*b).sleep == SLEEP_NEW) {
        (*b).rest = a;
        (*b).sleep = SLEEP_HELD;
    } else if (!(moved <= change * change)) {
        (*b).sleep = 0.0;
    }
    (*b).moving.place = x0;
    (*b).moving.velocity = vec3<f32>(0.0);
    (*b).moving.turning.angular = vec3<f32>(0.0);
    (*b).moving.turning.orientation = q0;
}

// Settles a body after the step's seconds, as the core's
// mvfxSettleBodies for a body alone: an awake one's still time grows
// while its farthest point is slower than the sleep speed, else is 0; one
// still the sleep time falls asleep, its velocities none.
fn settleBody(b: ptr<function, Body>, seconds: f32) {
    if (isAsleep(*b)) {
        return;
    }
    stillBody(b, seconds);
    if (!((*b).sleep < params.rigidMass.z)) {
        (*b).sleep = SLEEP_NEW;
        (*b).moving.velocity = vec3<f32>(0.0);
        (*b).moving.turning.angular = vec3<f32>(0.0);
    }
}

// An awake body's still time over the step's seconds, as the core's
// Still: grown while its farthest point is slower than the sleep speed as
// it turns at the step's end, else 0.
fn stillBody(b: ptr<function, Body>, seconds: f32) {
    let v = (*b).moving.velocity;
    let w = (*b).moving.turning.angular;
    let turning = sqrt(dot3(w, w)) * abs(turnScale(*b, params.counts.z));
    let speed = sqrt(dot3(v, v)) + turning * rigidReach(rigidSizeOf(*b));
    (*b).sleep = select(0.0, (*b).sleep + seconds, speed < params.rigidMass.y);
}

// Substep s of the step's rigid substeps: its first tick and its ticks.
fn rigidSpan(s: u32) -> vec2<u32> {
    let ticks = params.counts.z;
    let substeps = params.rigid.y;
    let since = ticks * s / substeps;
    return vec2<u32>(since, ticks * (s + 1u) / substeps - since);
}

// A body's substep since a tick of the plan for ticks, as the core's
// Substep: its start pose kept, it moved as a particle and an awake body
// turned by its free flow, a sleeping one held, an awake one meeting the
// world; its strike's fate.
fn rigidSubstep(b: ptr<function, Body>, since: u32, ticks: u32, hulls: bool) -> Fate {
    let h = secondsOf(vec2<u32>(ticks, 0u));
    let x0 = (*b).moving.place;
    let q0 = (*b).moving.turning.orientation;
    rigidMove(b, since, ticks, q0);
    if (isAsleep(*b)) {
        holdSleeping(b, x0, q0, h);
        return Fate();
    }
    if (params.collisionHead.z == 0u) {
        return Fate();
    }
    return meetWorld(b, x0, q0, h, since, ticks, hulls);
}

// A body that struck the world at a tick of the plan, as the core's
// mvfxStrikeBody: counted, its event the step's first strike's (its
// velocity then), killed or its life shortened as the collision says.
fn strikeBody(b: ptr<function, Body>, c: Contact, tick: u32) -> Fate {
    var fate = Fate();
    fate.contacts = 1u;
    fate.contacted = true;
    fate.first = Hit(0.0, c.surface, c.normal);
    fate.tick = tick;
    fate.velocity = (*b).moving.velocity;
    let count = (*b).moving.contacts;
    (*b).moving.contacts = select(count + 1u, count, count == 0xFFFFFFFFu);
    let loss = params.response.z;
    if (params.collisionHead.y != 0u) {
        (*b).moving.killed = true;
    } else if (loss > 0.0) {
        // Its share of the life left, killed past its age then.
        (*b).moving.inverseLife = divide((*b).moving.inverseLife, 1.0 - loss);
        (*b).moving.death = deathAfter((*b).moving.birth, (*b).moving.inverseLife);
        (*b).moving.killed = (*b).moving.killed || !isAfter((*b).moving.death, planTick(tick));
    }
    return fate;
}

// An awake body meeting the world at its predicted pose over a substep of
// h from its start pose, ending at a tick of the plan, as the core's Meet
// for a body without pairs: its contacts with the colliders at its shape
// and size then (those past the most counted); touched, its prediction
// symplectic Euler's, then the stabilizing, pressing, its velocities from
// what that moves and turns it by, restitution and its strike, its first
// contact struck faster than twice gravity's speed over the substep.
fn meetWorld(b: ptr<function, Body>, x0: vec3<f32>, q0: vec4<f32>, h: f32, since: u32,
             ticks: u32, hulls: bool) -> Fate {
    let size = rigidSizeOf(*b);
    let m = (*b).moving;
    gatherContacts(m.place, m.turning.orientation, x0, q0, shapeOf(size), rigidReach(size), hulls);
    var fate = Fate();
    fate.capped = touching.capped;
    fate.searches = touching.searches;
    if (touching.count == 0u) {
        return fate;
    }
    let mass = rigidMass(size);
    let scale = turnScale(*b, since);
    var body = Solid(m.place, m.velocity, m.turning.angular * scale, x0, m.turning.orientation, q0,
                     mass.inverseMass, mass.inverse, mass.massUnit, mass.lengthUnit,
                     vec3<f32>(0.0));
    speedsOf(body);
    predictBody(&body, h);
    stabilizePasses(&body);
    pressPasses(&body, h);
    correctBody(&body, principalOf(mass), h);
    let still = 2.0 * params.gravity.w * h;
    bouncePasses(&body, h, still);
    (*b).moving.place = body.x;
    (*b).moving.velocity = body.v;
    (*b).moving.turning.angular = ownTurning(m.turning.angular, body.w, scale);
    (*b).moving.turning.orientation = body.q;
    for (var j = 0u; j < touching.count; j++) {
        let c = touching.items[j];
        if (c.lambda > 0.0 && c.speed < -still) {
            let struck = strikeBody(b, c, since + ticks);
            fate.contacts = struck.contacts;
            fate.contacted = true;
            fate.first = struck.first;
            fate.tick = struck.tick;
            fate.velocity = struck.velocity;
            break;
        }
    }
    return fate;
}

// A step's fate gaining a substep's: its strikes and drops summed, its
// first strike kept.
fn joinFates(fate: ptr<function, Fate>, moved: Fate) {
    (*fate).contacts += moved.contacts;
    (*fate).capped += moved.capped;
    (*fate).searches += moved.searches;
    if (moved.contacted && !(*fate).contacted) {
        (*fate).contacted = true;
        (*fate).first = moved.first;
        (*fate).tick = moved.tick;
        (*fate).velocity = moved.velocity;
    }
}

// A body's step's drops past the most and its searches stopped at their
// cap in a word, as offsets sums them (MVFX_GPU_RIGID_CONTACTS_DROPPED and
// MVFX_GPU_RIGID_SEARCH_STOP_COUNT): the drops in the low 24 bits, the searches
// in the high 8, each held at its most.
fn rigidCounts(fate: Fate) -> u32 {
    return min(fate.capped, 0xFFFFFFu) | (min(fate.searches, 0xFFu) << 24u);
}

// Rigid: each live body's substeps, its settling and its velocity held
// (as the core's HoldSpeeds), the ended (marked by update) skipped; its
// first strike noted for its event, and the contacts it dropped past the
// most in its alive word of the other buffer, free until the scatter,
// which offsets sums (MVFX_GPU_RIGID_CONTACTS_DROPPED).
@compute @workgroup_size(64, 1, 1)
fn rigid(@builtin(global_invocation_id) id: vec3<u32>) {
    moveBodies(id.x, false);
}

// Rigid for bodies of a hull: its search and its faces are half of what a
// driver compiles for them.
@compute @workgroup_size(64, 1, 1)
fn rigidHulls(@builtin(global_invocation_id) id: vec3<u32>) {
    moveBodies(id.x, true);
}

fn moveBodies(first: u32, hulls: bool) {
    let c = params.counts.x;
    let live = counts[0];
    for (var i = first; i < live; i += params.modes.z * 64u) {
        moved[params.words.alive * c + i] = 0u;
        if (source[params.words.alive * c + i] == LIVE_ENDED) {
            continue;
        }
        var b = loadBody(i);
        // Its event's life the step's first: only a strike shortens it.
        let inverseLife = b.moving.inverseLife;
        var fate = Fate();
        for (var s = 0u; s < params.rigid.y; s++) {
            let span = rigidSpan(s);
            if (span.y > 0u) {
                joinFates(&fate, rigidSubstep(&b, span.x, span.y, hulls));
            }
        }
        if (params.rigid.z != NONE) {
            settleBody(&b, secondsOf(vec2<u32>(params.counts.z, 0u)));
        }
        b.moving.velocity = holdSpeed(b.moving.velocity);
        if (fate.contacted) {
            noteUnitContact(i, fate.tick, fate.first, fate.velocity, inverseLife);
        }
        moved[params.words.alive * c + i] = rigidCounts(fate);
        storeBody(i, b);
    }
}

// A rigid body born at a tick of the plan as birth j draws it, at its
// place and velocity at its tick: its substeps from its birth, each from
// the later of its start and the birth, as the core's
// mvfxIntegrateRigidNewborn (awake, meeting the world alone), the step's
// fate of its strikes. One born at the plan's end takes none, as the core's newborn
// there moves over no time.
// The farthest a hull may reach (MVFX_MAX_HULL_REACH, 2^28).
const MOST_HULL_REACH: f32 = 268435456.0;

// Whether a hull of a size as born reaches past MOST_HULL_REACH at the
// most its size over life scales it, as the core's PastReach.
fn pastReach(size: vec3<f32>) -> bool {
    if (params.rigid.x != RIGID_HULL) {
        return false;
    }
    let most = max(max(params.growth.x, params.growth.y), params.growth.z);
    return !(rigidReach(size) * most <= MOST_HULL_REACH);
}

fn rigidNewborn(j: u32, place: vec3<f32>, velocity: vec3<f32>, hulls: bool,
                b: ptr<function, Body>) -> Fate {
    let b0 = birthWord(j, 0u);
    let b1 = birthWord(j, 1u);
    (*b).moving.place = place;
    (*b).moving.velocity = velocity;
    (*b).moving.turning = bornTurning(j);
    var birth = vec2<u32>(0u);
    var death = vec2<u32>(0u);
    birthTicks(b0, b1, &birth, &death);
    (*b).moving.birth = birth;
    (*b).moving.death = death;
    (*b).moving.inverseLife = bitcast<f32>(b1.y);
    (*b).moving.dragScale = dragScaleOf(j);
    (*b).size = bornSize(j);
    var fate = Fate();
    // Killed as it is born, unmoved and meeting nothing (killBirths
    // counts it, BIRTH_HUGE).
    if (pastReach((*b).size)) {
        fate.killed = true;
        fate.inverseLife = (*b).moving.inverseLife;
        fate.death = (*b).moving.death;
        return fate;
    }
    for (var s = 0u; s < params.rigid.y; s++) {
        let span = rigidSpan(s);
        let since = max(span.x, b0.z);
        let to = span.x + span.y;
        if (to > since) {
            joinFates(&fate, rigidSubstep(b, since, to - since, hulls));
        }
    }
    fate.killed = (*b).moving.killed;
    fate.inverseLife = (*b).moving.inverseLife;
    fate.death = (*b).moving.death;
    return fate;
}
