// Vector arithmetic written out, each product and sum rounded on its own
// in the core's order (src/direction.h). Kernels call these, never WGSL's
// dot, cross, length, normalize, distance or mix: Metal's built-ins round
// otherwise than their written forms even with contraction off (#393),
// where the core and the other APIs agree. tools/gen_kernels.py --check
// refuses the built-ins.

fn dot3(a: vec3<f32>, b: vec3<f32>) -> f32 {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

fn dot4(a: vec4<f32>, b: vec4<f32>) -> f32 {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

fn cross3(a: vec3<f32>, b: vec3<f32>) -> vec3<f32> {
    return vec3<f32>(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
