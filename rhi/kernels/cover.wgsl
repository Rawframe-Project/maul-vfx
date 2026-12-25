// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A cover's map, as the core's (src/cover_step.c), from the particles as
// the frame's last step left them:
//  - coverDiscs gives each particle of an emitter its disc in the light's
//    frame and grows the box by it (an emitter a dispatch);
//  - coverFit fits the map around the box, on a lattice fixed in the world,
//    its cell held from frame to frame as the core holds it;
//  - coverDraw adds each disc to the slice before it and the one after, by
//    atomic adds of whole units (an emitter a dispatch).
// cover_cells.wgsl empties the cells and the box before and adds up the
// slices after, and cover_read.wgsl gives each particle its depth. It alone
// writes the
// particles: here they are only read, so that the covers of one emitter
// need not wait for each other.
// The units are integers, so neither the particles' order nor the
// threads' shows. Places are from the cover's origin, the instance's
// place, in binary32; what the map's lattice needs of the origin itself
// comes from the host as exact fractions (fractionOf).

// include: shared/record_fields.wgsl

@group(0) @binding(0) var<uniform> params: Records;
@group(0) @binding(1) var<storage, read> particles: array<u32>;
@group(0) @binding(2) var<storage, read> statistics: array<u32>;
@group(0) @binding(3) var<storage, read> grids: array<u32>;
// The emitter's discs, an array of the capacity each: the place in the
// light's frame (3), the radius (below 0 for a particle left out), the
// optical depth at its middle (below 0 for one that only reads).
@group(0) @binding(4) var<storage, read_write> recordWords: array<u32>;
// The cover's state, STATE_WORDS, then its cells, a slice after the other.
@group(0) @binding(5) var<storage, read_write> cover: array<atomic<u32>>;
@group(0) @binding(6) var<uniform> light: Cover;

// include: shared/cover.wgsl

fn stateFloat(w: u32) -> f32 {
    return bitcast<f32>(atomicLoad(&cover[w]));
}

fn storeFloat(w: u32, value: f32) {
    _ = atomicExchange(&cover[w], bitcast<u32>(value));
}

fn discAt(i: u32, k: u32) -> f32 {
    return bitcast<f32>(recordWords[k * light.room.x + i]);
}

fn cellAt(slice: u32, row: u32, column: u32) -> u32 {
    let side = light.head.x;
    return STATE_WORDS + (slice * side + row) * side + column;
}

// A binary32's key, ordered as the values are, and back.
fn keyFrom(value: f32) -> u32 {
    let bits = bitcast<u32>(value + 0.0);
    return bits ^ select(0x80000000u, 0xFFFFFFFFu, (bits >> 31u) != 0u);
}

fn valueFrom(key: u32) -> f32 {
    return bitcast<f32>(key ^ select(0xFFFFFFFFu, 0x80000000u, (key >> 31u) != 0u));
}

// The optical depth at the middle of a particle hiding a share of the
// light behind it, as the core's DepthOf.
fn depthOf(hidden: f32) -> f32 {
    let held = min(hidden, MAX_HIDDEN);
    return select(0.0, -log(1.0 - held), held > 0.0);
}

fn isFinite(x: f32) -> bool {
    return (bitcast<u32>(x) & 0x7F800000u) != 0x7F800000u;
}

@compute @workgroup_size(64, 1, 1)
fn coverDiscs(@builtin(global_invocation_id) id: vec3<u32>) {
    let live = statistics[0];
    for (var i = id.x; i < live; i += light.emitter.w * 64u) {
        let age = ageOf(i);
        let place = placeOf(i);
        let size = sizeOf(i, age) / params.scales.x;
        var at = vec3<f32>(0.0);
        for (var k = 0u; k < 3u; k++) {
            let a = light.axes[k];
            at[k] = place.x * a.x + place.y * a.y + place.z * a.z;
        }
        var radius = 0.25 * (abs(size.x) + abs(size.y));
        if (!(isFinite(at.x) && isFinite(at.y) && isFinite(at.z) && isFinite(radius))) {
            radius = -1.0;
        }
        var depth = -1.0;
        if (light.emitter.y == 0u) {
            depth = depthOf(colorOf(i, age).w * bitcast<f32>(light.emitter.z));
        }
        for (var k = 0u; k < 3u; k++) {
            recordWords[k * light.room.x + i] = bitcast<u32>(at[k]);
        }
        recordWords[3u * light.room.x + i] = bitcast<u32>(radius);
        recordWords[4u * light.room.x + i] = bitcast<u32>(depth);
        if (radius < 0.0 || depth < 0.0) {
            continue;
        }
        for (var k = 0u; k < 3u; k++) {
            let reach = select(0.0, radius, k < 2u && depth > 0.0);
            atomicMin(&cover[STATE_LOW + k], keyFrom(at[k] - reach));
            atomicMax(&cover[STATE_HIGH + k], keyFrom(at[k] + reach));
        }
    }
}

// 2^(step / 4), as the core's EdgeOf.
fn edgeOf(step: i32) -> f32 {
    return ldexp(QUARTERS[u32(step & 3)], step >> 2u);
}

// The least size step whose cell is at least an edge.
fn stepOf(edge: f32) -> i32 {
    var step = 4 * (i32((bitcast<u32>(edge) >> 23u) & 0xFFu) - 127);
    for (var k = 0; k < 4 && edgeOf(step) < edge; k++) {
        step += 1;
    }
    return clamp(step, LEAST_STEP, LARGEST_STEP);
}

// The share of a cell the origin lies past a whole one along edge k, for
// the cells in a length 2^(step / 4): the host's number for the quarter,
// a 64-bit mantissa times 2^exponent, shifted by the whole steps, less its
// whole part. Exact but for its rounding down to 24 bits.
fn fractionOf(k: u32, step: i32) -> f32 {
    let origin = light.origins[4u * k + u32(step & 3)];
    // The point stands this many bits up in the mantissa.
    let point = -(bitcast<i32>(origin.z) + (step >> 2u));
    var high = origin.y;
    var low = origin.x;
    if (point <= 0) {
        return 0.0;
    }
    if (point < 32) {
        return f32((low << u32(32 - point)) >> 8u) / 16777216.0;
    }
    if (point < 64) {
        let s = u32(point - 32);
        // The bits below the point, brought up against it.
        let top = select((high << (32u - s)) | (low >> s), low, s == 0u);
        return f32(top >> 8u) / 16777216.0;
    }
    let s = min(u32(point - 64), 31u);
    return f32(bitcast<u32>(bitcast<i32>(high) >> s) >> 8u) / 16777216.0;
}

@compute @workgroup_size(1, 1, 1)
fn coverFit() {
    var low = vec3<f32>(0.0);
    var high = vec3<f32>(0.0);
    if (light.head.z == 0u ||
        atomicLoad(&cover[STATE_LOW]) > atomicLoad(&cover[STATE_HIGH])) {
        _ = atomicExchange(&cover[STATE_STEP], 0u);
        return;
    }
    for (var k = 0u; k < 3u; k++) {
        low[k] = valueFrom(atomicLoad(&cover[STATE_LOW + k]));
        high[k] = valueFrom(atomicLoad(&cover[STATE_HIGH + k]));
    }
    let side = light.head.x;
    let span = max(high.x - low.x, high.y - low.y);
    let farthest = max(max(abs(low.x + light.far.x), abs(high.x + light.far.x)),
                       max(abs(low.y + light.far.y), abs(high.y + light.far.y)));
    let least = max(farthest * 9.094947e-13, 9.5367432e-07);
    let edge = max(span / f32(side - FREE_CELLS), least);
    let needed = stepOf(edge);
    let smaller = stepOf(edge / SHRINK_SHARE);
    let word = atomicLoad(&cover[STATE_STEP]);
    var step = bitcast<i32>(word) - STEP_BIAS;
    if (word == 0u || step < needed) {
        step = needed;
    } else if (smaller < step) {
        step = smaller;
    }
    _ = atomicExchange(&cover[STATE_STEP], bitcast<u32>(step + STEP_BIAS));
    let cells = edgeOf(-step);
    storeFloat(STATE_CELLS, cells);
    for (var k = 0u; k < 2u; k++) {
        let fraction = fractionOf(k, -step);
        let middle = 0.5 * low[k] + 0.5 * high[k];
        storeFloat(STATE_CORNER + k, floor(middle * cells + fraction) - 0.5 * f32(side));
        storeFloat(STATE_FRACTION + k, fraction);
    }
    storeFloat(STATE_NEAREST, low.z);
    storeFloat(STATE_LENGTH, high.z - low.z);
    _ = atomicExchange(&cover[STATE_FILLED], 1u);
}

// Adds units to a cell and holds it to the ceiling, past which each add is
// taken back to it at once. A card that runs over 56,000 invocations at a
// time may still have so many of the deepest between their add and this that
// the sum wraps. The one whose add wraps it, however often, sees less after
// than before, and lifts the cell to the ceiling again.
fn addUnits(at: u32, units: u32) {
    if (units == 0u) {
        return;
    }
    let before = atomicAdd(&cover[at], units);
    let after = before + units;
    if (after < before) {
        atomicMax(&cover[at], CEILING);
    } else if (after > CEILING) {
        atomicMin(&cover[at], CEILING);
    }
}

// Adds to a sum of two words.
fn addWide(at: u32, value: u32) {
    let before = atomicAdd(&cover[at], value);
    if (before + value < before) {
        atomicAdd(&cover[at + 1u], 1u);
    }
}

// Some invocations a disc (sim_cover.c's PartsOf), each every so many of its
// cells: the card waits for its longest invocation, and a wide disc on a
// large map has hundreds of cells.
@compute @workgroup_size(64, 1, 1)
fn coverDraw(@builtin(global_invocation_id) id: vec3<u32>) {
    let parts = light.room.y;
    let all = statistics[0] * parts;
    let side = light.head.x;
    if (atomicLoad(&cover[STATE_FILLED]) == 0u) {
        return;
    }
    for (var n = id.x; n < all; n += light.head.w * 64u) {
        let i = n / parts;
        let part = n % parts;
        if (discAt(i, 3u) < 0.0 || !(discAt(i, 4u) > 0.0)) {
            continue;
        }
        let drawn = drawnOf(i);
        if (part == 0u) {
            let whole = u32(drawn.units + 0.5);
            let width = 2.0 * discAt(i, 3u) * stateFloat(STATE_CELLS) / f32(side);
            addWide(STATE_UNITS, whole);
            addWide(STATE_WIDTHS, whole * u32(min(width, 1.0) * WIDTH_UNITS + 0.5));
        }
        let first = vec2<u32>(max(drawn.at - drawn.radius, vec2<f32>(1.0)));
        let last = vec2<u32>(clamp(drawn.at + drawn.radius, vec2<f32>(0.0), vec2<f32>(f32(side - 2u))));
        if (last.x < first.x) {
            continue;
        }
        // Along the rows, from one of the part's cells to its next: so many
        // rows and columns on, told once and not for each cell.
        let across = last.x - first.x + 1u;
        let columns = parts % across;
        let rows = parts / across;
        var column = first.x + part % across;
        var row = first.y + part / across;
        while (row <= last.y) {
            let units = unitsOf(drawn, column, row);
            let farther = u32(f32(units) * drawn.share);
            addUnits(cellAt(drawn.slice, row, column), units - farther);
            addUnits(cellAt(drawn.slice + 1u, row, column), farther);
            column += columns;
            row += rows;
            if (column > last.x) {
                column -= across;
                row += 1u;
            }
        }
    }
}
