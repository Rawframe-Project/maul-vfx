// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a cover's map needs before and after cover.wgsl draws in it, apart
// from that kernel, since these need no atomic words:
//  - coverClear empties the cells and the body's box, but keeps the size of
//    cell the map holds from frame to frame;
//  - coverSum adds to each slice all nearer the light (as the core's
//    SumSlices, src/cover_step.c), an invocation a column of cells.

@group(0) @binding(0) var<uniform> light: Cover;
@group(0) @binding(1) var<storage, read_write> cover: array<u32>;

// include: shared/cover_numbers.wgsl

@compute @workgroup_size(256, 1, 1)
fn coverClear(@builtin(global_invocation_id) id: vec3<u32>) {
    if (id.x < STATE_WORDS && id.x != STATE_STEP) {
        // The box's least above its most.
        cover[id.x] = select(0u, 0xFFFFFFFFu, id.x < STATE_HIGH);
    }
    if (id.x < light.head.x * light.head.x * light.head.y) {
        cover[STATE_WORDS + id.x] = 0u;
    }
}

@compute @workgroup_size(64, 1, 1)
fn coverSum(@builtin(global_invocation_id) id: vec3<u32>) {
    let slice = light.head.x * light.head.x;
    if (id.x >= slice) {
        return;
    }
    var sum = 0u;
    for (var s = 0u; s < light.head.y; s++) {
        let at = STATE_WORDS + s * slice + id.x;
        let held = min(cover[at], CEILING);
        sum = min(sum + held, CEILING);
        cover[at] = sum;
    }
}
