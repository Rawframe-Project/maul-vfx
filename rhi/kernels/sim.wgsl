// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// An emitter's step on the GPU: update, room, then the survivors and the
// births kept in order by a scan in three passes (reduce, offsets,
// scatter), and their box measured. Particles are arrays of the capacity
// in one buffer of words: the emitter's values as the CPU path stores
// them, then the death tick (2) and whether it outlives the step, each
// value's first word given by the step's numbers (Words).

// A word of a value the emitter does not store.
const NONE: u32 = 0xFFFFFFFFu;
const CHUNK: u32 = 256u;
// The elements an invocation of the scan's reduce and scatter takes, in a
// row; a workgroup's block is CHUNK times as many.
const ITEMS: u32 = 4u;
const BLOCK: u32 = CHUNK * ITEMS;
const TWO_PI: f32 = 6.28318530717958647692;

// include: shared/vector.wgsl
// include: shared/exact.wgsl

// include: shared/finite.wgsl

// include: shared/sincos.wgsl

const SHAPE_SALT: u32 = 0x53484150u;
const VELOCITY_SALT: u32 = 0x56454C4Fu;
const SIZE_SALT: u32 = 0x53495A45u;
const COLOR_SALT: u32 = 0x434F4C52u;
const FRAME_SALT: u32 = 0x46524D45u;
const CUSTOM_SALT: u32 = 0x43555354u;
const MESH_SALT: u32 = 0x4D455348u;
const ANGLE_SALT: u32 = 0x414E474Cu;
const SPIN_SALT: u32 = 0x5350494Eu;
const ORIENTATION_SALT: u32 = 0x4F524E54u;
const ANGULAR_SALT: u32 = 0x414E4755u;
const DRAG_SALT: u32 = 0x44524147u;
const LIFE_SALT: u32 = 0x4C494645u;
const EVENT_SALT: u32 = 0x45564E54u;

// include: shared/force_numbers.wgsl

// include: shared/collider_numbers.wgsl
// include: shared/speed.wgsl
// include: shared/length.wgsl
// include: shared/air.wgsl
// include: shared/held_middle.wgsl

// The depth image as resolved for the step: whether it is met, its size
// and the samples a step takes at most; whether it is reversed, whether
// leaving it kills, whether a normal image is given; the radius and the
// thickness in the particles' space; the turn of its normals into the
// particles' space; the maps between the particles' space and clip space.
struct Depth {
    head: vec4<u32>,
    modes: vec4<u32>,
    sizes: vec4<f32>,
    normalTurn: vec4<f32>,
    toClip: mat4x4<f32>,
    fromClip: mat4x4<f32>,
}

// Where a particle's values are among its words: each one's first word
// (NONE for one the emitter does not store); the emitter's arrays, after
// which come the death tick's two words and whether it outlives the step
// (death and alive); its neighbor count, center and velocity, unused.
struct Words {
    place: u32,
    velocity: u32,
    serial: u32,
    birth: u32,
    inverseLife: u32,
    collisions: u32,
    death: u32,
    alive: u32,
    size: u32,
    color: u32,
    angle: u32,
    spin: u32,
    orientation: u32,
    angular: u32,
    frame: u32,
    drag: u32,
    mesh: u32,
    count: u32,
    ribbon: u32,
    ribbonDistance: u32,
    custom: array<vec4<u32>, 2>,
    neighbors: vec4<u32>,
}

// A value source as compiled (mvfxSourceView): its kind, whether one
// draw serves every component, its components and parameter; its baked
// curve's and gradient's first words in the grids buffer (NONE for
// none); its bounds.
struct Source {
    modes: vec4<u32>,
    tables: vec4<u32>,
    low: vec4<f32>,
    high: vec4<f32>,
}

// A kill rule as resolved (mvfxPlannedKillRule): its kind, the
// collisions that kill, its least age in ticks (two words); its center
// and radius; its half sizes and speed; its rotation; its normal.
struct KillRule {
    modes: vec4<u32>,
    center: vec4<f32>,
    half: vec4<f32>,
    rotation: vec4<f32>,
    normal: vec4<f32>,
}

struct Step {
    // capacity, births, the plan's ticks, the instance's seed
    counts: vec4<u32>,
    // the plan's start (two words), the emitter's index, its space (0 for
    // the world)
    start: vec4<u32>,
    // the velocity's mode, the shape's kind, update's workgroups, the
    // ribbon counter after the host's breaks
    modes: vec4<u32>,
    // the anchors' shift, rounded to binary32; the share of the instance's
    // velocity inherited
    shift: vec4<f32>,
    // the step's drag factors over the plan: decay, carry, push; the drag
    factors: vec4<f32>,
    // gravity in the particles' space, its size
    gravity: vec4<f32>,
    // the shape's matrix's rows, its offset and radius, its thickness
    shapeRow0: vec4<f32>,
    shapeRow1: vec4<f32>,
    shapeRow2: vec4<f32>,
    shapeOffset: vec4<f32>,
    shapeExtra: vec4<f32>,
    // the velocity's direction and cone cosine, tangents with randomize
    // in the first; unused
    direction: vec4<f32>,
    tangentA: vec4<f32>,
    tangentB: vec4<f32>,
    unusedVelocity: vec4<f32>,
    // the instance at the plan's start and end: origin from the anchor
    // after, scale; rotations; its velocity
    fromOrigin: vec4<f32>,
    fromRotation: vec4<f32>,
    toOrigin: vec4<f32>,
    toRotation: vec4<f32>,
    instanceVelocity: vec4<f32>,
    // the forces' count, whether any kills, the drag every particle has
    // (binary32 bits); always 0: turns adds it to loops' counts to hide
    // them, so any other value runs those loops past their ends
    forceHead: vec4<u32>,
    forces: array<Force, 8>,
    fields: array<Field, 8>,
    // the colliders' count, whether a contact kills, whether it meets
    // anything (colliders or a depth image), the drag a second along a
    // surface of a particle lying on it (binary32 bits; SLIDE_HOLDS for a
    // friction of 1); the response:
    // restitution, friction, life loss, rest speed
    collisionHead: vec4<u32>,
    response: vec4<f32>,
    depth: Depth,
    colliders: array<Collider, 16>,
    words: Words,
    // The instance's parameters.
    parameters: array<vec4<f32>, 16>,
    // The angular drag's factors over the plan: decay, carry; the speed
    // limit's decay over the plan; unused.
    angular: vec4<f32>,
    // The velocity modules in the particles' space: the added direction
    // and the scale into the particles' space; the orbit's axis; its
    // center; the radial center.
    modules: array<vec4<f32>, 4>,
    // A beam (mvfxPlannedBeam): its segments (0 for none), its controls'
    // count, the noise's time cell, unused; the noise's amplitude and
    // frequency, the time's fraction past its cell, unused; its curve's
    // points in the instance's space, start to end.
    beam: vec4<u32>,
    beamNoise: vec4<f32>,
    beamPoints: array<vec4<f32>, 4>,
    // The kill rules' count, the events the emitter writes (a mask of
    // EVENT_ kinds), at most how many, the events' first word in the
    // events buffer.
    fateHead: vec4<u32>,
    // For an emitter that spawns from events: the ticks of the plan whose
    // events spawn (first, last; none when first is past last), the
    // plan's host births, the spawn region's first word in the events
    // buffer; the serials its own and the host's births took after the
    // plan (two words), the plan's births' first vector in the births
    // buffer, its births' room; the source's anchor after less its own;
    // the source's anchor after less the instance's origin at the plan's
    // start; the instance's move over the plan (each from binary64,
    // rounded to binary32).
    spawnHead: vec4<u32>,
    spawnOwed: vec4<u32>,
    spawnShift: vec4<f32>,
    spawnFrom: vec4<f32>,
    spawnMove: vec4<f32>,
    // The rules.
    kills: array<KillRule, 8>,
    // The sources: the births' size, colour, angle, spin, orientation,
    // angular velocity, drag scale, custom values, lifetime and speed.
    sources: array<Source, 17>,
    // The frame's and the mesh index's draws: first, last, whether random.
    draws: array<vec4<u32>, 2>,
    // The bounds' growth by size: the most the size over life scales each
    // axis; the margin for rounding.
    growth: vec4<f32>,
    // How particles turn and move: the orientation's mode, the angular
    // drag (binary32 bits), whether the speed is limited (1) and modules
    // move them (2), how fast the speed falls to the limit (bits).
    turns: vec4<u32>,
    // The values over life (LIFE_ROTATION and on), two words each: the
    // value (binary32 bits) and the baked curve's first word (NONE for
    // none).
    lives: array<vec4<u32>, 3>,
    // How it spawns from events: whether it does, the kind, the least
    // count and the counts' span; the most births a step, whether colour
    // (1) and size (2) are inherited and the source is in the instance's
    // space (4), the share of velocity inherited
    // (bits), the source's event capacity; its loop's start and length in
    // ticks (two words each; a length of 0 for none); what an inherited
    // size's axes and colour's channels are held to (binary32 bits).
    spawnRule: array<vec4<u32>, 5>,
    // The shape beyond the sphere's numbers: its length and half extents;
    // its arc, arc speed and cone tangent, unused; its arc mode, whether a
    // cone fills its volume, and the emitter's start delay in ticks (two
    // words).
    shapeSize: vec4<f32>,
    shapeArc: vec4<f32>,
    shapeModes: vec4<u32>,
    // A mesh shape's region in the grids buffer (rhi/src/mesh_image.h):
    // its first word; the mesh mode; unused.
    shapeMesh: vec4<u32>,
    // How births join ribbons: the ids (mvfxRibbonIds, 0 for none), the
    // break distance (binary32 bits); unused.
    ribbon: vec4<u32>,
    // Its rigid particles (rhi/kernels/sim/rigid.wgsl): the shape
    // (mvfxRigidShape), the substeps (0 for particles that are not
    // rigid), the sleep's first word (NONE for none), a hull's vertices;
    // the density, the sleep speed and time, a hull's volume at a size of
    // 1; its second moments of volume (xx, yy, zz, xy, xz, yz); how the
    // size goes over life (whether, its input, whether a value an axis)
    // and the hull's vertices' table (three words a vertex at a size of 1),
    // its speed range; the sizes over life (a value's bits and its table's
    // first word each); the restitution, the static and dynamic friction,
    // the body contacts (a word's bits, sim/rigid_pairs.wgsl).
    rigid: vec4<u32>,
    rigidMass: vec4<f32>,
    rigidMoments: array<vec4<f32>, 2>,
    rigidSize: vec4<u32>,
    rigidSizeRange: vec4<f32>,
    rigidLives: array<vec4<u32>, 2>,
    rigidContact: vec4<f32>,
    // Its units (rhi/kernels/sim/units.wgsl): the points a unit has (1
    // for particles) and across a row, the substeps, the unit pass's
    // workgroups; the step
    // from a point to the next across and down at birth (the direction
    // times the spacing, in the emitter's space), the angular drag with
    // the first (its factors a substep's); the rest lengths before
    // the instance's scale (across, down, the two diagonals); the
    // compliances of stretch, shear and bending and the damping; the
    // first words of the pins' arrays (the anchor, the frame's origin and
    // rotation, its flags; NONE for none); the points pinned (UNIT_PIN_*
    // bits), what they are held to (mvfxAttachKind) and the source's
    // array's first word; the air's normal and tangent drag
    // (mvfxUnitDef's normalDrag and tangentDrag, 0 for chains) and the
    // tear strain; the torn edges' array's first word (NONE for none) and
    // the tears' facts' first word in the events buffer (0 for none:
    // MVFX_TEAR_FACTS a point, 11 an edge); for units held to the
    // host's frames, the frames' first vector in the births buffer (two a frame: its origin, then its
    // rotation) and how many the host set; for units held to a source's
    // particles, the first vector of their copy in the births buffer (its
    // live count, then its serials, places and orientations, an array of
    // its capacity each), the source's capacity and whether it stores
    // orientations.
    units: vec4<u32>,
    unitAcross: vec4<f32>,
    unitDown: vec4<f32>,
    unitRests: vec4<f32>,
    unitStiffness: vec4<f32>,
    unitArrays: vec4<u32>,
    unitPins: vec4<u32>,
    unitAero: vec4<f32>,
    unitTears: vec4<u32>,
    unitFrames: vec4<u32>,
    // Its particle liquid (liquid.wgsl): whether its particles are one,
    // its substeps and its iterations; a liquid gas's particles' affine
    // matrices' first word (NONE for others').
    liquid: vec4<u32>,
    // Its water surface (sim/water.wgsl), uploaded each step: the first
    // word of the region of the grids buffer its fields are copied to
    // (NONE for an emitter not coupled to one), the grid's cells across X
    // and Z, whether it is shallow water; the surface's frame's zero in
    // the particles' space and its scale; its turn; its Y in the
    // particles' space and the particles' radius in its lengths;
    // gravity's strength in its lengths, the coupling's drag and
    // buoyancy, the cell's size; the push in its lengths (bits), whether
    // the particles pour, the first word of the crossings' facts in the
    // events buffer (NONE for none: no water events), unused.
    water: vec4<u32>,
    waterOrigin: vec4<f32>,
    waterRotation: vec4<f32>,
    waterUp: vec4<f32>,
    waterNumbers: vec4<f32>,
    waterCross: vec4<u32>,
}

@group(0) @binding(0) var<uniform> params: Step;

// A dispatch's own words (0 but for the unit pass's split): what the unit
// pass runs (UNITS_*, sim/units.wgsl) and its substep, unused.
struct Root {
    phase: u32,
    substep: u32,
    first: u32,
    end: u32,
}

// A loop's count of turns as a number no compiler knows, for one with much
// in it: a driver's may write a loop of a known count out once a turn, with
// all it calls. AMD's took more than 8 GB for eventWrite that way, and 1 GB
// with this. The word added is 0.
fn turns(count: u32) -> u32 {
    return count + params.forceHead.w;
}

var<immediate> root: Root;
@group(0) @binding(1) var<storage, read_write> births: array<vec4<u32>>;
@group(0) @binding(2) var<storage, read_write> source: array<u32>;
@group(0) @binding(3) var<storage, read_write> moved: array<u32>;
// The statistics record (rhi/src/record.h): counts, the growth, the box.
@group(0) @binding(4) var<storage, read_write> counts: array<u32>;
// Whether each of the plan's births has room, as the room entry decides.
@group(0) @binding(5) var<storage, read_write> accepted: array<u32>;
// The grids the forces and colliders read, binary32 values one a word,
// binary16 two.
@group(0) @binding(7) var<storage, read> grids: array<u32>;
// The host's depth image and its normals in the view's space, when the
// step's depth is met and they are given (else the simulation's own).
@group(0) @binding(9) var depthImage: texture_depth_2d;
@group(0) @binding(10) var normalImage: texture_2d<f32>;
// An emitter's events (a word of the simulation's for one that writes
// none): each live particle's facts of the step, EVENT_FACTS words (the
// flags EVENT_ENDED, EVENT_CONTACT and EVENT_SUBSTEP, the first contact's
// share of the move or a unit point's tick, point and normal, the inverse
// life it met, a unit point's velocity then); each block of the sequence's
// counts of the four groups' events, then their first places; the
// events, EVENT_WORDS each.
@group(0) @binding(8) var<storage, read_write> events: array<u32>;
// Each block of the sequence's count of kept elements, then its first
// place; after them (blockCount() words on), each block's box of the
// places scatter wrote: min then max, three binary32 words each; after
// them (7 blockCount() words on), each block's growth by size.
@group(0) @binding(6) var<storage, read_write> blocks: array<u32>;

var<workgroup> scan: array<u32, CHUNK>;
var<workgroup> carried: u32;
var<workgroup> liveCount: u32;
var<workgroup> dead: u32;
var<workgroup> taken: u32;
var<workgroup> boxLow: array<vec4<f32>, CHUNK>;
var<workgroup> boxHigh: array<vec4<f32>, CHUNK>;

// include: sim/forces.wgsl

// include: sim/water.wgsl

// include: sim/shapes.wgsl

// include: sim/collide.wgsl

// include: sim/bounce.wgsl

// include: sim/step.wgsl

// include: sim/births.wgsl

// include: sim/scatter.wgsl

// include: sim/room.wgsl

// include: sim/events.wgsl

// include: sim/spawn.wgsl

// include: sim/ribbons.wgsl

// include: sim/beam.wgsl

// include: sim/unit_frames.wgsl
// include: sim/units.wgsl
// include: sim/aero.wgsl

// include: sim/liquid.wgsl

// include: sim/rigid.wgsl
// include: sim/rigid_flow.wgsl

// include: sim/rigid_contacts.wgsl
// include: sim/rigid_friction.wgsl
// include: sim/rigid_samples.wgsl

// include: sim/rigid_box.wgsl
// include: sim/convex.wgsl

// include: sim/rigid_pairs.wgsl
// include: sim/rigid_pair_find.wgsl
// include: sim/rigid_pair_colour.wgsl
// include: sim/rigid_pair_left.wgsl
// include: sim/rigid_pair_solve.wgsl
// include: sim/rigid_pair_shapes.wgsl
// include: sim/rigid_pair_sleep.wgsl
