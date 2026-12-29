// The sim kernel's rigid bodies against what they meet at samples (spliced
// into sim.wgsl): a heightfield, a distance grid and the depth image, as the
// core's SampleContacts (src/rigid_contact.c).

// A capsule's spans between its core's samples, at most its radius long
// (at most eight); none for a sphere.
fn coreSpans(s: Shape) -> u32 {
    if (s.kind != RIGID_CAPSULE || !(s.radius > 0.0)) {
        return 0u;
    }
    // As the core's fminf, a NaN to 8.
    let spans = 2.0 * s.half.y / s.radius;
    return u32(ceil(select(8.0, spans, spans <= 8.0)));
}

// The most corners a shape meets a grid by: a hull's vertices
// (MVFX_MAX_HULL_VERTICES).
const MOST_CORNERS: u32 = 64u;

// A hull's faces (the rigid numbers' size range holds their count and
// their table): face f's first corner in the loop, and the loop's corner
// j, a vertex.
fn hullFaceCount() -> u32 {
    return bitcast<u32>(params.rigidSizeRange.z);
}

fn hullFaceStart(f: u32) -> u32 {
    return grids[bitcast<u32>(params.rigidSizeRange.w) + f];
}

fn hullLoop(j: u32) -> u32 {
    return grids[bitcast<u32>(params.rigidSizeRange.w) + hullFaceCount() + 1u + j];
}

// How many points (in its frame) a shape meets a grid by, as spheres of
// its radius, and how many of them are corners, met plainly: a sphere's
// center; a capsule's core, its points at most its radius apart; a box's
// eight corners, then its faces' six centers; a hull's vertices, then its
// faces' centers.
fn sampleCount(s: Shape, corners: ptr<function, u32>) -> u32 {
    if (s.kind == RIGID_BOX) {
        *corners = 8u;
        return 14u;
    }
    if (s.kind == RIGID_HULL) {
        *corners = s.count;
        return s.count + hullFaceCount();
    }
    *corners = coreSpans(s) + 1u;
    return *corners;
}

// A shape's sample i: a box's corners (bit k of i set for +k), then its
// faces' centers (8 + 2k for +k, 9 + 2k for -k); a hull's vertices, then
// its faces' centers, as the core's HullSample (each corner's share
// summed); a core's points in order.
fn sampleOf(s: Shape, i: u32) -> vec3<f32> {
    if ((s.kind == RIGID_BOX && i < 8u) || (s.kind == RIGID_HULL && i < s.count)) {
        return shapePoint(s, i);
    }
    if (s.kind == RIGID_HULL) {
        let f = i - s.count;
        let first = hullFaceStart(f);
        let corners = hullFaceStart(f + 1u) - first;
        var center = vec3<f32>(0.0);
        for (var j = 0u; j < corners; j++) {
            center += shapePoint(s, hullLoop(first + j)) / f32(corners);
        }
        return center;
    }
    if (s.kind == RIGID_BOX) {
        let k = (i - 8u) / 2u;
        var out = vec3<f32>(0.0);
        out[k] = select(-s.half[k], s.half[k], (i - 8u) % 2u == 0u);
        return out;
    }
    let spans = coreSpans(s);
    return coreAt(s, select(0.5, f32(i) / f32(spans), spans > 0u));
}

// What samples meet, as the core's Probe: a grid collider's field, or
// the depth image seen from the start pose x0, q0; and by how much a face's
// center or an edge's inner point must lie deeper than its corners
// (DEEPEST_MARGIN of the body's reach, as the core's SampleContacts).
struct Probe {
    c: Collider,
    depth: bool,
    x0: vec3<f32>,
    q0: vec4<f32>,
    clear: f32,
}

// Whether a sample meets the probe's surface, and its contact: of the
// shape's radius, along the normal at its center's distance. The depth
// image is met along the sample's way over the substep, within twice the
// shape's radius (the core's DepthContacts: off the camera's axis the
// image's depth is longer than across the surface), the distance across
// the surface from its point grown by that radius.
fn probeSample(x: vec3<f32>, q: vec4<f32>, s: Shape, probe: Probe, sample: vec3<f32>,
               out: ptr<function, Contact>) -> bool {
    let world = rotate(q, sample) + x;
    var n = vec3<f32>(0.0, 1.0, 0.0);
    var distance = LARGEST;
    if (probe.depth) {
        let radius = 2.0 * s.radius;
        var p: Projected;
        var surface = vec3<f32>(0.0);
        if (firstMeeting(rotate(probe.q0, sample) + probe.x0, world, radius, &p, &surface) < 0.0) {
            return false;
        }
        n = depthNormal(p);
        distance = dot3(world - (surface + radius * n), n) + radius;
    } else {
        distance = fieldDistance(probe.c, world, &n);
        if (!(distance < LARGEST)) {
            return false;
        }
    }
    let inward = -s.radius * n;
    *out = contactAt(sample + rotate(conjugate(q), inward), world + inward, n,
                     distance - s.radius);
    return true;
}

// A box's corners' depths and whether each met the grid.
struct Corners {
    depths: array<f32, MOST_CORNERS>,
    found: array<bool, MOST_CORNERS>,
}

// Whether a box's or a hull's face center i at depth is met: only where
// the surface bulges under it, deeper than each corner of its face found
// by more than clear.
fn centerMet(s: Shape, corners: ptr<function, Corners>, i: u32, depth: f32, clear: f32) -> bool {
    var met = true;
    if (s.kind == RIGID_HULL) {
        let f = i - s.count;
        for (var j = hullFaceStart(f); met && j < hullFaceStart(f + 1u); j++) {
            let c = hullLoop(j);
            met = !(*corners).found[c] || depth < (*corners).depths[c] - clear;
        }
        return met;
    }
    let k = (i - 8u) / 2u;
    let side = select(0u, 1u, (i - 8u) % 2u == 0u);
    for (var c = 0u; met && c < 8u; c++) {
        let onFace = ((c >> k) & 1u) == side;
        met = !onFace || !(*corners).found[c] || depth < (*corners).depths[c] - clear;
    }
    return met;
}

// The slots a box's or a hull's edges stand in, in the core's order
// (EdgesOf): a box's corner i and axis k at 3 i + k; a hull's loop at each of
// its corners, to the next about its face. Other shapes have none.
fn edgeSlots(s: Shape) -> u32 {
    if (s.kind == RIGID_HULL) {
        return hullFaceStart(hullFaceCount());
    }
    return select(0u, 24u, s.kind == RIGID_BOX);
}

// The corners i and j of the edge in slot at; false for a slot of a box
// past no corner, and for a hull's edge from its higher vertex, which stands
// once more from its lower. A hull's face goes from slot to slot.
fn edgeAt(s: Shape, at: u32, face: ptr<function, u32>, i: ptr<function, u32>,
          j: ptr<function, u32>) -> bool {
    if (s.kind == RIGID_HULL) {
        while (at >= hullFaceStart(*face + 1u)) {
            *face += 1u;
        }
        *i = hullLoop(at);
        *j = hullLoop(select(at + 1u, hullFaceStart(*face), at + 1u == hullFaceStart(*face + 1u)));
        return *i < *j;
    }
    *i = at / 3u;
    *j = *i | (1u << (at % 3u));
    return *j != *i;
}

// A heightfield, a distance grid or the depth image, by the probe at the
// samples in order, corners first, as the core's SampleContacts: only the
// corners' depths are kept, for their faces' centers and their edges. Then
// each of a box's or a hull's edges' deepest inner point (a quarter, a half
// and three quarters along) where the surface bulges under it, deeper than
// each of its corners found by the probe's clear. All in one loop, so that a
// driver compiles the probe once.
fn sampleContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, probe: Probe) {
    var corners = Corners();
    var cornerCount = 0u;
    let count = sampleCount(s, &cornerCount);
    let slots = edgeSlots(s);
    var face = 0u;
    for (var n = 0u; n < count + slots; n++) {
        let edge = n >= count;
        var i = n;
        var j = n;
        if (edge && !edgeAt(s, n - count, &face, &i, &j)) {
            continue;
        }
        let a = sampleOf(s, i);
        var along = vec3<f32>(0.0);
        if (edge) {
            along = shapePoint(s, j) - a;
        }
        var deepest = Contact();
        deepest.depth = LARGEST;
        var met = false;
        for (var quarter = 1u; quarter <= select(1u, 3u, edge); quarter++) {
            var contact = Contact();
            let point = select(a, a + 0.25 * f32(quarter) * along, edge);
            if (probeSample(x, q, s, probe, point, &contact) &&
                (!edge || contact.depth < deepest.depth)) {
                deepest = contact;
                met = true;
            }
        }
        if (edge) {
            met = met && (!corners.found[i] || deepest.depth < corners.depths[i] - probe.clear);
            met = met && (!corners.found[j] || deepest.depth < corners.depths[j] - probe.clear);
        } else if (i < cornerCount) {
            corners.found[i] = met;
            corners.depths[i] = deepest.depth;
        } else {
            met = met && centerMet(s, &corners, i, deepest.depth, probe.clear);
        }
        if (met) {
            addContact(deepest);
        }
    }
}
