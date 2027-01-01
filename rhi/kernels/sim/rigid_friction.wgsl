// The sim kernel's rigid bodies' friction by patches (spliced into sim.wgsl
// beside sim/rigid_contacts.wgsl), as the core's src/rigid_body.c: where a
// patch's friction acts on a body, in which parts it is taken, and its
// static and dynamic friction against sliding and against turning about
// its normal. sim/rigid_pair_solve.wgsl has the same between two bodies.

// Where a friction impulse along the patch acts on the body at offset r,
// along unit n, both in one frame, as the core's Lever.
fn lever(r: vec3<f32>, n: vec3<f32>, balance: f32, impulse: f32) -> vec3<f32> {
    let along = dot3(r, n);
    let tipping = impulse * abs(along);
    var level = select(1.0, 0.0, tipping > 0.0);
    if (balance > 0.0) {
        level = min(max((1.05 * balance - tipping) / (0.1 * balance), 0.0), 1.0);
    }
    return r - level * along * n;
}

// How far a patch reaches from its center along unit u, 0 at least.
fn patchReach(held: Patch, u: vec3<f32>) -> f32 {
    var p = held;
    var reach = 0.0;
    for (var i = 0u; i < p.spreadCount; i++) {
        reach = max(reach, dot3(p.spread[i], u));
    }
    return reach;
}

// A patch's friction along a unit as parts along axes of its own, as the
// core's FrictionParts.
struct FrictionParts {
    count: u32,
    balances: bool,
    axes: array<vec3<f32>, 2>,
    shares: vec2<f32>,
}

// The core's LINE_SPREAD and POINT_SPREAD.
const LINE_SPREAD: f32 = 0.25;
const POINT_SPREAD: f32 = 1e-6;

// The parts of friction along unit u, across unit n, of a patch whose
// contacts lie at offsets from body b's center, as the core's PartsOf: a
// line's along it and across it, a point's that balance nothing, another
// patch's whole. The offsets are copied one by one and pointed to: Metal
// refuses what spirv-cross writes for a struct's array handed over whole.
fn partsOf(b: Solid, offsets: ptr<function, array<vec3<f32>, 8>>, count: u32, u: vec3<f32>,
           n: vec3<f32>) -> FrictionParts {
    var parts = FrictionParts(1u, true, array<vec3<f32>, 2>(u, vec3<f32>(0.0)),
                              vec2<f32>(1.0, 0.0));
    let aside = cross3(n, u);
    var flat = array<vec2<f32>, 8>();
    var mean = vec2<f32>(0.0);
    var far = 0.0;
    for (var i = 0u; i < count; i++) {
        let offset = inLength(b, (*offsets)[i]);
        let at = vec2<f32>(dot3(offset, u), dot3(offset, aside));
        flat[i] = at;
        mean += at / f32(count);
        far = max(far, dot3(offset, offset));
    }
    var uu = 0.0;
    var aa = 0.0;
    var ua = 0.0;
    for (var i = 0u; i < count; i++) {
        let d = flat[i] - mean;
        uu += d.x * d.x;
        aa += d.y * d.y;
        ua += d.x * d.y;
    }
    let middle = 0.5 * (uu + aa);
    let half = 0.5 * (uu - aa);
    let apart = sqrt(half * half + ua * ua);
    if (!(middle + apart > POINT_SPREAD * far)) {
        parts.balances = false;
        return parts;
    }
    if (middle - apart >= LINE_SPREAD * (middle + apart)) {
        return parts;
    }
    let c = sqrt(max(0.5 + 0.5 * half / apart, 0.0));
    let size = sqrt(max(0.5 - 0.5 * half / apart, 0.0));
    let s = select(size, -size, ua < 0.0);
    parts.count = 2u;
    parts.axes = array<vec3<f32>, 2>(c * u + s * aside, c * aside - s * u);
    parts.shares = vec2<f32>(c, -s);
    return parts;
}

// Where friction along unit e of a size acts on the body, and the impulse
// that stops its slide along it, as the core's StopAlong with no second
// body.
fn stopAlong(b: Solid, on: vec3<f32>, p: Patch, e: vec3<f32>, load: f32, impulse: f32, size: f32,
             l: ptr<function, vec3<f32>>) -> f32 {
    let way = select(1.0, -1.0, size < 0.0);
    *l = lever(on, rotate(conjugate(b.q), p.n), load * patchReach(p, way * e), impulse);
    return size / bodyWeight(b, b.q, *l, e);
}

// A patch's static friction against the world, as the core's
// mvfxRubPatch with no second body.
fn rubPatch(b: ptr<function, Solid>, on: vec3<f32>, r: vec3<f32>, r0: vec3<f32>, p: Patch,
            rubbed: ptr<function, f32>) {
    let slide = (*b).x + r - (*b).x0 - r0;
    let along = dot3(slide, p.n);
    let st = slide - along * p.n;
    let slid = bodyLength(*b, st);
    if (!(slid > 0.0) || !(p.load > 0.0)) {
        return;
    }
    let u = st / slid;
    let holding = slid / (*b).inverseMass;
    if (!(*rubbed + holding <= params.rigidContact.y * p.load)) {
        return;
    }
    *rubbed += holding;
    var whole = p;
    var offsets = array<vec3<f32>, 8>();
    for (var i = 0u; i < p.spreadCount; i++) {
        offsets[i] = whole.spread[i];
    }
    var parts = partsOf(*b, &offsets, p.spreadCount, u, p.n);
    let held = select(0.0, p.load, parts.balances);
    for (var i = 0u; i < parts.count; i++) {
        let e = parts.axes[i];
        let share = parts.shares[i];
        var l = vec3<f32>(0.0);
        let lambda = stopAlong(*b, on, p, e, held, *rubbed * abs(share), slid * share, &l);
        bodyPush(b, (*b).q, l, -lambda * e, false);
    }
}

// A patch's dynamic friction, as the core's mvfxSlowPatch.
fn slowPatch(b: ptr<function, Solid>, on: vec3<f32>, r: vec3<f32>, p: Patch,
             slowed: ptr<function, f32>) {
    var v = pointVelocity(*b, r);
    v -= dot3(v, p.n) * p.n;
    let speed = bodyLength(*b, v);
    if (!(speed > 0.0)) {
        return;
    }
    let u = v / speed;
    let limit = params.rigidContact.z * p.pressed;
    var whole = p;
    var offsets = array<vec3<f32>, 8>();
    for (var i = 0u; i < p.spreadCount; i++) {
        offsets[i] = whole.spread[i];
    }
    var parts = partsOf(*b, &offsets, p.spreadCount, u, p.n);
    let held = select(0.0, p.pressed, parts.balances);
    let left = max(limit - *slowed, 0.0);
    var taken = 0.0;
    for (var i = 0u; i < parts.count; i++) {
        let e = parts.axes[i];
        let share = parts.shares[i];
        var l = vec3<f32>(0.0);
        let stop = stopAlong(*b, on, p, e, held, limit * abs(share), speed * share, &l);
        let part = clamp(stop, -left * abs(share), left * abs(share));
        taken += part * part;
        bodyKick(b, l, -part * e);
    }
    *slowed += sqrt(taken);
}

// The body's turn over the substep about unit n (to first order).
fn turnAbout(b: Solid, n: vec3<f32>) -> f32 {
    let dq = multiplyRotations(b.q, conjugate(b.q0));
    return select(2.0, -2.0, dq.w < 0.0) * dot3(dq.xyz, n);
}

fn twistWeight(b: Solid, n: vec3<f32>) -> f32 {
    return dot3(n, inverseInertiaTimes(b, n));
}

fn twistPatch(b: ptr<function, Solid>, n: vec3<f32>, limit: f32, twisted: ptr<function, f32>) {
    let turn = turnAbout(*b, n);
    let weight = twistWeight(*b, n);
    if (turn == 0.0 || !(weight > 0.0)) {
        return;
    }
    let holding = abs(turn) / weight;
    if (!(*twisted + holding <= params.rigidContact.y * limit)) {
        return;
    }
    *twisted += holding;
    let back = inverseInertiaTimes(*b, -turn / weight * n);
    (*b).q = turnFirst((*b).q, back);
    (*b).w += turnedFirst(back);
}

fn unspinPatch(b: ptr<function, Solid>, n: vec3<f32>, limit: f32, spun: ptr<function, f32>) {
    let spin = dot3((*b).w, n);
    let weight = twistWeight(*b, n);
    if (spin == 0.0 || !(weight > 0.0)) {
        return;
    }
    let j = min(abs(spin) / weight, max(limit - *spun, 0.0));
    *spun += j;
    (*b).w += inverseInertiaTimes(*b, select(1.0, -1.0, spin > 0.0) * j * n);
}
