// A cover's numbers and the words of its state, which every kernel of the
// covers reads (cover.wgsl, cover_cells.wgsl, cover_read.wgsl).

struct Cover {
    // The cells a side, the slices, whether there is a light, the
    // workgroups of the pass that draws.
    head: vec4<u32>,
    // The first word of the emitter's cover in its particles, whether it
    // hides nothing, what it hides (binary32 bits), the workgroups of the
    // particles' passes.
    emitter: vec4<u32>,
    // Along the map's edges and away from the light, unit vectors.
    axes: array<vec4<f32>, 3>,
    // The origin along the two edges, times the four quarter steps of the
    // cells in a length: the mantissa (two words, two's complement) and
    // the exponent.
    origins: array<vec4<u32>, 8>,
    // How far the origin is along them, for the least cell.
    far: vec4<f32>,
    // The emitter's capacity, the invocations that draw a disc, unused.
    room: vec4<u32>,
}

// The state's words: the box's least (3) and most (3) as ordered keys; the
// size step plus STEP_BIAS, 0 for none yet; whether the map holds a body;
// then binary32: the cells in a length, the corner in cells less the
// origin's whole cells (2), the origin's fractions of a cell (2), the
// nearest place along the light and the length to the farthest; the sums
// of the discs' units, and of the units times the diameters, two words each.
const STATE_WORDS: u32 = 32u;
const STATE_LOW: u32 = 0u;
const STATE_HIGH: u32 = 3u;
const STATE_STEP: u32 = 6u;
const STATE_FILLED: u32 = 7u;
const STATE_CELLS: u32 = 8u;
const STATE_CORNER: u32 = 9u;
const STATE_FRACTION: u32 = 11u;
const STATE_NEAREST: u32 = 13u;
const STATE_LENGTH: u32 = 14u;
const STATE_UNITS: u32 = 16u;
const STATE_WIDTHS: u32 = 18u;

const STEP_BIAS: i32 = 1024;
const LEAST_STEP: i32 = -80;
const LARGEST_STEP: i32 = 500;

const UNITS: f32 = 16384.0;
const CEILING: u32 = 16777216u;
const MAX_HIDDEN: f32 = 0.99;
const LEAST_RADIUS: f32 = 1.5;
const FREE_CELLS: u32 = 7u;
const SHRINK_SHARE: f32 = 0.8;
// A diameter in the sums: this many to the map's side.
const WIDTH_UNITS: f32 = 16384.0;

// 2 to a quarter: 0, 1, 2 and 3 of them.
const QUARTERS: vec4<f32> = vec4<f32>(1.0, 1.1892071, 1.4142135, 1.6817929);
