// The sim kernel's rigid pairs' colours (spliced into sim.wgsl beside
// sim/rigid_pairs.wgsl), as the core's mvfxColourBodyPairs and
// mvfxPairPass: the pool's runs, their colours found in rounds, and the
// passes colour by colour.

// The salt of a run's priority (the letters "pair"), as the core's.
const PAIR_SALT: u32 = 0x70616972u;

var<workgroup> pairLeft: atomic<u32>;
var<workgroup> pairColours: atomic<u32>;

// The runs' arrays after the pool's room: each run's first contact, its
// priority, its colour, its next colour (while colouring; then the
// colours' first places), then the entries (body, run) sorted, then where
// each run waits (while colouring; then (colour, run) sorted).
fn runsAt() -> u32 {
    return poolAt(bodyContacts() * params.counts.x);
}

fn runStartAt(r: u32) -> u32 {
    return runsAt() + r;
}

fn runPriorityAt(r: u32) -> u32 {
    return runsAt() + bodyContacts() * params.counts.x + r;
}

fn runColourAt(r: u32) -> u32 {
    return runsAt() + 2u * bodyContacts() * params.counts.x + r;
}

fn runNextAt(r: u32) -> u32 {
    return runsAt() + 3u * bodyContacts() * params.counts.x + r;
}

fn bodyRunsAt() -> u32 {
    return runsAt() + 4u * bodyContacts() * params.counts.x;
}

fn colourRunsAt() -> u32 {
    return bodyRunsAt() + 2u * powerAbove(2u * bodyContacts() * params.counts.x);
}

// Run r's contacts' end in the pool.
fn runEnd(r: u32, runs: u32, pool: u32) -> u32 {
    return select(pool, blocks[runStartAt(r + 1u)], r + 1u < runs);
}

// Whether run r goes before run s: the higher priority, the lower index on
// a tie, as the core's keys.
fn runBefore(r: u32, s: u32) -> bool {
    let pr = blocks[runPriorityAt(r)];
    let ps = blocks[runPriorityAt(s)];
    return pr > ps || (pr == ps && r < s);
}

// Body x's runs' entries in the sorted (body, run) list of 2 runs.
fn bodyRunRange(x: u32, runs: u32) -> vec2<u32> {
    let n = powerAbove(2u * runs);
    return vec2<u32>(sortedFrom(bodyRunsAt(), n, x, 0u), sortedFrom(bodyRunsAt(), n, x + 1u, 0u));
}

// While colouring, where run r waits, in the room of the runs in colour
// order: the neighbour whose colour it waits for (NONE for none yet) and
// that one's place among r's neighbours.
fn runWaitAt(r: u32) -> u32 {
    return colourRunsAt() + 2u * r;
}

// Colour k's first place in the runs in colour order, once they are: in the
// room of the next colours.
fn colourStartAt(k: u32) -> u32 {
    return runNextAt(k);
}

// Neighbour e of a run, whose bodies' entries are the two ranges.
fn neighbourAt(ranges: vec4<u32>, e: u32) -> u32 {
    let first = ranges.y - ranges.x;
    let entry = select(ranges.z + e - first, ranges.x + e, e < first);
    return blocks[bodyRunsAt() + 2u * entry + 1u];
}

// The colours readyColour looks at in a pass over a run's neighbours, a
// bit each.
const COLOUR_WORDS: u32 = 8u;

// Whether run r's neighbours before it all have colours, and the least
// colour none of them has (NONE while one has none), as the core's
// greedy colouring in descending priority (Jones and Plassmann). A colour
// is never taken back, so a waiting run looks only at the neighbour it
// waits for, then on from there; and it marks the colours taken in one
// pass. With a pass over all neighbours each round and for each colour, a
// hundred bodies born at one place held the device for seconds.
fn readyColour(r: u32, runs: u32) -> u32 {
    let waits = runWaitAt(r);
    let on = blocks[waits];
    if (on != NONE && blocks[runColourAt(on)] == NONE) {
        return NONE;
    }
    let head = poolAt(blocks[runStartAt(r)]);
    let ranges =
        vec4<u32>(bodyRunRange(blocks[head], runs), bodyRunRange(blocks[head + 1u], runs));
    let neighbours = ranges.y - ranges.x + ranges.w - ranges.z;
    for (var e = blocks[waits + 1u]; e < neighbours; e++) {
        let s = neighbourAt(ranges, e);
        if (s != r && runBefore(s, r) && blocks[runColourAt(s)] == NONE) {
            blocks[waits] = s;
            blocks[waits + 1u] = e;
            return NONE;
        }
    }
    for (var base = 0u; base <= runs; base += 32u * COLOUR_WORDS) {
        var taken = array<u32, COLOUR_WORDS>();
        for (var e = 0u; e < neighbours; e++) {
            let s = neighbourAt(ranges, e);
            // A colour below base wraps past the pass's.
            let bit = blocks[runColourAt(s)] - base;
            if (s != r && bit < 32u * COLOUR_WORDS && runBefore(s, r)) {
                taken[bit / 32u] |= 1u << (bit % 32u);
            }
        }
        for (var w = 0u; w < COLOUR_WORDS; w++) {
            if (taken[w] != 0xFFFFFFFFu) {
                return base + 32u * w + countTrailingZeros(~taken[w]);
            }
        }
    }
    return NONE;
}

// The runs of the pool's contacts and their colours, as the core's
// mvfxColourBodyPairs: a run where the pair changes, its priority pcg4d
// of its bodies' ranks; colours in rounds, each run ready once its
// neighbours before it have theirs; the passes' order by colour, then
// run. Returns (runs, colours).
fn pairColour(t: u32, pool: u32) -> vec2<u32> {
    var runs = 0u;
    for (var base = 0u; base < pool; base += PAIR_GROUP) {
        let k = base + t;
        var starts = 0u;
        if (k < pool) {
            let at = poolAt(k);
            starts = select(0u, 1u, k == 0u || blocks[at] != blocks[at - PAIR_WORDS] ||
                                        blocks[at + 1u] != blocks[at + 1u - PAIR_WORDS]);
        }
        let before = exclusiveScan(t, starts);
        if (starts != 0u) {
            blocks[runStartAt(runs + before)] = k;
        }
        runs += scan[CHUNK - 1u];
        workgroupBarrier();
    }
    runs = pairUniform(t, runs);
    pairWait();
    for (var r = t; r < runs; r += PAIR_GROUP) {
        let at = poolAt(blocks[runStartAt(r)]);
        let a = blocks[at];
        let b = blocks[at + 1u];
        blocks[runPriorityAt(r)] =
            pcg4d(vec4<u32>(blocks[infoAt(a) + 2u], blocks[infoAt(b) + 2u], PAIR_SALT, 0u)).x;
        blocks[runColourAt(r)] = NONE;
        blocks[runWaitAt(r)] = NONE;
        blocks[runWaitAt(r) + 1u] = 0u;
        blocks[bodyRunsAt() + 4u * r] = a;
        blocks[bodyRunsAt() + 4u * r + 1u] = r;
        blocks[bodyRunsAt() + 4u * r + 2u] = b;
        blocks[bodyRunsAt() + 4u * r + 3u] = r;
    }
    pairWait();
    pairSort(t, bodyRunsAt(), 2u * runs);
    if (t == 0u) {
        _ = atomicExchange(&pairColours, 0u);
    }
    // Each round colours a run at least, the first of those left.
    for (var round = 0u; round <= runs; round++) {
        if (t == 0u) {
            _ = atomicExchange(&pairLeft, 0u);
        }
        workgroupBarrier();
        for (var r = t; r < runs; r += PAIR_GROUP) {
            var next = NONE;
            if (blocks[runColourAt(r)] == NONE) {
                next = readyColour(r, runs);
                atomicAdd(&pairLeft, 1u);
            }
            blocks[runNextAt(r)] = next;
        }
        pairWait();
        for (var r = t; r < runs; r += PAIR_GROUP) {
            let next = blocks[runNextAt(r)];
            if (next != NONE) {
                blocks[runColourAt(r)] = next;
                atomicMax(&pairColours, next + 1u);
            }
        }
        pairWait();
        if (pairUniform(t, atomicLoad(&pairLeft)) == 0u) {
            break;
        }
    }
    let colours = pairUniform(t, atomicLoad(&pairColours));
    for (var r = t; r < runs; r += PAIR_GROUP) {
        blocks[colourRunsAt() + 2u * r] = blocks[runColourAt(r)];
        blocks[colourRunsAt() + 2u * r + 1u] = r;
    }
    pairWait();
    pairSort(t, colourRunsAt(), runs);
    for (var e = t; e < runs; e += PAIR_GROUP) {
        let colour = blocks[colourRunsAt() + 2u * e];
        if (e == 0u || blocks[colourRunsAt() + 2u * e - 2u] != colour) {
            blocks[colourStartAt(colour)] = e;
        }
    }
    pairWait();
    return vec2<u32>(runs, colours);
}

// A pass of a stage over the pairs, colour by colour (backward from the
// last), the runs of a colour at once: stabilizing (0), pressing (1,
// pushing with friction after the first round), bouncing (2).
fn pairPass(t: u32, stage: u32, round: u32, found: vec3<u32>, h: f32, still: f32) {
    let runs = found.x;
    let colours = found.y;
    let pool = found.z;
    let backward = round % 2u == 1u;
    for (var k = 0u; k < colours; k++) {
        let colour = select(k, colours - 1u - k, backward);
        // The least colour free is taken, so none between is empty.
        let first = blocks[colourStartAt(colour)];
        let end = select(runs, blocks[colourStartAt(colour + 1u)], colour + 1u < colours);
        for (var e = first + t; e < end; e += PAIR_GROUP) {
            let r = blocks[colourRunsAt() + 2u * e + 1u];
            let head = blocks[runStartAt(r)];
            let to = runEnd(r, runs, pool);
            if (stage == 2u) {
                bouncePair(head, to, backward, h, still);
            } else {
                solvePair(head, to, stage == 0u, stage == 1u && round > 0u, backward, h);
            }
        }
        pairWait();
    }
}
