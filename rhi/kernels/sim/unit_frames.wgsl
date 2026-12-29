// The sim kernel's unit attachments (spliced into sim.wgsl): a unit's frame,
// held in its instance's space, on the host's frames or on the particle that
// spawned it, its way from the last over a step, and its pins' places, as the
// core's src/attach.c.

// Whether the units are held to frames (the host's or a source's
// particles'), each unit keeping one.
fn isFramed() -> bool {
    return params.unitPins.y >= ATTACH_HOST;
}

// Unit point i's stored frame (at its unit's first point): its origin and
// its rotation.
fn storedFrame(first: u32) -> array<vec4<f32>, 2> {
    let c = params.counts.x;
    var q = vec4<f32>(0.0);
    for (var k = 0u; k < 4u; k++) {
        q[k] = bitcast<f32>(source[(params.unitArrays.z + k) * c + first]);
    }
    return array<vec4<f32>, 2>(vec4<f32>(readVector(0u, first, params.unitArrays.y), 0.0), q);
}

// The host's frame f at the plan's end in the particles' space.
fn hostFrame(f: u32) -> array<vec4<f32>, 2> {
    let at = params.unitFrames.x + 2u * f;
    return array<vec4<f32>, 2>(bitcast<vec4<f32>>(births[at]), bitcast<vec4<f32>>(births[at + 1u]));
}

// Word w of the source's particles copied after its step: its live
// count, then its serials, places and orientations, an array of its
// capacity each.
fn copiedWord(w: u32) -> u32 {
    let at = 4u * params.unitFrames.x + w;
    return births[at >> 2u][at & 3u];
}

// The source's particle with a serial, or NONE, as the core's FindSource:
// its live particles are in the order of their births, so their serials
// ascend modulo 2^32 from the oldest's.
fn findSource(serial: u32) -> u32 {
    let count = copiedWord(0u);
    if (count == 0u) {
        return NONE;
    }
    let base = copiedWord(SOURCE_HEAD);
    let wanted = serial - base;
    var low = 0u;
    var high = count;
    while (low < high) {
        let middle = low + (high - low) / 2u;
        if (copiedWord(SOURCE_HEAD + middle) - base < wanted) {
            low = middle + 1u;
        } else {
            high = middle;
        }
    }
    return select(NONE, low, low < count && copiedWord(SOURCE_HEAD + low) == serial);
}

// The frame of the source's particle i, as the core's SourceFrame: its
// place and, where its emitter stores one, its orientation. Each is made
// apart and stored whole: NVIDIA's Vulkan driver drops the last two of
// four components written in a loop into a vector of an array.
fn sourceFrame(i: u32) -> array<vec4<f32>, 2> {
    let c = params.unitFrames.y;
    var place = vec4<f32>(0.0);
    for (var k = 0u; k < 3u; k++) {
        place[k] = bitcast<f32>(copiedWord(SOURCE_HEAD + (1u + k) * c + i));
    }
    var turn = vec4<f32>(0.0, 0.0, 0.0, 1.0);
    for (var k = 0u; params.unitFrames.z != 0u && k < 4u; k++) {
        turn[k] = bitcast<f32>(copiedWord(SOURCE_HEAD + (4u + k) * c + i));
    }
    return array<vec4<f32>, 2>(place, turn);
}

// A unit's frame's target at the plan's end, as the core's TargetOf: its
// stored frame when held or let go; for the host's frames the one it
// names, its stored frame when that is not set; for a source's particles
// the frame of the one it names, and a unit whose particle is gone let go
// (its flags marked), as the core's BeginAttachments. unitLetGo is set
// here and not read back from the flags: with the calls in place NVIDIA's
// Vulkan driver (617.14) gave that read the value from before the store.
fn frameTarget(first: u32, stored: array<vec4<f32>, 2>) -> array<vec4<f32>, 2> {
    let c = params.counts.x;
    let flags = source[params.unitArrays.w * c + first];
    let f = source[params.unitPins.z * c + first];
    unitLetGo = flags & UNIT_LET_GO;
    if ((flags & (UNIT_HELD | UNIT_LET_GO)) != 0u) {
        return stored;
    }
    if (params.unitPins.y == ATTACH_PARTICLES) {
        let i = findSource(f);
        if (i == NONE) {
            source[params.unitArrays.w * c + first] = flags | UNIT_LET_GO;
            unitLetGo = UNIT_LET_GO;
            return stored;
        }
        return sourceFrame(i);
    }
    if (f >= params.unitFrames.y) {
        return stored;
    }
    return hostFrame(f);
}

// The unit's frame a share f of the way to its target, as the core's
// EasedFrame: its origin linearly, its rotation by a normalized blend
// along the shorter way. Each stored whole, as sourceFrame's.
fn easedFrame(f: f32) -> array<vec4<f32>, 2> {
    let start = unitFrom[1];
    let to = unitTo[1];
    let place = unitFrom[0] + (unitTo[0] - unitFrom[0]) * f;
    let sign = select(1.0, -1.0, dot4(start, to) < 0.0);
    var turn = start + (sign * to - start) * f;
    let length = sqrt(dot4(turn, turn));
    if (length > 0.0) {
        turn = vec4<f32>(quotient(turn.x, length), quotient(turn.y, length),
                         quotient(turn.z, length), quotient(turn.w, length));
    }
    return array<vec4<f32>, 2>(place, turn);
}

// A pinned point's place at a tick of the plan, as the core's
// mvfxPinPlace: its anchor, held in the particles' space; for units held
// to the instance, in its space mapped by the instance then; for units
// held to frames, in the unit's frame eased that far.
fn pinPlace(i: u32, tick: u32) -> vec3<f32> {
    let anchor = readVector(0u, i, params.unitArrays.x);
    if (isFramed()) {
        let frame = easedFrame(planShare(tick));
        return rotate(frame[1], anchor) + frame[0].xyz;
    }
    if (params.unitPins.y != ATTACH_INSTANCE) {
        return anchor;
    }
    var origin = vec3<f32>(0.0);
    var rotation = vec4<f32>(0.0, 0.0, 0.0, 1.0);
    let scale = placeAt(tick, &origin, &rotation);
    return origin + rotate(rotation, anchor * scale);
}

// Pins point i over a substep from a tick of the plan to another of h
// seconds, as the core's Pin: at its place at the end, moving from its
// place at the start.
fn pinPoint(i: u32, since: u32, to: u32, h: f32) {
    let before = pinPlace(i, since);
    let after = pinPlace(i, to);
    var v = vec3<f32>(0.0);
    for (var k = 0u; k < 3u; k++) {
        v[k] = quotient(after[k] - before[k], h);
    }
    setVector(params.words.place, i, after);
    setVector(params.words.velocity, i, v);
}

// Stores a unit's frame at its first point.
fn storeFrame(first: u32, frame: array<vec4<f32>, 2>) {
    let c = params.counts.x;
    for (var k = 0u; k < 3u; k++) {
        source[(params.unitArrays.y + k) * c + first] = bitcast<u32>(frame[0][k]);
    }
    for (var k = 0u; k < 4u; k++) {
        source[(params.unitArrays.z + k) * c + first] = bitcast<u32>(frame[1][k]);
    }
}
