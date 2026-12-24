// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Each particle's depth in a cover, read from the map that cover.wgsl
// worked out, into its words (as the core's src/cover_step.c): coverRead,
// an emitter a dispatch.

@group(0) @binding(0) var<uniform> light: Cover;
@group(0) @binding(1) var<storage, read> statistics: array<u32>;
// The emitter's discs and the cover's state and cells, as in cover.wgsl.
@group(0) @binding(2) var<storage, read> discs: array<u32>;
@group(0) @binding(3) var<storage, read> cover: array<u32>;
@group(0) @binding(4) var<storage, read_write> particles: array<u32>;

// include: shared/cover.wgsl

fn stateFloat(w: u32) -> f32 {
    return bitcast<f32>(cover[w]);
}

fn discAt(i: u32, k: u32) -> f32 {
    return bitcast<f32>(discs[k * light.room.x + i]);
}

fn cellAt(slice: u32, row: u32, column: u32) -> u32 {
    let side = light.head.x;
    return STATE_WORDS + (slice * side + row) * side + column;
}

fn levelAt(slice: u32, row: u32, column: u32) -> f32 {
    return f32(cover[cellAt(slice, row, column)]);
}

// The depth between a disc and the light, as the core's CoverAt.
fn coverAt(drawn: Drawn) -> f32 {
    let p = drawn.at - vec2<f32>(0.5);
    let edge = f32(light.head.x - 1u);
    if (!(p.x >= 0.0 && p.y >= 0.0 && p.x < edge && p.y < edge)) {
        return 0.0;
    }
    let cell = vec2<u32>(p);
    let way = p - vec2<f32>(cell);
    var sum = 0.0;
    for (var corner = 0u; corner < 4u; corner++) {
        let column = cell.x + (corner & 1u);
        let row = cell.y + (corner >> 1u);
        var nearer = 0.0;
        if (drawn.slice > 0u) {
            nearer = levelAt(drawn.slice - 1u, row, column);
        }
        let depth = 0.5 * ((1.0 - drawn.share) * nearer + levelAt(drawn.slice, row, column) +
                           drawn.share * levelAt(drawn.slice + 1u, row, column));
        let own = 0.5 * f32(unitsOf(drawn, column, row));
        let weight = select(1.0 - way.x, way.x, (corner & 1u) != 0u) *
                     select(1.0 - way.y, way.y, (corner >> 1u) != 0u);
        sum += weight * (depth - own);
    }
    return max(sum, 0.0) / UNITS;
}

// The depth between a place that only reads and the light, as the core's
// ReadAt.
fn readAt(i: u32) -> f32 {
    let cells = stateFloat(STATE_CELLS);
    let length = stateFloat(STATE_LENGTH);
    let last = select(0u, light.head.y - 1u, length > 0.0);
    let apart = select(0.0, length / f32(max(last, 1u)), last > 0u);
    let units = f32(cover[STATE_UNITS + 1u]) * 4294967296.0 +
                f32(cover[STATE_UNITS]);
    let widths = f32(cover[STATE_WIDTHS + 1u]) * 4294967296.0 +
                 f32(cover[STATE_WIDTHS]);
    let side = f32(light.head.x);
    let width = select(0.0, widths / units * (side / WIDTH_UNITS) / cells, units > 0.0);
    let half = max(apart, 0.5 * width);
    var p = vec2<f32>(0.0);
    for (var k = 0u; k < 2u; k++) {
        p[k] = discAt(i, k) * cells + stateFloat(STATE_FRACTION + k) -
               stateFloat(STATE_CORNER + k) - 0.5;
    }
    if (!(p.x >= 0.0 && p.y >= 0.0 && p.x < side - 1.0 && p.y < side - 1.0 && half > 0.0)) {
        return 0.0;
    }
    let cell = vec2<u32>(p);
    let way = p - vec2<f32>(cell);
    let past = discAt(i, 2u) - stateFloat(STATE_NEAREST);
    var whole = 0u;
    if (last > 0u) {
        let place = (past - half) / apart;
        whole = u32(select(0.0, min(place, f32(last)), place >= 0.0));
    }
    var sum = 0.0;
    var nearer = 0.0;
    for (var s = whole; s <= last; s++) {
        let share = 0.5 + 0.5 * (past - f32(s) * apart) / half;
        if (!(share > 0.0)) {
            break;
        }
        let above = (1.0 - way.x) * levelAt(s, cell.y, cell.x) +
                    way.x * levelAt(s, cell.y, cell.x + 1u);
        let below = (1.0 - way.x) * levelAt(s, cell.y + 1u, cell.x) +
                    way.x * levelAt(s, cell.y + 1u, cell.x + 1u);
        let level = (1.0 - way.y) * above + way.y * below;
        sum += min(share, 1.0) * (level - nearer);
        nearer = level;
    }
    return sum / UNITS;
}

@compute @workgroup_size(64, 1, 1)
fn coverRead(@builtin(global_invocation_id) id: vec3<u32>) {
    let live = statistics[0];
    let filled = cover[STATE_FILLED] != 0u;
    for (var i = id.x; i < live; i += light.emitter.w * 64u) {
        var value = 0.0;
        if (filled && discAt(i, 3u) >= 0.0) {
            if (discAt(i, 4u) < 0.0) {
                value = readAt(i);
            } else {
                value = coverAt(drawnOf(i));
            }
        }
        particles[light.emitter.x * light.room.x + i] = bitcast<u32>(value);
    }
}
