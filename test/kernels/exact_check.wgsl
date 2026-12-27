// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The kernels' exact arithmetic (rhi/kernels/shared/exact.wgsl) on the
// device, for test_rhi_kernels to hold against the core's: each element
// four words, two in and two out (eight for remainders apart).

// include: shared/vector.wgsl
// include: shared/exact.wgsl
// include: shared/drag.wgsl
// include: shared/finite.wgsl
// include: shared/speed.wgsl
// include: shared/sincos.wgsl
// include: shared/air.wgsl
// include: shared/length.wgsl
// include: shared/gas_lift.wgsl
// include: shared/cell_floor.wgsl
// include: shared/held_middle.wgsl

const RECIPROCALS: u32 = 0u;
const QUOTIENTS: u32 = 1u;
const CONVERSIONS: u32 = 2u;
const LIFE_TICKS: u32 = 3u;
const SUMS: u32 = 4u;
const REMAINDERS: u32 = 5u;
const RATIOS: u32 = 6u;
const REMAINDERS_APART: u32 = 7u;
const DRAG_FACTORS: u32 = 8u;
const HELD_SPEEDS: u32 = 9u;
const CLASSES: u32 = 10u;
const SINES: u32 = 11u;
const AIR_SHARES: u32 = 12u;
const CROSS_EDGES: u32 = 13u;
const GAS_LIFTS: u32 = 14u;
const LENGTHS: u32 = 15u;
const CELLS: u32 = 16u;
const HELD_MIDDLES: u32 = 17u;
const ROOTS: u32 = 18u;

// What is checked; the first significand of reciprocals; the elements;
// the workgroups dispatched.
struct Root {
    mode: u32,
    first: u32,
    count: u32,
    groups: u32,
}

var<immediate> root: Root;

@group(0) @binding(0) var<storage, read_write> words: array<u32>;

// A division and a square root as tools/gen_kernels.py makes them exact,
// a number's and a vector's.
// exact: divided, dividedAll, rootOf
fn divided(a: f32, b: f32) -> f32 {
    return a / b;
}
fn dividedAll(a: vec3<f32>, b: f32) -> vec3<f32> {
    return a / b;
}
fn rootOf(x: f32) -> f32 {
    return sqrt(x);
}

// Reciprocals: 1 over each significand of [1, 2) from first, its bits
// out. Quotients: in a and b, out a / b by divide, then by `/`, a below 0
// for an odd element (0 where a vector's gives another). Conversions: in a
// 64-bit count, out its binary32. Life ticks: in an inverse life, out the ticks it
// lives (two words), the search started as many values a count rounds to
// from its estimate as the second in-word says (signed). Sums: in two 32-bit halves of 64-bit numbers a (low
// words) and b (high words) as a = (w0, w2), b = (w1, w3); out a + b in
// w0 and w2, a - b in w1 and w3. Remainders: in x (w0, w1) and d (w2,
// w3), out x % d in w0 and w1. Remainders apart: eight words an element,
// in x (w0, w1) and d (w2, w3), out x % d in w4 and w5, w6 and w7 never
// written. Ratios: in n (w0, w1) and d (w2, w3), out n / d as binary32
// in w0. Drag factors (shared/drag.wgsl): in a drag (w0) and seconds
// (w1), out the decay in w0, the carry in w2 and the push in w3. Held
// speeds (shared/speed.wgsl): eight words an element, in a velocity (w0
// to w2) and a bound (w3), out the held velocity in w4 to w6. Classes
// (shared/finite.wgsl): in a float (w0), out whether it is finite (w1)
// and whether it is a NaN (w2), 1 or 0, and in w3 areFinite (bits 0 to
// 2) and areNan (bits 3 to 5) of a vector of ones with the float in
// component e % 3. Sines (shared/sincos.wgsl): in an angle (w0), out its
// sine (w1) and cosine (w2). Air shares (shared/air.wgsl): eight words an
// element, in a coefficient (w0), half an area (w1), whether it is scaled
// (w2, 1 or 0), a speed (w3) and a substep (w4), out the share in w5.
// Cross edges (shared/air.wgsl, shared/length.wgsl): sixteen words an
// element, in two edges (w0 to w2, w3 to w5), out their cross product (w6
// to w8), whether it was scaled (w9, 1 or 0) and its length (w10). Gas
// lifts (shared/gas_lift.wgsl): eight words an element, in a density
// weight (w0), a density (w1), a heat lift (w2) and a temperature (w3),
// out the buoyant factor in w4. Lengths (shared/length.wgsl): in a vector
// (w0 to w2), out its length in w3. Cells (shared/cell_floor.wgsl): in a
// place (w0) and a cell's inverse (w1), out the cell in w2. Held middles
// (shared/held_middle.wgsl): in three moments, largest first (w0 to w2),
// out the held middle in w3. Roots: in a number (w0), out its root in w1.
@compute @workgroup_size(64, 1, 1)
fn check(@builtin(global_invocation_id) id: vec3<u32>) {
    for (var e = id.x; e < root.count; e += root.groups * 64u) {
        let w = 4u * e;
        switch (root.mode) {
            case RECIPROCALS: {
                let x = bitcast<f32>(0x3F800000u | (root.first + e));
                words[w + 2u] = bitcast<u32>(divide(1.0, x));
            }
            case QUOTIENTS: {
                words[w + 2u] = bitcast<u32>(divide(bitcast<f32>(words[w]),
                                                    bitcast<f32>(words[w + 1u])));
                let b = bitcast<f32>(words[w + 1u]);
                let a = select(1.0, -1.0, (e & 1u) == 1u) * bitcast<f32>(words[w]);
                let alone = divided(a, b);
                let three = dividedAll(vec3<f32>(a, b, a), b);
                let same = alone == three.x && three.y == 1.0 && alone == three.z;
                words[w + 3u] = select(0u, bitcast<u32>(alone), same);
            }
            case ROOTS: {
                words[w + 1u] = bitcast<u32>(rootOf(bitcast<f32>(words[w])));
            }
            case CONVERSIONS: {
                words[w + 2u] = bitcast<u32>(nearestFloat(words[w], words[w + 1u]));
            }
            case LIFE_TICKS: {
                // The search started its in-word's values a count rounds
                // to away from its estimate, as a coarser division would.
                let inverse = bitcast<f32>(words[w]);
                var start = max(ceil(1048576.0 / inverse), 1.0);
                let away = bitcast<i32>(words[w + 1u]);
                for (var k = 0; k < abs(away); k++) {
                    start = select(nextCount(start), max(previousCount(start), 1.0), away < 0);
                }
                let ticks = lifeTicksFrom(inverse, start);
                words[w + 2u] = ticks.x;
                words[w + 3u] = ticks.y;
            }
            case REMAINDERS: {
                let r = remainder64(vec2<u32>(words[w], words[w + 1u]),
                                    vec2<u32>(words[w + 2u], words[w + 3u]));
                words[w] = r.x;
                words[w + 1u] = r.y;
            }
            case REMAINDERS_APART: {
                let a = 2u * w;
                let r = remainder64(vec2<u32>(words[a], words[a + 1u]),
                                    vec2<u32>(words[a + 2u], words[a + 3u]));
                words[a + 4u] = r.x;
                words[a + 5u] = r.y;
            }
            case RATIOS: {
                words[w] = bitcast<u32>(ratio(vec2<u32>(words[w], words[w + 1u]),
                                              vec2<u32>(words[w + 2u], words[w + 3u])));
            }
            case CLASSES: {
                let x = bitcast<f32>(words[w]);
                words[w + 1u] = select(0u, 1u, isFinite(x));
                words[w + 2u] = select(0u, 1u, isNan(x));
                var v = vec3<f32>(1.0);
                v[e % 3u] = x;
                let finite = select(vec3<u32>(0u), vec3<u32>(1u, 2u, 4u), areFinite(v));
                let nan = select(vec3<u32>(0u), vec3<u32>(8u, 16u, 32u), areNan(v));
                words[w + 3u] = finite.x | finite.y | finite.z | nan.x | nan.y | nan.z;
            }
            case LENGTHS: {
                words[w + 3u] = bitcast<u32>(lengthOf(vec3<f32>(bitcast<f32>(words[w]),
                                                                bitcast<f32>(words[w + 1u]),
                                                                bitcast<f32>(words[w + 2u]))));
            }
            case CELLS: {
                words[w + 2u] = bitcast<u32>(cellOf(bitcast<f32>(words[w]),
                                                    bitcast<f32>(words[w + 1u])));
            }
            case HELD_MIDDLES: {
                words[w + 3u] = bitcast<u32>(heldMiddle(vec3<f32>(bitcast<f32>(words[w]),
                                                                  bitcast<f32>(words[w + 1u]),
                                                                  bitcast<f32>(words[w + 2u]))));
            }
            case SINES: {
                let sc = sinCos(bitcast<f32>(words[w]));
                words[w + 1u] = bitcast<u32>(sc.x);
                words[w + 2u] = bitcast<u32>(sc.y);
            }
            case GAS_LIFTS: {
                let a = 2u * w;
                words[a + 4u] = bitcast<u32>(gasLift(bitcast<f32>(words[a]),
                                                     bitcast<f32>(words[a + 1u]),
                                                     bitcast<f32>(words[a + 2u]),
                                                     bitcast<f32>(words[a + 3u])));
            }
            case CROSS_EDGES: {
                let a = 4u * w;
                let e1 = vec3<f32>(bitcast<f32>(words[a]), bitcast<f32>(words[a + 1u]),
                                   bitcast<f32>(words[a + 2u]));
                let e2 = vec3<f32>(bitcast<f32>(words[a + 3u]), bitcast<f32>(words[a + 4u]),
                                   bitcast<f32>(words[a + 5u]));
                let n = crossEdges(e1, e2);
                words[a + 6u] = bitcast<u32>(n.x);
                words[a + 7u] = bitcast<u32>(n.y);
                words[a + 8u] = bitcast<u32>(n.z);
                words[a + 9u] = select(0u, 1u, n.w != 0.0);
                words[a + 10u] = bitcast<u32>(lengthOf(n.xyz));
            }
            case AIR_SHARES: {
                let a = 2u * w;
                let share = airShare(bitcast<f32>(words[a]), bitcast<f32>(words[a + 1u]),
                                     words[a + 2u] != 0u, bitcast<f32>(words[a + 3u]),
                                     bitcast<f32>(words[a + 4u]));
                words[a + 5u] = bitcast<u32>(share);
            }
            case HELD_SPEEDS: {
                let a = 2u * w;
                let v = vec3<f32>(bitcast<f32>(words[a]), bitcast<f32>(words[a + 1u]),
                                  bitcast<f32>(words[a + 2u]));
                let held = heldSpeed(v, bitcast<f32>(words[a + 3u]));
                words[a + 4u] = bitcast<u32>(held.x);
                words[a + 5u] = bitcast<u32>(held.y);
                words[a + 6u] = bitcast<u32>(held.z);
            }
            case DRAG_FACTORS: {
                let f = factors(bitcast<f32>(words[w]), bitcast<f32>(words[w + 1u]));
                words[w] = bitcast<u32>(f.x);
                words[w + 2u] = bitcast<u32>(f.y);
                words[w + 3u] = bitcast<u32>(f.z);
            }
            case SUMS, default: {
                let a = vec2<u32>(words[w], words[w + 2u]);
                let b = vec2<u32>(words[w + 1u], words[w + 3u]);
                let sum = add64(a, b);
                let difference = subtract64(a, b);
                words[w] = sum.x;
                words[w + 2u] = sum.y;
                words[w + 1u] = difference.x;
                words[w + 3u] = difference.y;
            }
        }
    }
}
