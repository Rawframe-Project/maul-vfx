// The sim kernel's polytope searches (spliced into sim.wgsl), as the core's
// src/convex.c in binary32: GJK (Gilbert, Johnson and Keerthi
// 1988), EPA (van den Bergen 2001) and the face manifold, for rigid hulls kept out of spheres and boxes.
// The core's relative tolerances on squared lengths are scaled to
// binary32; its caps and ties hold.

// A polytope as the searches read it: a hull body (its vertices scaled
// and turned to its pose), a box collider (its corners) or a point; its
// vertices and faces' planes are found as read, as the core's
// mvfxHullPolytope and mvfxBoxPolytope make them.
struct Poly {
    kind: u32,
    x: vec3<f32>,
    q: vec4<f32>,
    scale: vec3<f32>,
    // A box's low corner in its frame (-scale for a whole box), scale its
    // high one.
    low: vec3<f32>,
    count: u32,
    faces: u32,
}

const POLY_HULL: u32 = 0u;
const POLY_BOX: u32 = 1u;
const POLY_POINT: u32 = 2u;

// The most steps a search takes (MVFX_CONVEX_STEPS), and EPA's most points
// and faces.
const CONVEX_STEPS: u32 = 64u;
const EPA_POINTS: u32 = 68u;
const EPA_FACES: u32 = 136u;
// A bit for each face, and half a word for each edge a horizon may have.
const EPA_SEEN: u32 = 5u;
const EPA_EDGE_WORDS: u32 = 204u;

// The most points a face's polygon holds while clipped
// (MVFX_MAX_MANIFOLD_POINTS).
const MANIFOLD_POINTS: u32 = 128u;

// A box's face f's first corner in its loop, and the loop's corner j
// (bit k of a corner set for +k), each face counterclockwise seen from
// outside: +X, -X, +Y, -Y, +Z, -Z.
fn boxLoop(j: u32) -> u32 {
    var corners = array<u32, 24>(1u, 3u, 7u, 5u, 0u, 4u, 6u, 2u, 2u, 6u, 7u, 3u, 0u, 1u, 5u, 4u,
                                 4u, 5u, 7u, 6u, 0u, 2u, 3u, 1u);
    return corners[j];
}

fn polyFaceStart(p: Poly, f: u32) -> u32 {
    return select(4u * f, hullFaceStart(f), p.kind == POLY_HULL);
}

fn polyLoop(p: Poly, j: u32) -> u32 {
    return select(boxLoop(j), hullLoop(j), p.kind == POLY_HULL);
}

// A hull's face f's plane at a size of 1, after its starts and loop.
fn hullPlane(f: u32) -> vec4<f32> {
    let at = bitcast<u32>(params.rigidSizeRange.w) + hullFaceCount() + 1u +
             hullFaceStart(hullFaceCount()) + 4u * f;
    return vec4<f32>(tableAt(at), tableAt(at + 1u), tableAt(at + 2u), tableAt(at + 3u));
}

fn polyVertex(p: Poly, i: u32) -> vec3<f32> {
    if (p.kind == POLY_POINT) {
        return p.x;
    }
    if (p.kind == POLY_HULL) {
        return rotate(p.q, hullVertex(i, p.scale)) + p.x;
    }
    let bits = (vec3<u32>(i) >> vec3<u32>(0u, 1u, 2u)) & vec3<u32>(1u);
    return rotate(p.q, select(p.low, p.scale, bits != vec3<u32>(0u))) + p.x;
}

// A face's outward unit normal and offset (n . x = d on it): a box's axis
// turned, a hull's normal scaled by the inverse of the scale, made unit,
// then turned.
fn polyPlane(p: Poly, f: u32) -> vec4<f32> {
    if (p.kind == POLY_BOX) {
        var axis = vec3<f32>(0.0);
        axis[f / 2u] = select(-1.0, 1.0, f % 2u == 0u);
        let n = rotate(p.q, axis);
        let off = select(-p.low[f / 2u], p.scale[f / 2u], f % 2u == 0u);
        return vec4<f32>(n, dot3(n, p.x) + off);
    }
    // Over its largest part first: a scale of 0 makes a part near 1e30,
    // whose square f32 cannot hold.
    var n = hullPlane(f).xyz / max(p.scale, vec3<f32>(1e-30));
    let largest = max(abs(n.x), max(abs(n.y), abs(n.z)));
    if (largest > 0.0 && isFinite(largest)) {
        n = n / largest;
        n = n * (1.0 / sqrt(dot3(n, n)));
    }
    n = rotate(p.q, n);
    return vec4<f32>(n, dot3(n, polyVertex(p, polyLoop(p, polyFaceStart(p, f)))));
}

// The polytope's vertex furthest along d, the lowest on a tie.
fn furthest(p: Poly, d: vec3<f32>) -> u32 {
    var best = 0u;
    var most = dot3(polyVertex(p, 0u), d);
    for (var i = 1u; i < p.count; i++) {
        let along = dot3(polyVertex(p, i), d);
        if (along > most) {
            most = along;
            best = i;
        }
    }
    return best;
}

// A vertex of the polytopes' difference, a less b, with a's vertex and
// b's.
struct Point {
    w: vec3<f32>,
    a: u32,
    b: u32,
}

fn support(a: Poly, b: Poly, d: vec3<f32>) -> Point {
    let i = furthest(a, d);
    let j = furthest(b, -d);
    return Point(polyVertex(a, i) - polyVertex(b, j), i, j);
}

// A simplex of the difference, the weights of its point nearest the
// origin, and that point.
struct Simplex {
    p: array<Point, 4>,
    weight: array<f32, 4>,
    count: u32,
    point: vec3<f32>,
}

// The point nearest the origin of a part of a simplex: its corners'
// weights, 0 for one it does not need, and the point.
struct Spot {
    weights: vec3<f32>,
    point: vec3<f32>,
}

// How far along from a to b the point of their segment nearest the origin
// lies, 0 to 1: where the origin falls on their line, held to it.
fn shareAlong(a: vec3<f32>, b: vec3<f32>) -> f32 {
    let way = b - a;
    let square = dot3(way, way);
    return select(0.0, min(max(-dot3(a, way) / square, 0.0), 1.0), square > 0.0);
}

// The point nearest the origin of a triangle. The origin's foot on its
// plane parts it into three triangles, one on each edge; their signed areas
// weigh the corners across from those edges. All above 0, the foot is
// inside and is the point. Else the point is on an edge the foot is not
// within, the nearest of theirs; on any of the three where the triangle has
// no area. The areas are taken about the foot: about the origin, 10 or more
// reaches out, they miss by thousandths of a reach in binary32 on a sliver
// (a box's corners with a hull's) and stop GJK short, apart.
fn triangleSpot(a: vec3<f32>, b: vec3<f32>, c: vec3<f32>) -> Spot {
    let n = cross3(b - a, c - a);
    let square = dot3(n, n);
    let foot = select(vec3<f32>(0.0), (dot3(a, n) / square) * n, square > 0.0);
    let areas = vec3<f32>(dot3(n, cross3(b - foot, c - foot)), dot3(n, cross3(c - foot, a - foot)),
                          dot3(n, cross3(a - foot, b - foot)));
    if (areas.x > 0.0 && areas.y > 0.0 && areas.z > 0.0) {
        return Spot(areas / (areas.x + areas.y + areas.z), foot);
    }
    var best = Spot(vec3<f32>(1.0, 0.0, 0.0), a);
    var nearest = -1.0;
    for (var e = 0u; e < 3u; e++) {
        // The edge across from corner e.
        if (areas[e] > 0.0) {
            continue;
        }
        let start = select(select(a, c, e == 1u), b, e == 0u);
        let end = select(select(b, a, e == 1u), c, e == 0u);
        let t = shareAlong(start, end);
        let point = start + t * (end - start);
        let away = dot3(point, point);
        if (nearest < 0.0 || away < nearest) {
            nearest = away;
            best.point = point;
            best.weights = select(select(vec3<f32>(1.0 - t, t, 0.0), vec3<f32>(t, 0.0, 1.0 - t),
                                         e == 1u),
                                  vec3<f32>(0.0, 1.0 - t, t), e == 0u);
        }
    }
    return best;
}

// Cuts the simplex to those of corners x, y and z, in rising order, that
// weigh in a spot.
fn keepSpot(s: ptr<function, Simplex>, corners: vec3<u32>, spot: Spot) {
    var kept = 0u;
    for (var m = 0u; m < 3u; m++) {
        if (spot.weights[m] > 0.0) {
            (*s).p[kept] = (*s).p[corners[m]];
            (*s).weight[kept] = spot.weights[m];
            kept += 1u;
        }
    }
    (*s).count = kept;
    (*s).point = spot.point;
}

// The tetrahedron cut to its point nearest the origin: the nearest of those
// of the faces that part the origin from the corner they leave out, or have
// either on their plane; false when none does, the origin inside.
fn tetrahedron(s: ptr<function, Simplex>) -> bool {
    var best: Spot;
    var face = vec3<u32>(0u);
    var nearest = -1.0;
    for (var left = 0u; left < 4u; left++) {
        let at = vec3<u32>(select(0u, 1u, left == 0u), select(1u, 2u, left < 2u),
                           select(2u, 3u, left < 3u));
        let a = (*s).p[at.x].w;
        let b = (*s).p[at.y].w;
        let c = (*s).p[at.z].w;
        let way = (*s).p[left].w - a;
        let n = cross3(b - a, c - a);
        // The heights over the face of the corner left out and the origin.
        // The corner's within rounding of 0 has no side.
        let height = dot3(n, way);
        let flat = height * height <= 1e-12 * dot3(n, n) * dot3(way, way);
        if (!flat && height * -dot3(n, a) > 0.0) {
            continue;
        }
        let spot = triangleSpot(a, b, c);
        let away = dot3(spot.point, spot.point);
        if (nearest < 0.0 || away < nearest) {
            nearest = away;
            best = spot;
            face = at;
        }
    }
    if (nearest < 0.0) {
        return false;
    }
    keepSpot(s, face, best);
    return true;
}

// The simplex's nearest point to the origin, the simplex cut to the points
// that weigh in it; false when it holds the origin.
fn nearestOf(s: ptr<function, Simplex>, v: ptr<function, vec3<f32>>) -> bool {
    var apart = true;
    let a = (*s).p[0].w;
    let b = (*s).p[1].w;
    if ((*s).count == 2u) {
        let t = shareAlong(a, b);
        keepSpot(s, vec3<u32>(0u, 1u, 1u), Spot(vec3<f32>(1.0 - t, t, 0.0), a + t * (b - a)));
    } else if ((*s).count == 3u) {
        keepSpot(s, vec3<u32>(0u, 1u, 2u), triangleSpot(a, b, (*s).p[2].w));
    } else if ((*s).count == 4u) {
        apart = tetrahedron(s);
    }
    *v = (*s).point;
    return apart;
}

// GJK: the simplex nearest the origin of a's and b's difference and its
// nearest point v; false when they overlap. At most CONVEX_STEPS steps;
// capped when it stopped there. Its first round takes the first support
// (from the first vertices' difference), each later one a step.
fn gjk(a: Poly, b: Poly, s: ptr<function, Simplex>, v: ptr<function, vec3<f32>>,
       capped: ptr<function, bool>) -> bool {
    *capped = false;
    var way = polyVertex(a, 0u) - polyVertex(b, 0u);
    var reach = 0.0;
    for (var round = 0u; round <= CONVEX_STEPS; round++) {
        let vv = dot3(*v, *v);
        if (round > 0u) {
            if (vv <= 1e-12 * reach) {
                return false;
            }
            way = -*v;
        }
        let p = support(a, b, way);
        if (round == 0u) {
            (*s).p[0] = p;
            (*s).weight[0] = 1.0;
            (*s).count = 1u;
            (*s).point = p.w;
            *v = p.w;
            reach = dot3(p.w, p.w);
            continue;
        }
        reach = max(reach, dot3(p.w, p.w));
        if (vv - dot3(*v, p.w) <= 1e-6 * vv) {
            return true;
        }
        for (var i = 0u; i < (*s).count; i++) {
            let d = p.w - (*s).p[i].w;
            if (dot3(d, d) <= 1e-12 * reach) {
                return true;
            }
        }
        let before = *s;
        let last = *v;
        (*s).p[(*s).count] = p;
        (*s).count += 1u;
        if (!nearestOf(s, v)) {
            return false;
        }
        // No nearer than before: as near as rounding allows. Further, the
        // simplex before stands (a triangle of no area may keep a far
        // corner), as the core's Gjk.
        if (dot3(*v, *v) > vv) {
            *s = before;
            *v = last;
        }
        if (!(dot3(*v, *v) < vv)) {
            return true;
        }
    }
    *capped = true;
    return true;
}

// The witnesses of a simplex's weighted point: a's and b's.
fn witnesses(a: Poly, b: Poly, s: ptr<function, Simplex>, onA: ptr<function, vec3<f32>>,
             onB: ptr<function, vec3<f32>>) {
    *onA = vec3<f32>(0.0);
    *onB = vec3<f32>(0.0);
    for (var i = 0u; i < (*s).count; i++) {
        *onA += (*s).weight[i] * polyVertex(a, (*s).p[i].a);
        *onB += (*s).weight[i] * polyVertex(b, (*s).p[i].b);
    }
}

// How far w is from the simplex's span: its point, line or plane.
fn offSpan(s: ptr<function, Simplex>, w: vec3<f32>) -> f32 {
    let d = w - (*s).p[0].w;
    if ((*s).count == 1u) {
        return sqrt(dot3(d, d));
    }
    let ab = (*s).p[1].w - (*s).p[0].w;
    if ((*s).count == 2u) {
        let n = cross3(ab, d);
        let length = dot3(ab, ab);
        return select(0.0, sqrt(dot3(n, n) / length), length > 0.0);
    }
    let n = cross3(ab, (*s).p[2].w - (*s).p[0].w);
    let area = sqrt(dot3(n, n));
    return select(0.0, abs(dot3(d, n)) / area, area > 0.0);
}

// Grows a simplex holding the origin to a tetrahedron by points of the
// difference along the axes and across what it has, each new when off its
// span by a millionth of the difference's reach; false when the
// difference is flat.
fn blow(a: Poly, b: Poly, s: ptr<function, Simplex>) -> bool {
    for (var round = 0u; round < 3u && (*s).count < 4u; round++) {
        var across = vec3<f32>(0.0);
        var ways = 6u;
        if ((*s).count == 3u) {
            across = cross3((*s).p[1].w - (*s).p[0].w, (*s).p[2].w - (*s).p[0].w);
            ways = 2u;
        }
        var grown = false;
        for (var w = 0u; w < ways && !grown; w++) {
            var way = vec3<f32>(0.0);
            way[w / 2u] = select(-1.0, 1.0, w % 2u == 0u);
            if (ways == 2u) {
                way = select(-across, across, w == 0u);
            }
            let p = support(a, b, way);
            var reach = sqrt(dot3(p.w, p.w));
            for (var i = 0u; i < (*s).count; i++) {
                reach = max(reach, sqrt(dot3((*s).p[i].w, (*s).p[i].w)));
            }
            if (offSpan(s, p.w) > 1e-6 * reach) {
                (*s).p[(*s).count] = p;
                (*s).count += 1u;
                grown = true;
            }
        }
        if (!grown) {
            return false;
        }
    }
    return (*s).count == 4u;
}

// How two polytopes meet (the core's mvfxConvexMeet): the unit normal from
// b toward a, their distance along it (below 0 where they overlap), the
// nearest or deepest points of each, whether a search stopped at its cap.
struct Meet {
    normal: vec3<f32>,
    distance: f32,
    onA: vec3<f32>,
    onB: vec3<f32>,
    capped: bool,
}

// EPA: of the difference holding the origin, the face nearest it, grown
// until its distance holds. A point is added whole, as the core's Expand:
// the faces it sees removed and the horizon joined to it; a horizon edge in
// line with it, or folding back onto the face beyond it, takes that face
// too, and the horizon is found again.
//
// All of it is one function, so that the polytope stays its own: HLSL
// copies what a pointer hands over into and out of every call, which took
// Direct3D 12 six times as long, and a variable of the module would be
// cleared for every body, whether it overlaps anything or not.
fn penetration(a: Poly, b: Poly, s: ptr<function, Simplex>) -> Meet {
    var out = Meet(vec3<f32>(0.0, 1.0, 0.0), 0.0, vec3<f32>(0.0), vec3<f32>(0.0), false);
    var onA = vec3<f32>(0.0);
    var onB = vec3<f32>(0.0);
    witnesses(a, b, s, &onA, &onB);
    out.onA = onA;
    out.onB = onB;
    if (!blow(a, b, s)) {
        return out;
    }
    // The polytope: the difference's points (a's and b's vertices packed in
    // a word) and triangles (the points' indices packed in a word, counter
    // clockwise from outside), each with its outward unit normal and its
    // distance from the origin.
    var w: array<vec3<f32>, EPA_POINTS>;
    var vertices: array<u32, EPA_POINTS>;
    var faces: array<u32, EPA_FACES>;
    var normals: array<vec3<f32>, EPA_FACES>;
    var distances: array<f32, EPA_FACES>;
    var pointCount = 4u;
    var faceCount = 0u;
    // The faces a point sees, a bit each, and the horizon's edges, two to a
    // word (a corner pair in 16 bits each).
    var seen: array<u32, EPA_SEEN>;
    var edges: array<u32, EPA_EDGE_WORDS>;
    // The gain's floor: a millionth of the difference's reach (the core's
    // 1e-12 is absolute; binary32 rounds a gain by about 1e-7 of the
    // reach, so a shallow overlap's would never come under it).
    var reach = 0.0;
    for (var i = 0u; i < 4u; i++) {
        w[i] = (*s).p[i].w;
        vertices[i] = (*s).p[i].a | ((*s).p[i].b << 8u);
        reach = max(reach, sqrt(dot3(w[i], w[i])));
    }
    // It starts as the tetrahedron, its faces turned outward.
    let turn = dot3(cross3(w[1] - w[0], w[2] - w[0]), w[3] - w[0]) > 0.0;
    let second = select(1u, 2u, turn);
    let third = select(2u, 1u, turn);
    var tetrahedron = array<u32, 4>((second << 8u) | (third << 16u), (3u << 8u) | (second << 16u),
                                    second | (3u << 8u) | (third << 16u), third | (3u << 8u));
    var adding = 4u;
    var steps = 0u;
    var f = 0u;
    loop {
        // The triangles to add: the tetrahedron's, or the horizon's edges
        // each with the last point.
        for (var k = 0u; k < adding; k++) {
            var corners = tetrahedron[k & 3u];
            if (steps > 0u) {
                corners = ((edges[k / 2u] >> (16u * (k % 2u))) & 0xFFFFu) |
                          ((pointCount - 1u) << 16u);
            }
            let base = w[corners & 0xFFu];
            let n = cross3(w[(corners >> 8u) & 0xFFu] - base, w[corners >> 16u] - base);
            let length = sqrt(dot3(n, n));
            if (faceCount < EPA_FACES && length > 0.0) {
                faces[faceCount] = corners;
                normals[faceCount] = n / length;
                distances[faceCount] = dot3(normals[faceCount], base);
                faceCount += 1u;
            } else if (steps == 0u) {
                return out;
            }
        }
        // The face nearest the origin.
        f = 0u;
        for (var i = 1u; i < faceCount; i++) {
            f = select(f, i, distances[i] < distances[f]);
        }
        if (steps >= CONVEX_STEPS) {
            break;
        }
        let p = support(a, b, normals[f]);
        let gain = dot3(normals[f], p.w) - distances[f];
        if (gain <= 1e-6 * max(distances[f], reach) || pointCount >= EPA_POINTS) {
            break;
        }
        for (var i = 0u; i < EPA_SEEN; i++) {
            seen[i] = 0u;
        }
        for (var i = 0u; i < faceCount; i++) {
            if (dot3(normals[i], p.w) - distances[i] > 1e-6 * (abs(distances[i]) + 1e-30)) {
                seen[i / 32u] |= 1u << (i % 32u);
            }
        }
        var edgeCount = 0u;
        var whole = false;
        var open = false;
        while (!whole && !open) {
            // The horizon: each edge of a seen face whose twin is on no seen
            // face, in the faces' order (a twin removed by the last edge).
            edgeCount = 0u;
            for (var i = 0u; i < faceCount; i++) {
                if (((seen[i / 32u] >> (i % 32u)) & 1u) == 0u) {
                    continue;
                }
                for (var k = 0u; k < 3u; k++) {
                    let start = (faces[i] >> (8u * k)) & 0xFFu;
                    let end = (faces[i] >> (8u * ((k + 1u) % 3u))) & 0xFFu;
                    var at = edgeCount;
                    var edge = start | (end << 8u);
                    for (var j = 0u; j < edgeCount && at == edgeCount; j++) {
                        if (((edges[j / 2u] >> (16u * (j % 2u))) & 0xFFFFu) ==
                            (end | (start << 8u))) {
                            // An edge seen from both sides is inside the hole.
                            at = j;
                        }
                    }
                    if (at < edgeCount) {
                        edgeCount -= 1u;
                        edge = (edges[edgeCount / 2u] >> (16u * (edgeCount % 2u))) & 0xFFFFu;
                    } else {
                        edgeCount += 1u;
                    }
                    let shift = 16u * (at % 2u);
                    edges[at / 2u] = (edges[at / 2u] & ~(0xFFFFu << shift)) | (edge << shift);
                }
            }
            // Whether every edge joins the point by a face that keeps the
            // polytope convex: one with area, not folded back onto the
            // unseen face beyond the edge.
            whole = true;
            for (var j = 0u; j < edgeCount && whole && !open; j++) {
                let edge = (edges[j / 2u] >> (16u * (j % 2u))) & 0xFFFFu;
                let start = edge & 0xFFu;
                let end = edge >> 8u;
                // The unseen face holding end start. The polytope is closed,
                // so there is one; faceCount stands for none.
                var g = faceCount;
                for (var i = 0u; i < faceCount && g == faceCount; i++) {
                    let hidden = ((seen[i / 32u] >> (i % 32u)) & 1u) == 0u;
                    let c = faces[i];
                    let twin = end | (start << 8u);
                    if (hidden && ((c & 0xFFFFu) == twin || (c >> 8u) == twin ||
                                   ((c >> 16u) | ((c & 0xFFu) << 8u)) == twin)) {
                        g = i;
                    }
                }
                if (g == faceCount) {
                    open = true;
                    continue;
                }
                let n = cross3(w[end] - w[start], p.w - w[start]);
                let off = dot3(normals[g], p.w) - distances[g];
                let onPlane = off >= -1e-6 * (abs(distances[g]) + sqrt(dot3(p.w, p.w)));
                if (!(dot3(n, n) > 0.0) || (onPlane && dot3(n, normals[g]) < 0.0)) {
                    seen[g / 32u] |= 1u << (g % 32u);
                    whole = false;
                }
            }
        }
        var kept = 0u;
        for (var i = 0u; i < faceCount; i++) {
            kept += 1u - ((seen[i / 32u] >> (i % 32u)) & 1u);
        }
        // No room, or no face would be left: the polytope as it was.
        if (open || kept + edgeCount == 0u || kept + edgeCount > EPA_FACES) {
            break;
        }
        w[pointCount] = p.w;
        vertices[pointCount] = p.a | (p.b << 8u);
        pointCount += 1u;
        kept = 0u;
        for (var i = 0u; i < faceCount; i++) {
            if (((seen[i / 32u] >> (i % 32u)) & 1u) == 0u) {
                faces[kept] = faces[i];
                normals[kept] = normals[i];
                distances[kept] = distances[i];
                kept += 1u;
            }
        }
        faceCount = kept;
        adding = edgeCount;
        steps += 1u;
    }
    out.capped = steps >= CONVEX_STEPS;
    // The face's point nearest the origin, by its triangle's weights.
    var face: Simplex;
    face.count = 3u;
    for (var i = 0u; i < 3u; i++) {
        let corner = (faces[f] >> (8u * i)) & 0xFFu;
        face.p[i] = Point(w[corner], vertices[corner] & 0xFFu, vertices[corner] >> 8u);
    }
    var v = vec3<f32>(0.0);
    _ = nearestOf(&face, &v);
    witnesses(a, b, &face, &onA, &onB);
    out.onA = onA;
    out.onB = onB;
    out.normal = -normals[f];
    out.distance = -distances[f];
    return out;
}

// How a meets b, as the core's mvfxConvexMeets (deep, b a box: false where
// they part by the margin or more, unless the search stopped at its cap;
// overlapping, EPA's depth) or mvfxPolytopeNearest (b a point: a's point
// nearest it as onA at the distance, the point itself at 0 within a).
fn convexSearch(a: Poly, b: Poly, margin: f32, deep: bool, out: ptr<function, Meet>) -> bool {
    var s: Simplex;
    var v = vec3<f32>(0.0);
    var capped = false;
    if (!gjk(a, b, &s, &v, &capped)) {
        if (deep) {
            *out = penetration(a, b, &s);
        } else {
            *out = Meet(vec3<f32>(0.0, 1.0, 0.0), 0.0, b.x, b.x, false);
        }
        return true;
    }
    let distance = sqrt(dot3(v, v));
    if (deep && !(distance < margin) && !capped) {
        return false;
    }
    var onA = vec3<f32>(0.0);
    var onB = vec3<f32>(0.0);
    witnesses(a, b, &s, &onA, &onB);
    let normal = select(vec3<f32>(0.0, 1.0, 0.0), v / distance, distance > 0.0);
    *out = Meet(normal, distance, onA, onB, capped);
    return true;
}

// The face of p whose normal is furthest along d, and how far.
fn faceAlong(p: Poly, d: vec3<f32>, along: ptr<function, f32>) -> u32 {
    var best = 0u;
    *along = dot3(polyPlane(p, 0u).xyz, d);
    for (var f = 1u; f < p.faces; f++) {
        let a = dot3(polyPlane(p, f).xyz, d);
        if (a > *along) {
            *along = a;
            best = f;
        }
    }
    return best;
}

// Clips a polygon to dot3(x, l) <= limit, keeping points on the plane and
// adding no crossing beside them.
fn clipPolygon(polygon: ptr<function, array<vec3<f32>, MANIFOLD_POINTS>>, count: u32,
               l: vec3<f32>, limit: f32, on: f32) -> u32 {
    var out = array<vec3<f32>, MANIFOLD_POINTS>();
    var kept = 0u;
    for (var i = 0u; i < count; i++) {
        let a = (*polygon)[i];
        let b = (*polygon)[(i + 1u) % count];
        let da = dot3(a, l) - limit;
        let db = dot3(b, l) - limit;
        if (da <= on && kept < MANIFOLD_POINTS) {
            out[kept] = a;
            kept += 1u;
        }
        if (((da < -on && db > on) || (da > on && db < -on)) && kept < MANIFOLD_POINTS) {
            let f = da / (da - db);
            out[kept] = a + f * (b - a);
            kept += 1u;
        }
    }
    *polygon = out;
    return kept;
}

// Clips the incident face of other by the side planes of reference's
// face through its edges; the points left, counted.
fn clipFace(reference: Poly, face: u32, other: Poly, incident: u32,
            polygon: ptr<function, array<vec3<f32>, MANIFOLD_POINTS>>) -> u32 {
    var count = 0u;
    for (var j = polyFaceStart(other, incident); j < polyFaceStart(other, incident + 1u); j++) {
        (*polygon)[count] = polyVertex(other, polyLoop(other, j));
        count += 1u;
    }
    let n = polyPlane(reference, face).xyz;
    let first = polyFaceStart(reference, face);
    let corners = polyFaceStart(reference, face + 1u) - first;
    for (var j = 0u; j < corners && count > 0u; j++) {
        let p = polyVertex(reference, polyLoop(reference, first + j));
        let q = polyVertex(reference, polyLoop(reference, first + (j + 1u) % corners));
        let edge = q - p;
        var side = vec3<f32>(edge.y * n.z - edge.z * n.y, edge.z * n.x - edge.x * n.z,
                             edge.x * n.y - edge.y * n.x);
        let length = sqrt(dot3(side, side));
        if (!(length > 0.0)) {
            continue;
        }
        side /= length;
        count = clipPolygon(polygon, count, side, dot3(side, p), 1e-4 * sqrt(dot3(edge, edge)));
    }
    return count;
}

// Adds a body's contact at its point onA (in the world) of a polytope
// search, along n at depth.
fn polytopeContact(x: vec3<f32>, q: vec4<f32>, onA: vec3<f32>, n: vec3<f32>, depth: f32) {
    addContact(contactAt(rotate(conjugate(q), onA - x), onA, n, depth));
}

// Adds the contact points of the face of one of a (the body's) and b most
// along the meet's normal clipped by the other's face most against it,
// nearer than the margin, as the core's FaceContacts and
// mvfxConvexManifold; how many. None where no face is within 45 degrees
// of the normal (edges crossing).
fn faceContacts(x: vec3<f32>, q: vec4<f32>, a: Poly, b: Poly, meet: Meet) -> u32 {
    var alongB = 0.0;
    var alongA = 0.0;
    let faceB = faceAlong(b, meet.normal, &alongB);
    let faceA = faceAlong(a, -meet.normal, &alongA);
    if (!(max(alongA, alongB) >= 0.7)) {
        return 0u;
    }
    // A face of b by a clear margin, as boxes' faces.
    let onB = alongB >= 0.98 * alongA;
    var reference = a;
    var other = b;
    if (onB) {
        reference = b;
        other = a;
    }
    let face = select(faceA, faceB, onB);
    let plane = polyPlane(reference, face);
    var along = 0.0;
    let incident = faceAlong(other, -plane.xyz, &along);
    var polygon = array<vec3<f32>, MANIFOLD_POINTS>();
    let clipped = clipFace(reference, face, other, incident, &polygon);
    let normal = select(-plane.xyz, plane.xyz, onB);
    var count = 0u;
    for (var i = 0u; i < clipped; i++) {
        let s = dot3(plane.xyz, polygon[i]) - plane.w;
        if (!(s < touching.margin)) {
            continue;
        }
        count += 1u;
        let under = polygon[i] - s * plane.xyz;
        polytopeContact(x, q, select(under, polygon[i], onB), normal, s);
    }
    return count;
}

// A hull body's polytope at its pose.
fn hullPoly(x: vec3<f32>, q: vec4<f32>, s: Shape) -> Poly {
    return Poly(POLY_HULL, x, q, s.half, vec3<f32>(0.0), s.count, hullFaceCount());
}

// A box collider's face f's offset (n . x = d on it, +X, -X, +Y, -Y, +Z
// and -Z of its frame), which the plan writes in binary64 before rounding
// into the words a grid collider's grid takes.
fn boxFace(c: Collider, f: u32) -> f32 {
    if (f < 4u) {
        return bitcast<f32>(c.grid[f]);
    }
    return bitcast<f32>(c.gridModes[f - 4u]);
}

// A box collider as a hull body of reach r at x meets it, as the core's
// HullBoxContacts: clipped to the body's neighbourhood as mvfxClipBox
// clips it, in the particles' space where they do not turn the box; in
// the box's frame where they do (mvfxClipTurnedBox), about the body, its
// faces' offsets less the body's place along each axis, so that only
// lengths near the body are rounded. A turned box the clip leaves whole,
// or one the body is deep in, stays about its own center. False where
// the clip is empty.
fn boxPoly(x: vec3<f32>, r: f32, c: Collider, out: ptr<function, Poly>) -> bool {
    let h = c.halfExtents.xyz;
    let reach = 2.0 * bitcast<f32>(bitcast<u32>(8.0 * r) & 0x7f800000u);
    if (any(c.rotation.xyz != vec3<f32>(0.0))) {
        var low = vec3<f32>(0.0);
        var high = vec3<f32>(0.0);
        for (var k = 0u; k < 3u; k++) {
            var axis = vec3<f32>(0.0);
            axis[k] = 1.0;
            let along = dot3(rotate(c.rotation, axis), x);
            high[k] = boxFace(c, 2u * k) - along;
            low[k] = -boxFace(c, 2u * k + 1u) - along;
        }
        let deep = all(-low > vec3<f32>(2.0 * r)) && all(high > vec3<f32>(2.0 * r));
        let whole = all(low >= vec3<f32>(-reach)) && all(high <= vec3<f32>(reach));
        if (deep || whole) {
            *out = Poly(POLY_BOX, c.center.xyz, c.rotation, h, -h, 8u, 6u);
            return true;
        }
        low = max(low, vec3<f32>(-reach));
        high = min(high, vec3<f32>(reach));
        if (any(low > high)) {
            return false;
        }
        *out = Poly(POLY_BOX, x, c.rotation, high, low, 8u, 6u);
        return true;
    }
    var low = c.center.xyz + -h;
    var high = c.center.xyz + h;
    let deep = all(x - low > vec3<f32>(2.0 * r)) && all(high - x > vec3<f32>(2.0 * r));
    if (!deep) {
        low = max(low, x - reach);
        high = min(high, x + reach);
        if (any(low > high)) {
            return false;
        }
    }
    *out = Poly(POLY_BOX, vec3<f32>(0.0), vec4<f32>(0.0, 0.0, 0.0, 1.0), high, low, 8u, 6u);
    return true;
}

// A hull body's reach at its scale, as the core's mvfxBodyReach.
fn hullReach(s: Shape) -> f32 {
    var reach = 0.0;
    for (var v = 0u; v < s.count; v++) {
        let p = hullVertex(v, s.half);
        reach = max(reach, dot3(p, p));
    }
    return sqrt(reach);
}

// A sphere collider's square distance of the origin from its center less
// its radius's square, which the plan writes in binary64 before rounding
// into the word a grid collider's grid starts with.
fn sphereSquare(c: Collider) -> f32 {
    return bitcast<f32>(c.grid.x);
}

// The signed distance of point v from a sphere collider (below 0 inside),
// and the way out into n: |v - center|^2 less the radius's square, from
// the plan's square at the origin less twice v . center plus v . v, over
// |v - center| plus the radius, as the core's SphereGap in binary64. Each
// term rounds to a share of v's own length, not the radius's.
fn sphereGap(v: vec3<f32>, c: Collider, n: ptr<function, vec3<f32>>) -> f32 {
    let center = c.center.xyz;
    let square = (sphereSquare(c) - 2.0 * dot3(v, center)) + dot3(v, v);
    let w = v - center;
    let length = sqrt(dot3(w, w));
    *n = select(vec3<f32>(0.0, 1.0, 0.0), w / length, length > 0.0);
    return square / (length + c.center.w);
}

// The radius, in a hull's reaches, from which a sphere meets the hull by
// its vertices rather than its point nearest the center (the core's
// MVFX_NEAREST_RADIUS).
const NEAREST_RADIUS: f32 = 1000.0;

// A hull kept out of a sphere from NEAREST_RADIUS reaches on: each vertex
// within the margin at its signed distance, as on a plane.
fn vertexContacts(x: vec3<f32>, q: vec4<f32>, hull: Poly, c: Collider) {
    for (var v = 0u; v < hull.count; v++) {
        let p = polyVertex(hull, v);
        var n = vec3<f32>(0.0);
        let gap = sphereGap(p, c, &n);
        if (gap < touching.margin) {
            polytopeContact(x, q, p, n, gap);
        }
    }
}

// A hull that holds a sphere's center, pushed out through its face the
// center is nearest, against its normal.
fn centerContact(x: vec3<f32>, q: vec4<f32>, hull: Poly, c: Collider) {
    let center = c.center.xyz;
    var face = 0u;
    var above = 0.0;
    for (var f = 0u; f < hull.faces; f++) {
        let plane = polyPlane(hull, f);
        let off = dot3(plane.xyz, center) - plane.w;
        face = select(face, f, f == 0u || off > above);
        above = select(max(above, off), off, f == 0u);
    }
    let plane = polyPlane(hull, face);
    polytopeContact(x, q, center - above * plane.xyz, -plane.xyz, above - c.center.w);
}

// A hull kept out of a box, as two polytopes (the core's
// mvfxHullBoxContacts): their manifold, or their one meeting point. Out of
// a sphere, as the core's mvfxHullSphereContacts: below NEAREST_RADIUS
// reaches, at its point nearest the center, or for a center inside it at its
// face nearest the center; from there on by its vertices. Each gap to a
// sphere is taken from the plan's square at the origin, so a sphere far
// larger than the body keeps its gap near the body. One search for both, so
// that a driver compiles it once.
fn hullPolyContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider) {
    let hull = hullPoly(x, q, s);
    let reach = hullReach(s);
    let boxed = c.modes.x == COLLIDER_BOX;
    if (!boxed && !(c.center.w < NEAREST_RADIUS * reach)) {
        vertexContacts(x, q, hull, c);
        return;
    }
    var other = Poly(POLY_POINT, c.center.xyz, vec4<f32>(0.0, 0.0, 0.0, 1.0), vec3<f32>(0.0),
                     vec3<f32>(0.0), 1u, 0u);
    if (boxed && !boxPoly(x, reach, c, &other)) {
        return;
    }
    var meet: Meet;
    if (!convexSearch(hull, other, touching.margin, boxed, &meet)) {
        return;
    }
    if (boxed) {
        touching.searches += select(0u, 1u, meet.capped);
        if (faceContacts(x, q, hull, other, meet) == 0u) {
            polytopeContact(x, q, meet.onA, meet.normal, meet.distance);
        }
    } else if (meet.distance > 0.0) {
        var n = vec3<f32>(0.0);
        let gap = sphereGap(meet.onA, c, &n);
        polytopeContact(x, q, meet.onA, n, gap);
    } else {
        centerContact(x, q, hull, c);
    }
}
