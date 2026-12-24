// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A cover's map for the shadow on the ground, written into a host's buffer
// as the core's mvfxInstance_ReadCover (src/cover_read.c): a word a cell,
// the body's depth in it and that depth times its mean distance, two half
// floats; and where it lies, one entry of a second buffer.

// include: shared/formats.wgsl

struct Ground {
    // The cells a side, the slices, the first word of the cells and of the
    // entry in the host's buffers.
    head: vec4<u32>,
    // Whether the map was ever worked out, unused.
    flags: vec4<u32>,
    // Along the map's edges and away from the light, unit vectors.
    axes: array<vec4<f32>, 3>,
    // The place the map is told from, less the host's origin.
    offset: vec4<f32>,
}

@group(0) @binding(0) var<uniform> ground: Ground;
// The cover's state, STATE_WORDS, then its cells (cover.wgsl).
@group(0) @binding(1) var<storage, read> cover: array<u32>;
@group(0) @binding(2) var<storage, read_write> cells: array<u32>;
@group(0) @binding(3) var<storage, read_write> entries: array<vec4<f32>>;

// The state's words this reads, as cover.wgsl's.
const STATE_WORDS: u32 = 32u;
const STATE_FILLED: u32 = 7u;
const STATE_CELLS: u32 = 8u;
const STATE_CORNER: u32 = 9u;
const STATE_FRACTION: u32 = 11u;
const STATE_NEAREST: u32 = 13u;
const STATE_LENGTH: u32 = 14u;

const UNITS: f32 = 16384.0;
// MVFX_MAX_COVER_DEPTH.
const MOST_DEPTH: f32 = 32.0;

fn stateFloat(w: u32) -> f32 {
    return bitcast<f32>(cover[w]);
}

// Where the map lies: its corner, its edges and the way along the light,
// zeros for one that holds no body.
fn writeEntry(filled: bool) {
    let at = ground.head.w;
    let side = f32(ground.head.x);
    if (!filled) {
        for (var k = 0u; k < 4u; k++) {
            entries[at + k] = vec4<f32>(0.0, 0.0, 0.0, select(0.0, side, k == 1u));
        }
        return;
    }
    let x = ground.axes[0].xyz;
    let y = ground.axes[1].xyz;
    let z = ground.axes[2].xyz;
    let cell = 1.0 / stateFloat(STATE_CELLS);
    let left = (stateFloat(STATE_CORNER) - stateFloat(STATE_FRACTION)) * cell;
    let low = (stateFloat(STATE_CORNER + 1u) - stateFloat(STATE_FRACTION + 1u)) * cell;
    let corner = ground.offset.xyz + x * left + y * low + z * stateFloat(STATE_NEAREST);
    entries[at] = vec4<f32>(corner, 1.0);
    entries[at + 1u] = vec4<f32>(x * (side * cell), side);
    entries[at + 2u] = vec4<f32>(y * (side * cell), 0.0);
    entries[at + 3u] = vec4<f32>(z * stateFloat(STATE_LENGTH), 0.0);
}

@compute @workgroup_size(64, 1, 1)
fn coverMap(@builtin(global_invocation_id) id: vec3<u32>) {
    let slice = ground.head.x * ground.head.x;
    let last = ground.head.y - 1u;
    let filled = ground.flags.x != 0u && cover[STATE_FILLED] != 0u;
    if (id.x == 0u) {
        writeEntry(filled);
    }
    if (id.x >= slice) {
        return;
    }
    var word = 0u;
    let whole = cover[STATE_WORDS + last * slice + id.x];
    if (filled && whole != 0u) {
        // At most 63 slices of 2^24 units.
        var sums = 0u;
        for (var s = 0u; s < last; s++) {
            sums += cover[STATE_WORDS + s * slice + id.x];
        }
        let mean = 1.0 - f32(sums) / (f32(whole) * f32(last));
        let depth = min(f32(whole) / UNITS, MOST_DEPTH);
        word = halfOf(depth) | (halfOf(depth * mean) << 16u);
    }
    cells[ground.head.z + id.x] = word;
}
