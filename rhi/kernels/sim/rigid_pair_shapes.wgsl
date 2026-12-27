// The sim kernel's rigid pairs' contacts of capsules and hulls (spliced
// into sim.wgsl beside sim/rigid_pairs.wgsl), as the core's
// mvfxGatherPairContacts: two capsules by their cores, two hulls as two
// polytopes.

// The share along p0 to p1 nearest q, held to the segment, as the core's
// NearestShare.
fn nearestShare(p0: vec3<f32>, p1: vec3<f32>, q: vec3<f32>) -> f32 {
    let d = p1 - p0;
    let square = dot3(d, d);
    return select(0.0, min(max(dot3(q - p0, d) / square, 0.0), 1.0), square > 0.0);
}

// Where two segments pass each other nearest within both, not at an end of
// either, as the core's Passing: the shares; below 0 when there is none.
fn passing(a0: vec3<f32>, a1: vec3<f32>, b0: vec3<f32>, b1: vec3<f32>) -> vec2<f32> {
    let alongA = a1 - a0;
    let alongB = b1 - b0;
    let between = b0 - a0;
    // b's direction and the way to it with their parts along a taken out:
    // seen down a, a is a point and b a line, passing it nearest at t.
    let square = dot3(alongA, alongA);
    let turn = select(0.0, dot3(alongB, alongA) / square, square > 0.0);
    let offset = select(0.0, dot3(between, alongA) / square, square > 0.0);
    let across = alongB - turn * alongA;
    let wide = dot3(across, across);
    let t = select(0.0, -dot3(between - offset * alongA, across) / wide, wide > 0.0);
    let s = offset + t * turn;
    let within = s > 0.0 && s < 1.0 && t > 0.0 && t < 1.0;
    return select(vec2<f32>(-1.0), vec2<f32>(s, t), within);
}

// Two capsules, as the core's CapsulePair: where their cores pass each
// other, and each core's ends with the other's nearest, each pair of shares
// once (CoreToCore each).
fn capsulePair(x: vec3<f32>, q: vec4<f32>, sa: Shape, xb: vec3<f32>, qb: vec4<f32>, sb: Shape) {
    let a0 = x + rotate(q, coreAt(sa, 0.0));
    let a1 = x + rotate(q, coreAt(sa, 1.0));
    let b0 = xb + rotate(qb, coreAt(sb, 0.0));
    let b1 = xb + rotate(qb, coreAt(sb, 1.0));
    var shares = array<vec2<f32>, 5>(passing(a0, a1, b0, b1),
                                     vec2<f32>(0.0, nearestShare(b0, b1, a0)),
                                     vec2<f32>(1.0, nearestShare(b0, b1, a1)),
                                     vec2<f32>(nearestShare(a0, a1, b0), 0.0),
                                     vec2<f32>(nearestShare(a0, a1, b1), 1.0));
    for (var i = 0u; i < 5u; i++) {
        var fresh = shares[i].x >= 0.0;
        for (var j = 0u; fresh && j < i; j++) {
            fresh = abs(shares[i].x - shares[j].x) > 1e-4 || abs(shares[i].y - shares[j].y) > 1e-4;
        }
        if (!fresh) {
            continue;
        }
        let pa = a0 + shares[i].x * (a1 - a0);
        let pb = b0 + shares[i].y * (b1 - b0);
        var n = vec3<f32>(0.0);
        let distance = wayFrom(pb, pa, &n);
        let world = pa - sa.radius * n;
        let point = rotate(conjugate(q), world - x);
        addContact(contactAt(point, world, n, distance - sa.radius - sb.radius));
    }
}

// Two hulls, as the core's PolytopeContacts: their manifold, or their one
// meeting point.
fn hullPair(x: vec3<f32>, q: vec4<f32>, sa: Shape, xb: vec3<f32>, qb: vec4<f32>, sb: Shape) {
    let hull = hullPoly(x, q, sa);
    let other = hullPoly(xb, qb, sb);
    var meet: Meet;
    if (!convexSearch(hull, other, touching.margin, true, &meet)) {
        return;
    }
    touching.searches += select(0u, 1u, meet.capped);
    if (faceContacts(x, q, hull, other, meet) == 0u) {
        polytopeContact(x, q, meet.onA, meet.normal, meet.distance);
    }
}
