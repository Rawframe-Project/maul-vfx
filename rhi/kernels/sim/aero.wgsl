// The sim kernel's sheets in the air (spliced into sim.wgsl): each
// triangle's normal (pressure) and tangent (skin) drag on its mean
// velocity less the air's, as the core's src/aero.c.

// A triangle of a sheet: its middle, its mean velocity, its unit normal and
// its area twice over (scaled: times 2^128, as the core's Triangle).
struct Triangle {
    middle: vec3<f32>,
    velocity: vec3<f32>,
    normal: vec3<f32>,
    twice: f32,
    scaled: bool,
}

// The triangle of points a, b and c; false for one of no area.
fn triangleOf(a: u32, b: u32, c: u32, out: ptr<function, Triangle>) -> bool {
    let xa = pointPlace(a);
    let xb = pointPlace(b);
    let xc = pointPlace(c);
    let va = readVector(0u, a, params.words.velocity);
    let vb = readVector(0u, b, params.words.velocity);
    let vc = readVector(0u, c, params.words.velocity);
    var e1 = vec3<f32>(0.0);
    var e2 = vec3<f32>(0.0);
    for (var k = 0u; k < 3u; k++) {
        e1[k] = xb[k] - xa[k];
        e2[k] = xc[k] - xa[k];
        (*out).middle[k] = quotient(xa[k] + xb[k] + xc[k], 3.0);
        (*out).velocity[k] = quotient(va[k] + vb[k] + vc[k], 3.0);
    }
    let crossed = crossEdges(e1, e2);
    (*out).scaled = crossed.w != 0.0;
    (*out).twice = lengthOf(crossed.xyz);
    if (!((*out).twice > 0.0)) {
        return false;
    }
    for (var k = 0u; k < 3u; k++) {
        (*out).normal[k] = quotient(crossed[k], (*out).twice);
    }
    return true;
}

// The velocity change the air at its velocity gives each point of a
// triangle over a substep of h seconds, as the core's Triangle: its normal
// (pressure) and tangent (skin) drag on its mean velocity less the air's.
fn triangleChange(t: Triangle, air: vec3<f32>, h: f32) -> vec3<f32> {
    var v = t.velocity;
    var along = 0.0;
    for (var k = 0u; k < 3u; k++) {
        v[k] -= air[k];
        along += v[k] * t.normal[k];
    }
    var tangent = vec3<f32>(0.0);
    for (var k = 0u; k < 3u; k++) {
        tangent[k] = v[k] - along * t.normal[k];
    }
    let half = 0.5 * t.twice;
    let normalShare = airShare(params.unitAero.x, half, t.scaled, abs(along), h);
    let tangentShare = airShare(params.unitAero.y, half, t.scaled, lengthOf(tangent), h);
    var d = vec3<f32>(0.0);
    for (var k = 0u; k < 3u; k++) {
        d[k] = -normalShare * along * t.normal[k] - tangentShare * tangent[k];
    }
    return d;
}

// Triangle i of the six about point q of the unit from its first point, in
// the order the core's BlowSheet sums them: those of the whole quads it is a
// corner of, in the quads' row-major order (the quad up and left, its second
// triangle; the quad up, both; the quad left, both; its own, its first);
// false for one the sheet does not have.
fn triangleAbout(first: u32, q: u32, i: u32, out: ptr<function, Triangle>) -> bool {
    let w = params.units.y;
    let rows = unitPoints() / w;
    let c = q % w;
    let r = q / w;
    let up = i < 3u;
    let left = i == 0u || i == 3u || i == 4u;
    let second = i % 2u == 0u;
    if (select(c + 1u >= w, c == 0u, left) || select(r + 1u >= rows, r == 0u, up)) {
        return false;
    }
    let p = first + q - select(0u, w, up) - select(0u, 1u, left);
    return isQuadWhole(p, w) && triangleOf(p + select(0u, w, second), p + 1u,
                                           p + w + select(0u, 1u, second), out);
}

// Adds the air's change to the velocities of a sheet from its first point,
// kept in each point's place in the other buffer (free until the move), so
// that every triangle reads the velocities from before.
fn takeAir(first: u32, local: u32) {
    storageBarrier();
    workgroupBarrier();
    for (var q = local; q < unitPoints(); q += CHUNK) {
        let i = first + q;
        let v = readVector(0u, i, params.words.velocity);
        setVector(params.words.velocity, i, v + readVector(1u, i, params.words.place));
    }
    storageBarrier();
    workgroupBarrier();
}
