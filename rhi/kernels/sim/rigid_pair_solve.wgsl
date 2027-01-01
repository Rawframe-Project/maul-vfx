// The sim kernel's rigid pairs' solve (spliced into sim.wgsl beside
// sim/rigid_pairs.wgsl), as the core's src/rigid_pair.c: the pool's
// contacts, a run's passes pushing its two bodies apart and its
// restitution, and its patch's friction between them.

// A pair's contact in the pool, as the core's mvfxPairContact: its bodies
// (the lower index first), its points on each in their frames, its normal
// (from b toward a), its multipliers and its friction's sums.
struct PairContact {
    a: u32,
    b: u32,
    onA: vec3<f32>,
    onB: vec3<f32>,
    normal: vec3<f32>,
    lambda: f32,
    speed: f32,
    applied: f32,
    rubbed: f32,
    slowed: f32,
    twisted: f32,
    spun: f32,
}

const PAIR_WORDS: u32 = 18u;

fn storePair(at: u32, c: PairContact) {
    blocks[at] = c.a;
    blocks[at + 1u] = c.b;
    storeVector(at + 2u, c.onA);
    storeVector(at + 5u, c.onB);
    storeVector(at + 8u, c.normal);
    blocks[at + 11u] = bitcast<u32>(c.lambda);
    blocks[at + 12u] = bitcast<u32>(c.speed);
    blocks[at + 13u] = bitcast<u32>(c.applied);
    blocks[at + 14u] = bitcast<u32>(c.rubbed);
    blocks[at + 15u] = bitcast<u32>(c.slowed);
    blocks[at + 16u] = bitcast<u32>(c.twisted);
    blocks[at + 17u] = bitcast<u32>(c.spun);
}

fn loadPair(at: u32) -> PairContact {
    var c = PairContact();
    c.a = blocks[at];
    c.b = blocks[at + 1u];
    c.onA = loadVector(at + 2u);
    c.onB = loadVector(at + 5u);
    c.normal = loadVector(at + 8u);
    c.lambda = bitcast<f32>(blocks[at + 11u]);
    c.speed = bitcast<f32>(blocks[at + 12u]);
    c.applied = bitcast<f32>(blocks[at + 13u]);
    c.rubbed = bitcast<f32>(blocks[at + 14u]);
    c.slowed = bitcast<f32>(blocks[at + 15u]);
    c.twisted = bitcast<f32>(blocks[at + 16u]);
    c.spun = bitcast<f32>(blocks[at + 17u]);
    return c;
}

// A contact's offsets from both bodies' centers in the world and its depth,
// at the bodies' poses or their start poses, as the core's PairDepth.
fn pairDepth(c: PairContact, a: Solid, b: Solid, start: bool, ra: ptr<function, vec3<f32>>,
             rb: ptr<function, vec3<f32>>) -> f32 {
    *ra = rotate(select(a.q, a.q0, start), c.onA);
    *rb = rotate(select(b.q, b.q0, start), c.onB);
    let xa = select(a.x, a.x0, start);
    let xb = select(b.x, b.x0, start);
    return dot3(xa + *ra - xb - *rb, c.normal);
}

// The speed along the normal of a's point from b's, as the core's
// PairSpeed.
fn pairSpeed(c: PairContact, a: Solid, b: Solid, ra: vec3<f32>, rb: vec3<f32>) -> f32 {
    return dot3(pointVelocity(a, ra) - pointVelocity(b, rb), c.normal);
}

// A run's patch between two bodies, as the core's PairPatch: its points'
// offsets on each at the pose and the start pose, its normal, its load
// and impulses, its radius and each body's spread of contacts.
struct PairPatch {
    onA: vec3<f32>,
    onB: vec3<f32>,
    ra: vec3<f32>,
    rb: vec3<f32>,
    ra0: vec3<f32>,
    rb0: vec3<f32>,
    n: vec3<f32>,
    load: f32,
    pressed: f32,
    radius: f32,
    spreadA: array<vec3<f32>, 8>,
    spreadB: array<vec3<f32>, 8>,
    count: u32,
}

// The patch of the pool's contacts first to end, as the core's PatchOf;
// false when none pushed. pushed holds each one's lambda and applied after
// the pass: read back from the pool they might be the ones from before it
// (docs/operations/kernels.md). A pair has at most MOST_CONTACTS.
fn pairPatchOf(a: Solid, b: Solid, first: u32, end: u32, pushed: array<vec2<f32>, 8>, h: f32,
               out: ptr<function, PairPatch>) -> bool {
    var area = PairContact();
    (*out).load = 0.0;
    (*out).pressed = 0.0;
    (*out).radius = 0.0;
    (*out).count = 0u;
    for (var i = first; i < end; i++) {
        let c = loadPair(poolAt(i));
        let lambda = max(pushed[i - first].x, 0.0);
        (*out).load += lambda;
        (*out).pressed += select(0.0, lambda / h + pushed[i - first].y, lambda > 0.0);
        area.onA += lambda * c.onA;
        area.onB += lambda * c.onB;
        area.normal += lambda * c.normal;
    }
    var n = area.normal;
    if (!((*out).load > 0.0) || !normalized(&n)) {
        return false;
    }
    area.normal = n;
    area.onA /= (*out).load;
    area.onB /= (*out).load;
    (*out).onA = area.onA;
    (*out).onB = area.onB;
    (*out).n = n;
    var ra = vec3<f32>(0.0);
    var rb = vec3<f32>(0.0);
    _ = pairDepth(area, a, b, true, &ra, &rb);
    (*out).ra0 = ra;
    (*out).rb0 = rb;
    _ = pairDepth(area, a, b, false, &ra, &rb);
    (*out).ra = ra;
    (*out).rb = rb;
    let local = rotate(conjugate(a.q), n);
    for (var i = first; i < end; i++) {
        let c = loadPair(poolAt(i));
        let lambda = max(pushed[i - first].x, 0.0);
        (*out).radius += lambda * bodyAcross(a, c.onA - area.onA, local);
        if ((*out).count < MOST_CONTACTS) {
            (*out).spreadA[(*out).count] = rotate(a.q, c.onA);
            (*out).spreadB[(*out).count] = rotate(b.q, c.onB);
            (*out).count += 1u;
        }
    }
    (*out).radius /= (*out).load;
    return true;
}

// Lever for the body's point on, in its frame, along unit n of the world:
// the lever in the body's frame, as the core's LeverOf.
fn leverOf(b: Solid, on: vec3<f32>, n: vec3<f32>, balance: f32, impulse: f32) -> vec3<f32> {
    return lever(on, rotate(conjugate(b.q), n), balance, impulse);
}

// How far a body's spread reaches along unit u times sign, 0 at least.
fn spreadReach(held: PairPatch, ofA: bool, u: vec3<f32>, sign: f32) -> f32 {
    var p = held;
    var reach = 0.0;
    for (var i = 0u; i < p.count; i++) {
        reach = max(reach, sign * dot3(select(p.spreadB[i], p.spreadA[i], ofA), u));
    }
    return reach;
}

// Where a pair patch's friction along unit e of a size acts on each body,
// and the impulse that stops its slide along it, as the core's StopAlong.
fn stopPairAlong(a: Solid, b: Solid, p: PairPatch, e: vec3<f32>, load: f32, impulse: f32,
                 size: f32, la: ptr<function, vec3<f32>>, lb: ptr<function, vec3<f32>>) -> f32 {
    let way = select(1.0, -1.0, size < 0.0);
    *la = leverOf(a, p.onA, p.n, load * spreadReach(p, true, e, way), impulse);
    *lb = leverOf(b, p.onB, p.n, load * spreadReach(p, false, e, -way), impulse);
    return size / (bodyWeight(a, a.q, *la, e) + bodyWeight(b, b.q, *lb, e));
}

// A pair patch's static friction, as the core's mvfxRubPatch with b.
fn rubPair(a: ptr<function, Solid>, b: ptr<function, Solid>, p: PairPatch,
           rubbed: ptr<function, f32>) {
    let slide = ((*a).x + p.ra - (*a).x0 - p.ra0) - ((*b).x + p.rb - (*b).x0 - p.rb0);
    let along = dot3(slide, p.n);
    let st = slide - along * p.n;
    let slid = bodyLength(*a, st);
    if (!(slid > 0.0) || !(p.load > 0.0)) {
        return;
    }
    let u = st / slid;
    let holding = slid / ((*a).inverseMass + (*b).inverseMass);
    if (!(*rubbed + holding <= params.rigidContact.y * p.load)) {
        return;
    }
    *rubbed += holding;
    var whole = p;
    var offsets = array<vec3<f32>, 8>();
    for (var i = 0u; i < p.count; i++) {
        offsets[i] = whole.spreadA[i];
    }
    var parts = partsOf(*a, &offsets, p.count, u, p.n);
    let held = select(0.0, p.load, parts.balances);
    for (var i = 0u; i < parts.count; i++) {
        let e = parts.axes[i];
        let share = parts.shares[i];
        var la = vec3<f32>(0.0);
        var lb = vec3<f32>(0.0);
        let lambda = stopPairAlong(*a, *b, p, e, held, *rubbed * abs(share), slid * share, &la,
                                   &lb);
        bodyPush(a, (*a).q, la, -lambda * e, false);
        bodyPush(b, (*b).q, lb, lambda * e, false);
    }
}

// A pair patch's dynamic friction, as the core's mvfxSlowPatch with b.
fn slowPair(a: ptr<function, Solid>, b: ptr<function, Solid>, p: PairPatch,
            slowed: ptr<function, f32>) {
    var v = pointVelocity(*a, p.ra) - pointVelocity(*b, p.rb);
    v -= dot3(v, p.n) * p.n;
    let speed = bodyLength(*a, v);
    if (!(speed > 0.0)) {
        return;
    }
    let u = v / speed;
    let limit = params.rigidContact.z * p.pressed;
    var whole = p;
    var offsets = array<vec3<f32>, 8>();
    for (var i = 0u; i < p.count; i++) {
        offsets[i] = whole.spreadA[i];
    }
    var parts = partsOf(*a, &offsets, p.count, u, p.n);
    let held = select(0.0, p.pressed, parts.balances);
    let left = max(limit - *slowed, 0.0);
    var taken = 0.0;
    for (var i = 0u; i < parts.count; i++) {
        let e = parts.axes[i];
        let share = parts.shares[i];
        var la = vec3<f32>(0.0);
        var lb = vec3<f32>(0.0);
        let stop = stopPairAlong(*a, *b, p, e, held, limit * abs(share), speed * share, &la, &lb);
        let part = clamp(stop, -left * abs(share), left * abs(share));
        taken += part * part;
        bodyKick(a, la, -part * e);
        bodyKick(b, lb, part * e);
    }
    *slowed += sqrt(taken);
}

// The body's mass unit times its length unit squared, as an exponent.
fn turningUnit(b: Solid) -> i32 {
    return b.massUnit + 2 * b.lengthUnit;
}

// The smaller of a pair's turning units, as the core's TurningBody's.
fn pairTurning(a: Solid, b: Solid) -> i32 {
    return min(turningUnit(a), turningUnit(b));
}

// The body's turn from an impulse v against turning in a unit of
// 2^turning, as the core's TurningTimes.
fn turningTimes(b: Solid, turning: i32, v: vec3<f32>) -> vec3<f32> {
    return ldexp(inverseInertiaTimes(b, v), vec3<i32>(turning - turningUnit(b)));
}

// The pair's weight for turning about unit n, as the core's TwistWeight.
fn pairTwistWeight(a: Solid, b: Solid, n: vec3<f32>) -> f32 {
    let turning = pairTurning(a, b);
    return dot3(n, turningTimes(a, turning, n)) + dot3(n, turningTimes(b, turning, n));
}

// The most a pair patch's friction against turning takes, as the core's
// mvfxTurnLimit with b.
fn pairTurnLimit(a: Solid, b: Solid, load: f32, radius: f32) -> f32 {
    var least = a;
    if (turningUnit(b) < turningUnit(a)) {
        least = b;
    }
    return ldexp(load, a.massUnit - least.massUnit - least.lengthUnit) *
           ldexp(radius, -least.lengthUnit);
}

// A pair patch's twist held, as the core's mvfxTwistPatch with b.
fn twistPair(a: ptr<function, Solid>, b: ptr<function, Solid>, n: vec3<f32>, limit: f32,
             twisted: ptr<function, f32>) {
    let turn = turnAbout(*a, n) - turnAbout(*b, n);
    let weight = pairTwistWeight(*a, *b, n);
    if (turn == 0.0 || !(weight > 0.0)) {
        return;
    }
    let holding = abs(turn) / weight;
    if (!(*twisted + holding <= params.rigidContact.y * limit)) {
        return;
    }
    *twisted += holding;
    let l = -turn / weight * n;
    let turning = pairTurning(*a, *b);
    let backA = turningTimes(*a, turning, l);
    let backB = turningTimes(*b, turning, -l);
    (*a).q = turnFirst((*a).q, backA);
    (*b).q = turnFirst((*b).q, backB);
    (*a).w += turnedFirst(backA);
    (*b).w += turnedFirst(backB);
}

// A pair patch's spin slowed, as the core's mvfxUnspinPatch with b.
fn unspinPair(a: ptr<function, Solid>, b: ptr<function, Solid>, n: vec3<f32>, limit: f32,
              spun: ptr<function, f32>) {
    let spin = dot3((*a).w, n) - dot3((*b).w, n);
    let weight = pairTwistWeight(*a, *b, n);
    if (spin == 0.0 || !(weight > 0.0)) {
        return;
    }
    let j = min(abs(spin) / weight, max(limit - *spun, 0.0));
    *spun += j;
    let l = select(1.0, -1.0, spin > 0.0) * j * n;
    let turning = pairTurning(*a, *b);
    (*a).w += turningTimes(*a, turning, l);
    (*b).w += turningTimes(*b, turning, -l);
}

// Holds a run's contacts where post-stabilization found them, as the
// core's HoldStabilized: their slide across the mean normal at the
// contacts' mean point pushed back.
fn holdPair(a: ptr<function, Solid>, b: ptr<function, Solid>, first: u32, end: u32,
            onA: vec3<f32>, onB: vec3<f32>, before: vec3<f32>) {
    let after = (*a).x0 + rotate((*a).q0, onA) - (*b).x0 - rotate((*b).q0, onB);
    var n = vec3<f32>(0.0);
    for (var i = first; i < end; i++) {
        n += loadVector(poolAt(i) + 8u);
    }
    if (!normalized(&n)) {
        return;
    }
    var slide = after - before;
    slide -= dot3(slide, n) * n;
    let slid = bodyLength(*a, slide);
    if (!(slid > 0.0)) {
        return;
    }
    let u = slide / slid;
    let qa = (*a).q0;
    let qb = (*b).q0;
    let lambda = slid / (bodyWeight(*a, qa, onA, u) + bodyWeight(*b, qb, onB, u));
    bodyPush(a, qa, onA, -lambda * u, true);
    bodyPush(b, qb, onB, lambda * u, true);
}

// Bodies i and j as a pair's solve takes them, as the core's PairBodies:
// in the lighter's mass unit, each in its own length unit.
fn pairSolids(i: u32, j: u32, left: bool, a: ptr<function, Solid>, b: ptr<function, Solid>) {
    *a = loadSolid(i);
    *b = loadSolid(j);
    let unit = min((*a).massUnit, (*b).massUnit);
    toUnits(a, unit, (*a).lengthUnit);
    toUnits(b, unit, (*b).lengthUnit);
    if (left) {
        shareMass(i, a);
        shareMass(j, b);
    }
}

// Run r's bodies i and j after its solve: stored, or what they moved by
// for a run without a colour (sim/rigid_pair_left.wgsl).
fn storePairMoved(r: u32, i: u32, j: u32, a: Solid, b: Solid, left: bool, stage: u32) {
    if (left) {
        storeMove(blocks[runPriorityAt(r)], i, a, stage);
        storeMove(blocks[runNextAt(r)], j, b, stage);
        return;
    }
    storeMoved(i, a);
    storeMoved(j, b);
}

// A pass over the run first to end, as the core's SolvePair: stabilizing
// (start) or pushing apart, one without a colour (left) with its shares of
// the masses and out of the depth its start pose does not have, then with
// friction the run's static friction.
fn solvePair(r: u32, first: u32, end: u32, start: bool, friction: bool, backward: bool, left: bool,
             h: f32) {
    let head = loadPair(poolAt(first));
    var a: Solid;
    var b: Solid;
    pairSolids(head.a, head.b, left, &a, &b);
    var onA = vec3<f32>(0.0);
    var onB = vec3<f32>(0.0);
    let count = f32(end - first);
    for (var i = first; i < end; i++) {
        onA += loadVector(poolAt(i) + 2u) / count;
        onB += loadVector(poolAt(i) + 5u) / count;
    }
    let before = a.x0 + rotate(a.q0, onA) - b.x0 - rotate(b.q0, onB);
    var pushed = array<vec2<f32>, 8>();
    for (var step = 0u; step < end - first; step++) {
        let k = passIndex(end - first, step, backward);
        let at = poolAt(first + k);
        let c = loadPair(at);
        pushed[k] = vec2<f32>(c.lambda, c.applied);
        var ra = vec3<f32>(0.0);
        var rb = vec3<f32>(0.0);
        var depth = pairDepth(c, a, b, start, &ra, &rb);
        if (left && !start) {
            var ra0 = vec3<f32>(0.0);
            var rb0 = vec3<f32>(0.0);
            depth -= min(pairDepth(c, a, b, true, &ra0, &rb0), 0.0);
        }
        if (!(depth < 0.0)) {
            continue;
        }
        let qa = select(a.q, a.q0, start);
        let qb = select(b.q, b.q0, start);
        let lambda =
            -depth / (bodyWeight(a, qa, c.onA, c.normal) + bodyWeight(b, qb, c.onB, c.normal));
        if (!start) {
            pushed[k] = vec2<f32>(c.lambda + lambda, c.applied);
            blocks[at + 11u] = bitcast<u32>(c.lambda + lambda);
        }
        bodyPush(&a, qa, c.onA, lambda * c.normal, start);
        bodyPush(&b, qb, c.onB, -lambda * c.normal, start);
    }
    if (start) {
        holdPair(&a, &b, first, end, onA, onB, before);
    }
    var area = PairPatch();
    if (friction && pairPatchOf(a, b, first, end, pushed, h, &area)) {
        let at = poolAt(first);
        var rubbed = bitcast<f32>(blocks[at + 14u]);
        rubPair(&a, &b, area, &rubbed);
        blocks[at + 14u] = bitcast<u32>(rubbed);
        var twisted = bitcast<f32>(blocks[at + 16u]);
        twistPair(&a, &b, area.n, pairTurnLimit(a, b, area.load, area.radius), &twisted);
        blocks[at + 16u] = bitcast<u32>(twisted);
    }
    storePairMoved(r, head.a, head.b, a, b, left, select(1u, 0u, start));
}

// A pass of restitution over the run first to end, then its patch's
// dynamic friction, as the core's BouncePair.
fn bouncePair(r: u32, first: u32, end: u32, backward: bool, left: bool, h: f32, still: f32) {
    let head = loadPair(poolAt(first));
    var a: Solid;
    var b: Solid;
    pairSolids(head.a, head.b, left, &a, &b);
    var pushed = array<vec2<f32>, 8>();
    for (var step = 0u; step < end - first; step++) {
        let k = passIndex(end - first, step, backward);
        let at = poolAt(first + k);
        let c = loadPair(at);
        pushed[k] = vec2<f32>(c.lambda, c.applied);
        if (!(c.lambda > 0.0)) {
            continue;
        }
        var ra = vec3<f32>(0.0);
        var rb = vec3<f32>(0.0);
        _ = pairDepth(c, a, b, false, &ra, &rb);
        let normal = pairSpeed(c, a, b, ra, rb);
        let weight = bodyWeight(a, a.q, c.onA, c.normal) + bodyWeight(b, b.q, c.onB, c.normal);
        let bounce = select(0.0, params.rigidContact.x, c.speed < -still);
        let aim = -bounce * min(c.speed, 0.0);
        let total = max(c.applied + (aim - normal) / weight, -c.lambda / h);
        let j = total - c.applied;
        pushed[k] = vec2<f32>(c.lambda, total);
        blocks[at + 13u] = bitcast<u32>(total);
        bodyKick(&a, c.onA, j * c.normal);
        bodyKick(&b, c.onB, -j * c.normal);
    }
    var area = PairPatch();
    if (pairPatchOf(a, b, first, end, pushed, h, &area)) {
        let at = poolAt(first);
        var slowed = bitcast<f32>(blocks[at + 15u]);
        slowPair(&a, &b, area, &slowed);
        blocks[at + 15u] = bitcast<u32>(slowed);
        var spun = bitcast<f32>(blocks[at + 17u]);
        unspinPair(&a, &b, area.n,
                   pairTurnLimit(a, b, params.rigidContact.z * area.pressed, area.radius), &spun);
        blocks[at + 17u] = bitcast<u32>(spun);
    }
    storePairMoved(r, head.a, head.b, a, b, left, 2u);
}
