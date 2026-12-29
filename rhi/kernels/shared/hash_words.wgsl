// The hash of four words that every random draw comes from (hashWords), and
// that of a place in a lattice, a round shorter (hashPlace), as the core
// computes them (src/random.h, which says why), for the kernels that splice
// them in.

fn mixWords(v: vec4<u32>) -> vec4<u32> {
    var r = (v ^ (v >> vec4<u32>(16u))) * 0x1082276Bu;
    r.x += r.w;
    r.y += r.x;
    r.z += r.y;
    r.w += r.z;
    return r;
}

const HASH_START: vec4<u32> = vec4<u32>(0x9E3779B9u, 0x7F4A7C15u, 0xF39CC060u, 0x5CEDC834u);

fn hashPlace(start: vec4<u32>) -> vec4<u32> {
    let r = mixWords(mixWords(mixWords(start + HASH_START)));
    return r ^ (r >> vec4<u32>(15u));
}

fn hashWords(start: vec4<u32>) -> vec4<u32> {
    let v = start + HASH_START;
    let r = mixWords(mixWords(mixWords(mixWords(v))));
    return r ^ (r >> vec4<u32>(15u));
}
