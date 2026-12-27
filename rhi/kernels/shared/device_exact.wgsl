// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A division and a square root rounded correctly, for a kernel's Vulkan
// and D3D12 forms: a driver may leave its own units in the last place off.
// tools/gen_kernels.py puts these two before a kernel that has a line
// "// exact:" and calls them for each `/` and `sqrt` of the functions the
// line names. Metal's precise functions round both correctly. No kernel
// includes this file. Neither has a branch or a loop, since a driver
// compiles each call in its place.

// a / b as the core's division gives it, for normal a and b, b below 2^126
// in size, where Vulkan and WGSL bound the device's error, and a quotient
// from 2^-125 to below 2^127; any other the device's own.
// The significands say which power of two the exact quotient lies in, and
// it rounds to a number there. The device's quotient, within 2.5 units in
// the last place, is held to that power's numbers and moved to the nearest
// by what it leaves of a: a 2^s - q b in units of the significands, a few
// b at most, so its low 32 bits hold it. Each comparison below is a unit's
// move, and a tie cannot be.
fn deviceQuotient(a: f32, b: f32) -> f32 {
    let q = a / b;
    let x = bitcast<u32>(a);
    let y = bitcast<u32>(b);
    let ex = (x >> 23u) & 0xFFu;
    let ey = (y >> 23u) & 0xFFu;
    let n = (x & 0x007FFFFFu) | 0x00800000u;
    let d = (y & 0x007FFFFFu) | 0x00800000u;
    let less = select(0u, 1u, n < d);
    let exponent = ex + 127u - ey - less;
    let low = exponent << 23u;
    let held = clamp(bitcast<u32>(q) & 0x7FFFFFFFu, low, low | 0x007FFFFFu);
    let left = 2 * bitcast<i32>((n << (23u + less)) - ((held & 0x007FFFFFu) | 0x00800000u) * d);
    let unit = i32(d);
    let moved = select(0, 1, left > unit) + select(0, 1, left > 3 * unit) +
                select(0, 1, left > 5 * unit) - select(0, 1, left < -unit) -
                select(0, 1, left < -3 * unit) - select(0, 1, left < -5 * unit);
    let exact = ((x ^ y) & 0x80000000u) | (held + bitcast<u32>(moved));
    let known = ex - 1u < 254u && ey - 1u < 252u && exponent - 2u < 252u;
    return select(q, bitcast<f32>(exact), known);
}

// The square root of x correctly rounded, for positive normal x; any
// other the device's own. The device's root, held to the power of two the
// exact one lies in, is moved to the nearest number by what its square
// leaves of x, x 2^s - q^2 in units of the significands, a few q at most,
// so its low 32 bits hold it: q + k - 1/2 squares to q^2 + (2 k - 1) q +
// (k - 1/2)^2, so each comparison below is a unit's move, four at most
// either way. A root is never halfway between two numbers, and the
// largest significand's rounds to one below 2, so it stays in that power.
fn deviceRoot(x: f32) -> f32 {
    let device = sqrt(x);
    let power = bitcast<u32>(x) >> 23u;
    let exponent = (power + 127u) >> 1u;
    let low = exponent << 23u;
    let held = clamp(bitcast<u32>(device), low, low | 0x007FFFFFu);
    let q = (held & 0x007FFFFFu) | 0x00800000u;
    let n = ((bitcast<u32>(x) & 0x007FFFFFu) | 0x00800000u) <<
            ((power + 150u - 2u * exponent) & 31u);
    let left = bitcast<i32>(n - q * q);
    let r = i32(q);
    let moved = select(0, 1, left > r) + select(0, 1, left > 3 * r + 2) +
                select(0, 1, left > 5 * r + 6) + select(0, 1, left > 7 * r + 12) -
                select(0, 1, left <= -r) - select(0, 1, left <= 2 - 3 * r) -
                select(0, 1, left <= 6 - 5 * r) - select(0, 1, left <= 12 - 7 * r);
    return select(device, bitcast<f32>(held + bitcast<u32>(moved)), power - 1u < 254u);
}
