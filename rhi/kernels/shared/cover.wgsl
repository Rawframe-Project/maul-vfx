// A disc on a cover's map, for the kernels that draw and read it
// (cover.wgsl, cover_read.wgsl). Each says how it reads a word of the state
// (stateFloat) and of a disc (discAt).

// include: shared/cover_numbers.wgsl

// A disc on the map, as the core's Drawn.
struct Drawn {
    at: vec2<f32>,
    radius: f32,
    inverse: f32,
    units: f32,
    slice: u32,
    share: f32,
}

fn drawnOf(i: u32) -> Drawn {
    let cells = stateFloat(STATE_CELLS);
    let radius = discAt(i, 3u) * cells;
    var drawn = Drawn();
    drawn.radius = max(radius, LEAST_RADIUS);
    drawn.inverse = 1.0 / (drawn.radius * drawn.radius);
    for (var k = 0u; k < 2u; k++) {
        drawn.at[k] = discAt(i, k) * cells + stateFloat(STATE_FRACTION + k) -
                      stateFloat(STATE_CORNER + k);
    }
    drawn.units = discAt(i, 4u) * (radius * radius * drawn.inverse) * UNITS;
    let last = f32(light.head.y - 1u);
    let length = stateFloat(STATE_LENGTH);
    let slices = select(0.0, last / length, length > 0.0);
    // A length too short for its inverse gives a NaN, which takes 0.
    let place = (discAt(i, 2u) - stateFloat(STATE_NEAREST)) * slices;
    let along = select(0.0, min(place, last), place >= 0.0);
    drawn.slice = min(u32(along), light.head.y - 2u);
    drawn.share = along - f32(drawn.slice);
    return drawn;
}

// The units a disc adds to a cell of its slices, as the core's UnitsOf.
fn unitsOf(drawn: Drawn, column: u32, row: u32) -> u32 {
    let dx = f32(column) + 0.5 - drawn.at.x;
    let dy = f32(row) + 0.5 - drawn.at.y;
    let share = max(1.0 - (dx * dx + dy * dy) * drawn.inverse, 0.0);
    return u32(share * drawn.units + 0.5);
}
