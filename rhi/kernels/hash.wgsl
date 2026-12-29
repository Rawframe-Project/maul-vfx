// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The two hashes of src/random.h: each invocation hashes (i, 3 i, 7 i,
// 0x9E3779B9) for its index i into words[i], as a draw's in the buffer's
// first half and as a lattice's place in its second, the words the GPU
// part's tests hold to the CPU's bit for bit.

@group(0) @binding(0) var<storage, read_write> words: array<vec4<u32>>;

// include: shared/hash_words.wgsl

@compute @workgroup_size(64, 1, 1)
fn hash(@builtin(global_invocation_id) id: vec3<u32>) {
    let i = id.x;
    if (i >= arrayLength(&words)) {
        return;
    }
    let v = vec4<u32>(i, i * 3u, i * 7u, 0x9E3779B9u);
    if (i < arrayLength(&words) / 2u) {
        words[i] = hashWords(v);
    } else {
        words[i] = hashPlace(v);
    }
}
