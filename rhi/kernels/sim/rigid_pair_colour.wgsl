// The sim kernel's rigid pairs' colours (spliced into sim.wgsl beside
// sim/rigid_pairs.wgsl), as the core's mvfxColourBodyPairs and
// mvfxPairPass: the pool's runs, their colours, a fixed number found in a
// fixed number of rounds, and the passes colour by colour, those without
// one last (sim/rigid_pair_left.wgsl).

// The salt of a run's priority (the letters "pair"), as the core's.
const PAIR_SALT: u32 = 0x70616972u;

var<workgroup> pairLeft: atomic<u32>;
var<workgroup> pairColours: atomic<u32>;
var<workgroup> pairMostRuns: atomic<u32>;

// The colours a run may take and the rounds they are found in, as the
// core's MVFX_PAIR_COLOURS and MVFX_PAIR_ROUNDS; a run without one.
const PAIR_COLOURS: u32 = 32u;
const PAIR_ROUNDS: u32 = 64u;

// What the passes know of the pool: its contacts, their runs, the colours in
// use, the runs that have one (the first in the passes' order), and the
// most runs of a body.
struct PairRuns {
    pool: u32,
    runs: u32,
    colours: u32,
    coloured: u32,
    most: u32,
}

// The runs' arrays after the pool's room: each run's first contact, its
// priority, its colour, its next colour (the second and fourth hold where
// its two bodies' entries are once it is coloured), then the entries (body,
// run) sorted, then the runs in the passes' order (by priority while
// colouring; then (colour, run) sorted).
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

// Body x's runs' entries in the sorted (body, run) list of 2 runs.
fn bodyRunRange(x: u32, runs: u32) -> vec2<u32> {
    let n = powerAbove(2u * runs);
    return vec2<u32>(sortedFrom(bodyRunsAt(), n, x, 0u), sortedFrom(bodyRunsAt(), n, x + 1u, 0u));
}

// Colour k's first place in the runs in the passes' order, among the words
// that a substep's parts hand on.
fn colourStartAt(k: u32) -> u32 {
    return pairStateAt() + PAIR_STATE_WORDS + k;
}

// Body x's turns: the colours its runs have taken, a bit each; the first of
// its entries whose run has none yet; its entries, from the first to the
// last's next; how many of its runs have no colour.
const TURN_WORDS: u32 = 5u;

fn turnAt(x: u32) -> u32 {
    return colourStartAt(PAIR_COLOURS + 1u) + TURN_WORDS * x;
}

// A round over the runs without a colour: a run takes the least colour
// free at both its bodies once it is the first left at both, and none once
// one of its bodies has given all it has, nor for a body with itself
// (pairVisit), which would move the colours of its others. A body so gives
// one colour a round, and what a round costs does not grow with the runs of one body.
fn colourRound(t: u32, live: u32, runs: u32) {
    for (var r = t; r < runs; r += PAIR_GROUP) {
        var next = NONE;
        if (blocks[runColourAt(r)] == NONE) {
            let head = poolAt(blocks[runStartAt(r)]);
            let a = turnAt(blocks[head]);
            let b = turnAt(blocks[head + 1u]);
            let taken = blocks[a] | blocks[b];
            if (a == b || blocks[a] == NONE || blocks[b] == NONE) {
                next = PAIR_COLOURS;
            } else if (blocks[bodyRunsAt() + 2u * blocks[a + 1u] + 1u] == blocks[runPriorityAt(r)] &&
                       blocks[bodyRunsAt() + 2u * blocks[b + 1u] + 1u] ==
                           blocks[runPriorityAt(r)]) {
                next = min(countTrailingZeros(~taken), PAIR_COLOURS);
            } else {
                atomicAdd(&pairLeft, 1u);
            }
        }
        blocks[runNextAt(r)] = next;
    }
    pairWait();
    for (var r = t; r < runs; r += PAIR_GROUP) {
        let next = blocks[runNextAt(r)];
        if (next == NONE) {
            continue;
        }
        blocks[runColourAt(r)] = next;
        if (next < PAIR_COLOURS) {
            let head = poolAt(blocks[runStartAt(r)]);
            blocks[turnAt(blocks[head])] |= 1u << next;
            blocks[turnAt(blocks[head + 1u])] |= 1u << next;
        }
    }
    pairWait();
    for (var x = t; x < live; x += PAIR_GROUP) {
        let turn = turnAt(x);
        var e = blocks[turn + 1u];
        while (e < blocks[turn + 3u] && blocks[turn] != NONE &&
               blocks[runColourAt(rankedRun(blocks[bodyRunsAt() + 2u * e + 1u]))] != NONE) {
            e += 1u;
        }
        blocks[turn + 1u] = e;
    }
    pairWait();
}

// While colouring, the run of a rank by priority.
fn rankedRun(rank: u32) -> u32 {
    return blocks[colourRunsAt() + 2u * rank + 1u];
}

// The pool's runs' first contacts, a run where the pair changes; their
// count.
fn pairRunStarts(t: u32, pool: u32) -> u32 {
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
    return runs;
}

// The runs' ranks by priority (the hash of their bodies' ranks, higher
// first and the lower index on a tie, as the core's keys), then each body's
// runs by rank and its turns.
fn pairTurns(t: u32, live: u32, runs: u32) {
    for (var r = t; r < runs; r += PAIR_GROUP) {
        let at = poolAt(blocks[runStartAt(r)]);
        blocks[runColourAt(r)] = NONE;
        blocks[colourRunsAt() + 2u * r] =
            ~hashWords(vec4<u32>(blocks[infoAt(blocks[at]) + 2u], blocks[infoAt(blocks[at + 1u]) + 2u],
                             PAIR_SALT, 0u)).x;
        blocks[colourRunsAt() + 2u * r + 1u] = r;
    }
    pairWait();
    pairSort(t, colourRunsAt(), runs);
    for (var k = t; k < runs; k += PAIR_GROUP) {
        let r = rankedRun(k);
        let at = poolAt(blocks[runStartAt(r)]);
        blocks[runPriorityAt(r)] = k;
        blocks[bodyRunsAt() + 4u * r] = blocks[at];
        blocks[bodyRunsAt() + 4u * r + 1u] = k;
        blocks[bodyRunsAt() + 4u * r + 2u] = blocks[at + 1u];
        blocks[bodyRunsAt() + 4u * r + 3u] = k;
    }
    pairWait();
    pairSort(t, bodyRunsAt(), 2u * runs);
    if (t == 0u) {
        _ = atomicExchange(&pairMostRuns, 0u);
    }
    workgroupBarrier();
    for (var x = t; x < live; x += PAIR_GROUP) {
        let range = bodyRunRange(x, runs);
        let turn = turnAt(x);
        blocks[turn] = 0u;
        blocks[turn + 1u] = range.x;
        blocks[turn + 2u] = range.x;
        blocks[turn + 3u] = range.y;
        atomicMax(&pairMostRuns, range.y - range.x);
    }
    pairWait();
}

// The runs of the pool's contacts and their colours, as the core's
// mvfxColourBodyPairs: greedy by priority, in rounds; those left after
// PAIR_ROUNDS, or that find no colour free, without one; the passes' order
// by colour, then run; and each body's count of runs without a colour.
fn pairColour(t: u32, live: u32, pool: u32) -> PairRuns {
    let runs = pairRunStarts(t, pool);
    pairTurns(t, live, runs);
    for (var round = 0u; round < PAIR_ROUNDS; round++) {
        if (t == 0u) {
            _ = atomicExchange(&pairLeft, 0u);
        }
        workgroupBarrier();
        colourRound(t, live, runs);
        if (pairUniform(t, atomicLoad(&pairLeft)) == 0u) {
            break;
        }
    }
    // The entries name their runs, and the runs their entries.
    for (var e = t; e < 2u * runs; e += PAIR_GROUP) {
        let at = bodyRunsAt() + 2u * e + 1u;
        blocks[at] = rankedRun(blocks[at]);
    }
    pairWait();
    if (t == 0u) {
        _ = atomicExchange(&pairColours, 0u);
        _ = atomicExchange(&pairLeft, 0u);
    }
    workgroupBarrier();
    for (var e = t; e < 2u * runs; e += PAIR_GROUP) {
        let r = blocks[bodyRunsAt() + 2u * e + 1u];
        // A run of a body with itself (pairVisit) has both its entries there.
        let x = blocks[bodyRunsAt() + 2u * e];
        let head = poolAt(blocks[runStartAt(r)]);
        if (x == blocks[head]) {
            blocks[runPriorityAt(r)] = e;
        }
        if (x == blocks[head + 1u]) {
            blocks[runNextAt(r)] = e;
        }
        blocks[moveAt(e)] = select(0u, 1u, blocks[runColourAt(r)] >= PAIR_COLOURS);
    }
    for (var r = t; r < runs; r += PAIR_GROUP) {
        let colour = min(blocks[runColourAt(r)], PAIR_COLOURS);
        blocks[colourRunsAt() + 2u * r] = colour;
        blocks[colourRunsAt() + 2u * r + 1u] = r;
        if (colour < PAIR_COLOURS) {
            atomicMax(&pairColours, colour + 1u);
            atomicAdd(&pairLeft, 1u);
        }
    }
    pairWait();
    let colours = pairUniform(t, atomicLoad(&pairColours));
    let coloured = pairUniform(t, atomicLoad(&pairLeft));
    let most = pairUniform(t, atomicLoad(&pairMostRuns));
    pairSort(t, colourRunsAt(), runs);
    for (var e = t; e < runs; e += PAIR_GROUP) {
        let colour = blocks[colourRunsAt() + 2u * e];
        if (e == 0u || blocks[colourRunsAt() + 2u * e - 2u] != colour) {
            blocks[colourStartAt(colour)] = e;
        }
    }
    joinEntries(t, runs, most, JOIN_COUNT);
    for (var x = t; x < live; x += PAIR_GROUP) {
        let turn = turnAt(x);
        let some = blocks[turn + 2u] < blocks[turn + 3u];
        var left = 0u;
        if (some) {
            left = blocks[moveAt(blocks[turn + 2u])];
        }
        blocks[turn + 4u] = left;
    }
    pairWait();
    return PairRuns(pool, runs, colours, coloured, most);
}

// A pass of a stage over the pairs, colour by colour and then the runs
// without one (backward from those), the runs of each at once: stabilizing
// (0), pressing (1, pushing with friction after the first round), bouncing
// (2).
fn pairPass(t: u32, live: u32, stage: u32, round: u32, found: PairRuns, h: f32, still: f32) {
    let backward = round % 2u == 1u;
    for (var k = 0u; k <= found.colours; k++) {
        let colour = select(k, found.colours - k, backward);
        let left = colour == found.colours;
        // The least colour free is taken, so none between is empty.
        var first = found.coloured;
        var end = found.runs;
        if (!left) {
            first = blocks[colourStartAt(colour)];
            end = found.coloured;
            if (colour + 1u < found.colours) {
                end = blocks[colourStartAt(colour + 1u)];
            }
        }
        if (first >= end) {
            continue;
        }
        if (left) {
            clearMoves(t, found.runs);
        }
        for (var e = first + t; e < end; e += PAIR_GROUP) {
            let r = blocks[colourRunsAt() + 2u * e + 1u];
            let head = blocks[runStartAt(r)];
            let to = runEnd(r, found.runs, found.pool);
            if (stage == 2u) {
                bouncePair(r, head, to, backward, left, h, still);
            } else {
                solvePair(r, head, to, stage == 0u, stage == 1u && round > 0u, backward, left, h);
            }
        }
        pairWait();
        if (left) {
            joinEntries(t, found.runs, found.most, JOIN_MOVES);
            moveByMeans(t, live, stage);
        }
    }
}
