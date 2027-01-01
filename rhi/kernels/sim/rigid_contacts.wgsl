// The sim kernel's rigid particles' contacts with the world (spliced into
// sim.wgsl), as the core's Meet for a body alone (src/rigid.c,
// src/rigid_body.c, src/rigid_contact.c): each substep, a body's contacts
// at its predicted pose with its emitter's colliders and the instance's
// (planes, spheres and boxes, outside or inside), at most MOST_CONTACTS,
// the shallowest past them dropped and counted; then, touched, its
// prediction as symplectic Euler's, three passes stabilizing its start
// pose, three pressing it out (static friction by patches from the
// second), its velocities from what that moves and turns it by, eight
// passes of restitution with dynamic friction, and its strike. Every step
// of it moves the body alone, so a body is an invocation's, in the core's
// order. Spheres, capsules (a capsule's core between its two end points)
// and boxes (their corners; kept out of a box by sim/rigid_box.wgsl).

const CONTACT_MARGIN: f32 = 0.02;
// The share of a capsule's reach by which its core's deepest point must lie
// deeper than both its ends to be met.
const DEEPEST_MARGIN: f32 = 1e-4;
const MOST_CONTACTS: u32 = 8u;
const POSITION_PASSES: u32 = 3u;
const RESTITUTION_PASSES: u32 = 8u;

// A body's contact: its point in its frame, the surface's point and unit
// normal in the world, its depth along the normal; its normal multipliers
// summed over the position passes, its normal speed at the predicted pose,
// its restitution's impulses summed; on a patch's first contact its static
// friction's multipliers, its dynamic friction's impulses, against its
// turning likewise; the collider it meets (8 an index, a box's face added
// when kept inside it).
struct Contact {
    body: vec3<f32>,
    surface: vec3<f32>,
    normal: vec3<f32>,
    depth: f32,
    lambda: f32,
    speed: f32,
    applied: f32,
    rubbed: f32,
    slowed: f32,
    twisted: f32,
    spun: f32,
    collider: u32,
}

// A body's contacts as gathered: at most MOST_CONTACTS, those past them
// counted; the collider those being added meet; how far apart a point may
// be and still be a contact.
struct Contacts {
    items: array<Contact, 8>,
    count: u32,
    capped: u32,
    collider: u32,
    margin: f32,
    searches: u32,
}

// The contacts of the body in hand, one list for all of an invocation's
// functions: handed over by pointer it would be copied into and out of
// every call in HLSL.
var<private> touching: Contacts;

// Empties the list; its places are written before they are read.
fn clearContacts() {
    touching.count = 0u;
    touching.capped = 0u;
    touching.collider = 0u;
    touching.margin = 0.0;
    touching.searches = 0u;
}

// A body's shape at its size: its kind, its points (a sphere's center,
// a capsule's core's ends, a box's corners, a hull's vertices), its radius
// (none for a box or a hull), a capsule's half core along Y, a box's half
// sizes or a hull's scale along its axes.
struct Shape {
    kind: u32,
    count: u32,
    radius: f32,
    half: vec3<f32>,
}

// A body as its solve holds it (the core's mvfxBody): its pose, velocity
// and angular velocity, its start pose, its inverse mass and inverse
// inertia about its own axes in a mass unit of 2^massUnit and a length
// unit of 2^lengthUnit (0 for both, the particles' own), and its spin in its
// own frame while its contacts move it (predictBody).
struct Solid {
    x: vec3<f32>,
    v: vec3<f32>,
    w: vec3<f32>,
    x0: vec3<f32>,
    q: vec4<f32>,
    q0: vec4<f32>,
    inverseMass: f32,
    inverse: array<f32, 6>,
    massUnit: i32,
    lengthUnit: i32,
    spin: vec3<f32>,
}

// A patch of a body's contacts with one collider: their center on the body
// in its frame and normal weighted by their normal multipliers, the
// multipliers' sum and their impulses' over the substep, the patch's
// radius, its contacts' offsets from the body's center in the world.
struct Patch {
    point: vec3<f32>,
    n: vec3<f32>,
    load: f32,
    pressed: f32,
    radius: f32,
    spread: array<vec3<f32>, 8>,
    spreadCount: u32,
}

fn shapeOf(size: vec3<f32>) -> Shape {
    let a = abs(size);
    var s = Shape(params.rigid.x, 1u, 0.5 * a.x, vec3<f32>(0.0));
    if (s.kind == RIGID_CAPSULE) {
        s.half.y = 0.5 * max(a.y - 2.0 * s.radius, 0.0);
        s.count = 2u;
    } else if (s.kind == RIGID_BOX) {
        s.radius = 0.0;
        s.count = 8u;
        s.half = 0.5 * a;
    } else if (s.kind == RIGID_HULL) {
        s.radius = 0.0;
        s.count = params.rigid.w;
        s.half = a;
    }
    return s;
}

// A shape's point i in its frame, as the core's mvfxShapePoint.
fn shapePoint(s: Shape, i: u32) -> vec3<f32> {
    if (s.kind == RIGID_HULL) {
        return hullVertex(i, s.half);
    }
    if (s.kind == RIGID_BOX) {
        // Corner i's bit k says which side along axis k.
        let bits = (vec3<u32>(i) >> vec3<u32>(0u, 1u, 2u)) & vec3<u32>(1u);
        return select(-s.half, s.half, bits != vec3<u32>(0u));
    }
    return vec3<f32>(0.0, select(-s.half.y, s.half.y, i == 0u), 0.0) *
           select(0.0, 1.0, s.kind == RIGID_CAPSULE);
}

// The quaternion product a b, as the core's mvfxMultiplyRotations.
fn multiplyRotations(a: vec4<f32>, b: vec4<f32>) -> vec4<f32> {
    return vec4<f32>(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                     a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                     a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                     a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}

// Adds a contact nearer than the margin, as the core's mvfxAddContact:
// past the most it takes the shallowest's place if deeper, counted.
fn addContact(c: Contact) {
    if (!(c.depth < touching.margin)) {
        return;
    }
    var added = c;
    added.collider = touching.collider;
    if (touching.count < MOST_CONTACTS) {
        touching.items[touching.count] = added;
        touching.count += 1u;
        return;
    }
    touching.capped += 1u;
    var shallow = 0u;
    for (var j = 1u; j < touching.count; j++) {
        shallow = select(shallow, j, touching.items[j].depth > touching.items[shallow].depth);
    }
    if (c.depth < touching.items[shallow].depth) {
        touching.items[shallow] = added;
    }
}

// A contact of the body's point (in its frame, its place world) meeting a
// surface along unit n at depth.
fn contactAt(point: vec3<f32>, world: vec3<f32>, n: vec3<f32>, depth: f32) -> Contact {
    var c = Contact();
    c.body = point;
    c.normal = n;
    c.surface = world - depth * n;
    c.depth = depth;
    return c;
}

// The world place of the body's point at the shape's surface along way,
// and that point in the body's frame.
fn surfacePoint(x: vec3<f32>, q: vec4<f32>, s: Shape, point: vec3<f32>, way: vec3<f32>,
                body: ptr<function, vec3<f32>>) -> vec3<f32> {
    *body = point + s.radius * rotate(conjugate(q), way);
    return x + rotate(q, point) + s.radius * way;
}

fn planeContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, center: vec3<f32>, normal: vec3<f32>) {
    for (var i = 0u; i < s.count; i++) {
        var body = vec3<f32>(0.0);
        let world = surfacePoint(x, q, s, shapePoint(s, i), -normal, &body);
        addContact(contactAt(body, world, normal, dot3(world - center, normal)));
    }
}

// The unit way from a to b, or up where they meet; and their distance.
fn wayFrom(a: vec3<f32>, b: vec3<f32>, way: ptr<function, vec3<f32>>) -> f32 {
    let d = b - a;
    let distance = sqrt(dot3(d, d));
    if (!(distance > 0.0)) {
        *way = vec3<f32>(0.0, 1.0, 0.0);
        return 0.0;
    }
    *way = d / distance;
    return distance;
}

// Keeping the shape's points within a sphere.
fn insideContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider) {
    for (var i = 0u; i < s.count; i++) {
        let point = shapePoint(s, i);
        var out = vec3<f32>(0.0);
        let distance = wayFrom(c.center.xyz, x + rotate(q, point), &out);
        var body = vec3<f32>(0.0);
        let world = surfacePoint(x, q, s, point, out, &body);
        addContact(contactAt(body, world, -out, c.center.w - distance - s.radius));
    }
}

// A box's signed distance at a point in its frame (negative within), and
// the unit way out of it there.
fn boxDistance(h: vec3<f32>, p: vec3<f32>, way: ptr<function, vec3<f32>>) -> f32 {
    let near = min(max(p, -h), h);
    if (any(near != p)) {
        return wayFrom(near, p, way);
    }
    var face = 0u;
    for (var k = 1u; k < 3u; k++) {
        face = select(face, k, h[k] - abs(p[k]) < h[face] - abs(p[face]));
    }
    *way = vec3<f32>(0.0);
    (*way)[face] = select(-1.0, 1.0, p[face] >= 0.0);
    return -(h[face] - abs(p[face]));
}

fn coreAt(s: Shape, t: f32) -> vec3<f32> {
    return vec3<f32>(0.0, s.half.y * (2.0 * t - 1.0), 0.0);
}

// The signed distance of the core's point at t from a box collider, its
// world place and the way out in the world.
fn coreDistance(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider, t: f32,
                world: ptr<function, vec3<f32>>, n: ptr<function, vec3<f32>>) -> f32 {
    *world = rotate(q, coreAt(s, t)) + x;
    var way = vec3<f32>(0.0);
    let distance = boxDistance(c.halfExtents.xyz,
                               rotate(conjugate(c.rotation), *world - c.center.xyz), &way);
    *n = rotate(c.rotation, way);
    return distance;
}

fn coreContact(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider, t: f32) {
    var world = vec3<f32>(0.0);
    var n = vec3<f32>(0.0);
    let distance = coreDistance(x, q, s, c, t, &world, &n);
    let inward = -s.radius * n;
    let point = coreAt(s, t) + rotate(conjugate(q), inward);
    addContact(contactAt(point, world + inward, n, distance - s.radius));
}

// How far the point t of the way from a, d long, lies past the farthest of
// a box's faces: negative within it.
fn pastFaces(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, t: f32) -> f32 {
    let past = abs(a + t * d) - h;
    return max(max(past.x, past.y), past.z);
}

// How far the point t lies past the box's faces on each axis.
fn overFaces(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, t: f32) -> vec3<f32> {
    let p = a + t * d;
    return p - min(max(p, -h), h);
}

// The square of the point t's distance from the box, 0 within it.
fn squareOut(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, t: f32) -> f32 {
    let over = overFaces(h, a, d, t);
    return dot3(over, over);
}

// Half that square's slope at t, axis `plane` (3 for none) left out, as the
// core's SlopeOut.
fn slopeOut(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, t: f32, plane: u32) -> f32 {
    var over = overFaces(h, a, d, t);
    if (plane < 3u) {
        over[plane] = 0.0;
    }
    return dot3(over, d);
}

// Where the way crosses the plane of the box's face f of six; -1 where it
// runs along it.
fn crossingOf(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, f: u32) -> f32 {
    let k = f / 2u;
    if (d[k] == 0.0) {
        return -1.0;
    }
    return (select(-h[k], h[k], f % 2u == 0u) - a[k]) / d[k];
}

// A place nearest to a box the way does not enter, as the core's
// NearestOnWay.
fn nearestOnWay(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>) -> f32 {
    var low = 0.0;
    var high = 1.0;
    var falls = slopeOut(h, a, d, low, 3u);
    var rises = slopeOut(h, a, d, high, 3u);
    if (falls >= 0.0 || rises <= 0.0) {
        return select(high, low, falls >= 0.0);
    }
    let most = turns(6u);
    for (var f = 0u; f < most; f++) {
        let t = crossingOf(h, a, d, f);
        if (!(t > low && t < high)) {
            continue;
        }
        let slope = slopeOut(h, a, d, t, f / 2u);
        if (slope <= 0.0) {
            low = t;
            falls = slope;
        } else {
            high = t;
            rises = slope;
        }
    }
    return low + (high - low) * (-falls / (rises - falls));
}

// The farthest place from start toward finish (0 or 1) that keeps to a
// distance's square, as the core's KeptToward.
fn keptToward(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, start: f32, finish: f32,
              square: f32) -> f32 {
    var near = start;
    var far = finish;
    if (squareOut(h, a, d, far) <= square) {
        return far;
    }
    let most = turns(6u);
    for (var f = 0u; f < most; f++) {
        let t = crossingOf(h, a, d, f);
        if ((t - near) * (far - t) > 0.0) {
            if (squareOut(h, a, d, t) <= square) {
                near = t;
            } else {
                far = t;
            }
        }
    }
    let outside = abs(a + 0.5 * (near + far) * d) > h;
    let along = select(vec3<f32>(0.0), d, outside);
    let slope = dot3(overFaces(h, a, d, near), along);
    let room = max(square - squareOut(h, a, d, near), 0.0);
    let under = abs(slope) + sqrt(slope * slope + room * dot3(along, along));
    var step = 0.0;
    if (under > 0.0) {
        step = min(room / under, abs(far - near));
    }
    return select(near - step, near + step, far > near);
}

// Where the way from a, d long, lies deepest in a box or nearest to it: the
// middle of the stretch within slack of the deepest, as the core's
// mvfxDeepestOnWay.
fn deepestOnWay(h: vec3<f32>, a: vec3<f32>, d: vec3<f32>, slack: f32) -> f32 {
    let start = select(a, -a, d > vec3<f32>(0.0));
    let still = d == vec3<f32>(0.0);
    let falling = select(start, abs(a), still) - h;
    let rising = select(-start, abs(a), still) - h;
    var at = 0.0;
    var least = pastFaces(h, a, d, 0.0);
    for (var i = 0u; i < 10u; i++) {
        var t = 1.0;
        if (i < 9u) {
            let closing = abs(d[i / 3u]) + abs(d[i % 3u]);
            t = -1.0;
            if (closing > 0.0) {
                t = (falling[i / 3u] - rising[i % 3u]) / closing;
            }
        }
        if (t >= 0.0 && t <= 1.0) {
            let past = pastFaces(h, a, d, t);
            at = select(at, t, past < least);
            least = min(least, past);
        }
    }
    if (least > 0.0) {
        at = nearestOnWay(h, a, d);
        least = sqrt(squareOut(h, a, d, at));
    }
    let most = least + slack;
    // The stretch's lower end, then its upper: in one loop, so that a
    // driver compiles the search once.
    var ends = vec2<f32>(0.0, 1.0);
    if (most > 0.0) {
        for (var e = 0u; e < 2u; e++) {
            ends[e] = keptToward(h, a, d, at, f32(e), most * most);
        }
        return 0.5 * (ends.x + ends.y);
    }
    for (var k = 0u; k < 3u; k++) {
        if (d[k] != 0.0) {
            let t0 = (-(h[k] + most) - a[k]) / d[k];
            let t1 = (h[k] + most - a[k]) / d[k];
            ends = vec2<f32>(max(ends.x, min(t0, t1)), min(ends.y, max(t0, t1)));
        }
    }
    return 0.5 * (ends.x + ends.y);
}

// A sphere or a capsule kept out of a box: its core's ends and its
// deepest point between, and where the core crosses the box's faces'
// planes.
fn coreBoxContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider) {
    if (s.kind == RIGID_SPHERE) {
        coreContact(x, q, s, c, 0.5);
        return;
    }
    var ends = array<vec3<f32>, 2>();
    var depths = array<f32, 2>();
    var world = vec3<f32>(0.0);
    var n = vec3<f32>(0.0);
    for (var e = 0u; e < 2u; e++) {
        depths[e] = coreDistance(x, q, s, c, f32(e), &world, &n);
        ends[e] = rotate(conjugate(c.rotation), world - c.center.xyz);
    }
    let along = ends[1] - ends[0];
    let margin = DEEPEST_MARGIN * (s.half.y + s.radius);
    let deepest = deepestOnWay(c.halfExtents.xyz, ends[0], along, margin);
    // Met only where clearly deeper than both ends, as the core's: along a
    // face the least distance is at an end.
    let clear = coreDistance(x, q, s, c, deepest, &world, &n) <
                min(depths[0], depths[1]) - margin;
    coreContact(x, q, s, c, 0.0);
    coreContact(x, q, s, c, 1.0);
    if (clear && deepest > 1e-3 && deepest < 1.0 - 1e-3) {
        coreContact(x, q, s, c, deepest);
    }
    let most = turns(6u);
    for (var f = 0u; f < most; f++) {
        let k = f / 2u;
        let plane = select(-c.halfExtents[k], c.halfExtents[k], f % 2u == 0u);
        var at = -1.0;
        if (along[k] != 0.0) {
            at = (plane - ends[0][k]) / along[k];
        }
        if (at > 1e-3 && at < 1.0 - 1e-3) {
            coreContact(x, q, s, c, at);
        }
    }
}

// A shape kept inside a box: each face a plane, each its own patch.
fn insideBoxContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider) {
    let area = touching.collider;
    let most = turns(6u);
    for (var f = 0u; f < most; f++) {
        let k = f / 2u;
        var axis = vec3<f32>(0.0);
        axis[k] = select(-1.0, 1.0, f % 2u == 0u);
        let out = rotate(c.rotation, axis);
        touching.collider = area + f;
        planeContacts(x, q, s, c.center.xyz + c.halfExtents[k] * out, -out);
    }
    touching.collider = area;
}

// The box's point nearest a sphere's center (in its frame) and the way out
// it is pushed; for a center inside, the nearest face's.
fn boxNearest(s: Shape, center: vec3<f32>, point: ptr<function, vec3<f32>>,
              way: ptr<function, vec3<f32>>) -> f32 {
    *point = min(max(center, -s.half), s.half);
    if (any(*point != center)) {
        return wayFrom(center, *point, way);
    }
    var face = 0u;
    for (var k = 1u; k < 3u; k++) {
        face = select(face, k, s.half[k] - abs(center[k]) < s.half[face] - abs(center[face]));
    }
    let side = select(-1.0, 1.0, center[face] >= 0.0);
    (*point)[face] = side * s.half[face];
    *way = vec3<f32>(0.0);
    (*way)[face] = -side;
    return -(s.half[face] - abs(center[face]));
}

// Keeping the shape out of a sphere: by the nearest point of a box, or of
// a sphere's or a capsule's core.
fn outsideContacts(x: vec3<f32>, q: vec4<f32>, s: Shape, c: Collider) {
    let center = rotate(conjugate(q), c.center.xyz - x);
    var point = vec3<f32>(0.0, min(max(center.y, -s.half.y), s.half.y), 0.0);
    var local = vec3<f32>(0.0);
    var distance = 0.0;
    if (s.kind == RIGID_BOX) {
        distance = boxNearest(s, center, &point, &local);
    } else {
        distance = wayFrom(center, point, &local) - s.radius;
        point -= s.radius * local;
    }
    addContact(contactAt(point, x + rotate(q, point), rotate(q, local), distance - c.center.w));
}

// A body's contacts with the colliders and the depth image at its pose x,
// q from its start pose x0, q0, as the core's mvfxGatherBodyContacts, its
// reach's share the margin (no scene plane: the GPU runs no scene
// queries).
fn gatherContacts(x: vec3<f32>, q: vec4<f32>, x0: vec3<f32>, q0: vec4<f32>, s: Shape, reach: f32,
                  hulls: bool) {
    clearContacts();
    touching.margin = CONTACT_MARGIN * reach;
    let clear = DEEPEST_MARGIN * reach;
    // The depth image as one more collider after them, so that the sampling
    // is compiled once.
    let colliders = params.collisionHead.x;
    for (var i = 0u; i < colliders + select(0u, 1u, params.depth.head.x != 0u); i++) {
        let scene = i == colliders;
        let c = params.colliders[select(i, 0u, scene)];
        touching.collider = 8u * select(i, i + 1u, scene);
        let kind = c.modes.x;
        let inside = c.modes.y != 0u;
        if (scene || (kind != COLLIDER_PLANE && kind != COLLIDER_SPHERE && kind != COLLIDER_BOX)) {
            sampleContacts(x, q, s, Probe(c, scene, x0, q0, clear));
        } else if (kind == COLLIDER_PLANE) {
            planeContacts(x, q, s, c.center.xyz, c.normal.xyz);
        } else if (kind == COLLIDER_SPHERE && inside) {
            insideContacts(x, q, s, c);
        } else if (inside) {
            insideBoxContacts(x, q, s, c);
        } else if (hulls) {
            hullPolyContacts(x, q, s, c);
        } else if (kind == COLLIDER_SPHERE) {
            outsideContacts(x, q, s, c);
        } else if (s.kind == RIGID_BOX) {
            boxBoxContacts(x, q, s, c);
        } else {
            coreBoxContacts(x, q, s, c);
        }
    }
}

// v in the body's length unit.
fn inLength(b: Solid, v: vec3<f32>) -> vec3<f32> {
    return ldexp(v, vec3<i32>(-b.lengthUnit));
}

// The body's inverse mass and inertia moved into other units, as the
// core's mvfxBodyToUnits.
fn toUnits(b: ptr<function, Solid>, massUnit: i32, lengthUnit: i32) {
    let mass = massUnit - (*b).massUnit;
    let turning = mass + 2 * (lengthUnit - (*b).lengthUnit);
    (*b).inverseMass = ldexp((*b).inverseMass, mass);
    for (var k = 0u; k < 6u; k++) {
        (*b).inverse[k] = ldexp((*b).inverse[k], turning);
    }
    (*b).massUnit = massUnit;
    (*b).lengthUnit = lengthUnit;
}

// The size of v in the body's length unit, as the core's mvfxBodyLength.
fn bodyLength(b: Solid, v: vec3<f32>) -> f32 {
    let l = inLength(b, v);
    return ldexp(sqrt(dot3(l, l)), b.lengthUnit);
}

// The size of d across unit n, as the core's mvfxBodyAcross.
fn bodyAcross(b: Solid, d: vec3<f32>, n: vec3<f32>) -> f32 {
    let l = inLength(b, d);
    let along = dot3(l, n);
    return ldexp(sqrt(max(dot3(l, l) - along * along, 0.0)), b.lengthUnit);
}

fn bodyWeight(b: Solid, q: vec4<f32>, on: vec3<f32>, n: vec3<f32>) -> f32 {
    let c = cross3(inLength(b, on), rotate(conjugate(q), n));
    return b.inverseMass + dot3(c, inverseTimes(b, c));
}

// The most a patch's friction against turning takes, as the core's
// mvfxTurnLimit for a body and the world.
fn turnLimit(b: Solid, load: f32, radius: f32) -> f32 {
    return ldexp(load, -b.lengthUnit) * ldexp(radius, -b.lengthUnit);
}

// Turns q by a turn vector to first order (q + [turn, 0] q / 2),
// normalized, as the core's TurnBy of a body.
fn turnFirst(q: vec4<f32>, turn: vec3<f32>) -> vec4<f32> {
    let out = q + 0.5 * multiplyRotations(vec4<f32>(turn, 0.0), q);
    return out / sqrt(out.x * out.x + out.y * out.y + out.z * out.z + out.w * out.w);
}

// What turnFirst turns a body by, as the core's TurnBy sums it: twice the
// arc tangent of half the vector's length, about its axis.
fn turnedFirst(turn: vec3<f32>) -> vec3<f32> {
    let square = 0.25 * dot3(turn, turn);
    let whole = 1.0 + sqrt(1.0 + square);
    let z = square / (whole * whole);
    var sum = 0.00292068766;
    sum = sum * z - 0.0163679104;
    sum = sum * z + 0.0432118326;
    sum = sum * z - 0.0755221247;
    sum = sum * z + 0.106660038;
    sum = sum * z - 0.142110556;
    sum = sum * z + 0.199937731;
    sum = sum * z - 0.333331525;
    sum = sum * z + 1.0;
    return 2.0 * sum / whole * turn;
}

// The most exponent of a turn's component, as the core's MOST_TURN.
const MOST_TURN: i32 = 60;

// The turn an impulse u at the body's point on (pose q) gives it, in its
// frame, in its units, held at 2^MOST_TURN a component, as the core's TurnOf.
fn turnOf(b: Solid, q: vec4<f32>, on: vec3<f32>, u: vec3<f32>) -> vec3<f32> {
    let turned = rotate(q, inverseTimes(b, cross3(inLength(b, on), rotate(conjugate(q), u))));
    let exponent = frexp(max(abs(turned.x), max(abs(turned.y), abs(turned.z)))).exp;
    let shift = select(-b.lengthUnit, MOST_TURN - exponent, exponent - b.lengthUnit > MOST_TURN);
    return ldexp(turned, vec3<i32>(shift));
}

fn bodyPush(b: ptr<function, Solid>, q: vec4<f32>, on: vec3<f32>, p: vec3<f32>, both: bool) {
    let turn = turnOf(*b, q, on, p);
    (*b).q = turnFirst((*b).q, turn);
    (*b).x += p * (*b).inverseMass;
    if (both) {
        (*b).q0 = turnFirst((*b).q0, turn);
        (*b).x0 += p * (*b).inverseMass;
    } else {
        (*b).w += turnedFirst(turn);
    }
}

fn bodyKick(b: ptr<function, Solid>, on: vec3<f32>, j: vec3<f32>) {
    let turn = turnOf(*b, (*b).q, on, j);
    (*b).v += j * (*b).inverseMass;
    (*b).w += turn;
}

fn pointVelocity(b: Solid, r: vec3<f32>) -> vec3<f32> {
    return cross3(b.w, r) + b.v;
}

fn passIndex(count: u32, step: u32, backward: bool) -> u32 {
    return select(step, count - 1u - step, backward);
}

// A contact's depth at the body's pose, and its offset from the center in
// the world.
fn depthOf(b: Solid, c: Contact) -> f32 {
    return dot3(b.x + rotate(b.q, c.body) - c.surface, c.normal);
}

fn startDepthOf(b: Solid, c: Contact) -> f32 {
    return dot3(b.x0 + rotate(b.q0, c.body) - c.surface, c.normal);
}

// The patch of the contacts with contact first's collider, as the core's
// PatchOf; false when none pushed.
fn patchOf(first: u32, h: f32, b: Solid, area: ptr<function, Patch>) -> bool {
    let collider = touching.items[first].collider;
    (*area).point = vec3<f32>(0.0);
    (*area).n = vec3<f32>(0.0);
    (*area).load = 0.0;
    (*area).pressed = 0.0;
    for (var i = first; i < touching.count; i++) {
        let c = touching.items[i];
        let lambda = select(0.0, c.lambda, c.collider == collider && c.lambda > 0.0);
        (*area).load += lambda;
        (*area).pressed += select(0.0, lambda / h + c.applied, lambda > 0.0);
        (*area).point += lambda * c.body;
        (*area).n += lambda * c.normal;
    }
    let square = dot3((*area).n, (*area).n);
    if (!((*area).load > 0.0) || !(square > 0.0 && isFinite(square))) {
        return false;
    }
    (*area).n /= sqrt(square);
    (*area).point /= (*area).load;
    // The contacts' mean distance from the center across the normal,
    // weighted by their multipliers.
    let n = rotate(conjugate(b.q), (*area).n);
    var radius = 0.0;
    for (var i = first; i < touching.count; i++) {
        let c = touching.items[i];
        let lambda = select(0.0, c.lambda, c.collider == collider && c.lambda > 0.0);
        radius += lambda * bodyAcross(b, c.body - (*area).point, n);
    }
    (*area).radius = radius / (*area).load;
    (*area).spreadCount = 0u;
    for (var i = first; i < touching.count && (*area).spreadCount < MOST_CONTACTS; i++) {
        if (touching.items[i].collider == collider) {
            (*area).spread[(*area).spreadCount] = rotate(b.q, touching.items[i].body);
            (*area).spreadCount += 1u;
        }
    }
    return true;
}

fn firstOf(i: u32) -> bool {
    var first = true;
    for (var j = 0u; first && j < i; j++) {
        first = touching.items[j].collider != touching.items[i].collider;
    }
    return first;
}

// The static friction of each of the body's patches, in the order first
// met.
fn rub(b: ptr<function, Solid>, h: f32) {
    for (var i = 0u; i < touching.count; i++) {
        var area = Patch();
        if (firstOf(i) && patchOf(i, h, *b, &area)) {
            let r = rotate((*b).q, area.point);
            let r0 = rotate((*b).q0, area.point);
            var rubbed = touching.items[i].rubbed;
            rubPatch(b, area.point, r, r0, area, &rubbed);
            touching.items[i].rubbed = rubbed;
            var twisted = touching.items[i].twisted;
            twistPatch(b, area.n, turnLimit(*b, area.load, area.radius), &twisted);
            touching.items[i].twisted = twisted;
        }
    }
}

// The dynamic friction of each of the body's patches.
fn slow(b: ptr<function, Solid>, h: f32) {
    for (var i = 0u; i < touching.count; i++) {
        var area = Patch();
        if (firstOf(i) && patchOf(i, h, *b, &area)) {
            let r = rotate((*b).q, area.point);
            var slowed = touching.items[i].slowed;
            slowPatch(b, area.point, r, area, &slowed);
            touching.items[i].slowed = slowed;
            var spun = touching.items[i].spun;
            unspinPatch(b, area.n, turnLimit(*b, params.rigidContact.z * area.pressed, area.radius),
                        &spun);
            touching.items[i].spun = spun;
        }
    }
}

// Pushes the body's start pose out of the depth its contacts had there,
// its pose by the same steps, as the core's Stabilize.
fn stabilize(b: ptr<function, Solid>, backward: bool) {
    for (var step = 0u; step < touching.count; step++) {
        let c = touching.items[passIndex(touching.count, step, backward)];
        let depth = startDepthOf(*b, c);
        if (depth < 0.0) {
            let q0 = (*b).q0;
            bodyPush(b, q0, c.body, -depth / bodyWeight(*b, q0, c.body, c.normal) * c.normal, true);
        }
    }
}

// A pass pushing the body out of its contacts, then with friction each
// patch's static friction, as the core's SolvePositions.
fn solvePositions(b: ptr<function, Solid>, h: f32, friction: bool, backward: bool) {
    for (var step = 0u; step < touching.count; step++) {
        let at = passIndex(touching.count, step, backward);
        let depth = depthOf(*b, touching.items[at]);
        if (depth < 0.0) {
            let n = touching.items[at].normal;
            let lambda = -depth / bodyWeight(*b, (*b).q, touching.items[at].body, n);
            touching.items[at].lambda += lambda;
            bodyPush(b, (*b).q, touching.items[at].body, lambda * n, false);
        }
    }
    if (friction) {
        rub(b, h);
    }
}

// The speed into a surface a contact bounces back to, none below a strike.
fn bounceTarget(speed: f32, still: f32) -> f32 {
    let bounce = select(0.0, params.rigidContact.x, speed < -still);
    return -bounce * min(speed, 0.0);
}

// A pass of restitution by sequential impulses, then the patches' dynamic
// friction, as the core's SolveVelocities.
fn solveVelocities(b: ptr<function, Solid>, h: f32, still: f32, backward: bool) {
    for (var step = 0u; step < touching.count; step++) {
        let at = passIndex(touching.count, step, backward);
        let c = touching.items[at];
        if (!(c.lambda > 0.0)) {
            continue;
        }
        let r = rotate((*b).q, c.body);
        let normal = dot3(pointVelocity(*b, r), c.normal);
        let goal = bounceTarget(c.speed, still);
        let weight = bodyWeight(*b, (*b).q, c.body, c.normal);
        let total = max(c.applied + (goal - normal) / weight, -c.lambda / h);
        let j = total - c.applied;
        touching.items[at].applied = total;
        bodyKick(b, c.body, j * c.normal);
    }
    slow(b, h);
}

// Each contact's normal speed at the predicted pose, before it is met.
fn speedsOf(b: Solid) {
    for (var i = 0u; i < touching.count; i++) {
        let c = touching.items[i];
        touching.items[i].speed = dot3(pointVelocity(b, rotate(b.q, c.body)), c.normal);
    }
}

// A body in contact before its contacts move it, as the core's
// mvfxPredictBody: its place, its spin in its own frame, and in its
// angular velocity's place what its contacts turn it by, none yet.
fn predictBody(b: ptr<function, Solid>, h: f32) {
    (*b).x = (*b).x0 + (*b).v * h;
    (*b).spin = rotate(conjugate((*b).q), (*b).w);
    (*b).w = vec3<f32>(0.0);
}

// What a body's spin in its principal frame is after its contacts turned
// it (turn, unit) and pushed it along push, as the core's ShareMomentum:
// its momentum kept, but for its part along the last axis, which that
// axis keeps its own by as much as its moment is less than the next one's.
fn shareMomentum(I: vec3<f32>, turn: vec4<f32>, push: vec3<f32>, spin: vec3<f32>) -> vec3<f32> {
    let change = turnChange(conjugate(turn), I * spin);
    let kept = (1.0 - I.z / I.y) * change.z;
    let square = dot3(push, push);
    let along = select(0.0, push.z / square, square > 0.0);
    let share = kept / max(1.0 - along * push.z, 0.1);
    return spin + vec3<f32>(change.xy + share * along * push.xy, change.z - kept) / I;
}

// What v changes by turned by unit rotation q.
fn turnChange(q: vec4<f32>, v: vec3<f32>) -> vec3<f32> {
    let once = cross3(q.xyz, v);
    return 2.0 * (q.w * once + cross3(q.xyz, once));
}

// Its velocities after, as the core's mvfxCorrectBody: its place's change
// over h, and its spin with what its contacts turned it by, its momentum
// kept while they did.
fn correctBody(b: ptr<function, Solid>, p: Principal, h: f32) {
    let back = conjugate((*b).q);
    let turned = rotate(back, (*b).w);
    let moved = (*b).x - (*b).x0;
    let push = moved - (*b).v * h;
    (*b).v = moved / h;
    let spin = (*b).spin + turned / h;
    let angle = sqrt(dot3(turned, turned));
    let half = sinCos(0.5 * angle);
    var turn = vec4<f32>(0.0, 0.0, 0.0, 1.0);
    if (angle > 0.0) {
        turn = vec4<f32>(turned * (half.x / angle), half.y);
    }
    var own = spin;
    if (p.moments.z == p.moments.x) {
        // Of one moment about every axis, or none: its spin stays as the
        // world has it.
        own += turnChange(conjugate(turn), spin);
    } else {
        let frame = conjugate(p.rotation);
        own = rotate(p.rotation,
                     shareMomentum(p.moments, vec4<f32>(rotate(frame, turn.xyz), turn.w),
                                   rotate(frame, rotate(back, inLength(*b, push))), rotate(frame, spin)));
    }
    (*b).w = rotate((*b).q, own);
}

// The passes of a stage over the body's contacts with the world, forward
// and backward by turns, as the core's Passes without pairs; pressing,
// the passes after the first add the static friction.
fn stabilizePasses(b: ptr<function, Solid>) {
    for (var round = 0u; round < POSITION_PASSES; round++) {
        stabilize(b, round % 2u == 1u);
    }
}

fn pressPasses(b: ptr<function, Solid>, h: f32) {
    for (var round = 0u; round < POSITION_PASSES; round++) {
        solvePositions(b, h, round > 0u, round % 2u == 1u);
    }
}

fn bouncePasses(b: ptr<function, Solid>, h: f32, still: f32) {
    for (var round = 0u; round < RESTITUTION_PASSES; round++) {
        solveVelocities(b, h, still, round % 2u == 1u);
    }
}
