// The sim kernel's rigid pairs without a colour (spliced into sim.wgsl
// beside sim/rigid_pairs.wgsl), as the core's PassLeft: each solved from the
// bodies as they are, with a share of their masses, and each body moved by
// the mean of what its runs gave it; and the values of a body's entries
// joined in a tree, so that no invocation walks the runs of one body, which
// may be thousands.

// The words a run moves a body by: stabilizing, its place (its start place
// by the same) and its orientation and start orientation; pressing, its
// place, its orientation and what its contacts turned it by; else its
// velocities.
const MOVE_WORDS: u32 = 11u;
// How a body's entries are joined: its moves summed, a count summed, the
// least taken.
const JOIN_MOVES: u32 = 0u;
const JOIN_COUNT: u32 = 1u;
const JOIN_LEAST: u32 = 2u;

// Entry e's words, after the bodies' turns.
fn moveAt(e: u32) -> u32 {
    return turnAt(params.counts.x) + MOVE_WORDS * e;
}

// Joins the first words of each body's entries into its first entry's, in
// a tree whose shape hangs on their count alone: the same bits whatever
// the invocations' order. most is the most entries of a body.
fn joinEntries(t: u32, runs: u32, most: u32, how: u32) {
    pairWait();
    for (var step = 1u; step < most; step <<= 1u) {
        for (var e = t; e < 2u * runs; e += PAIR_GROUP) {
            let turn = turnAt(blocks[bodyRunsAt() + 2u * e]);
            let place = e - blocks[turn + 2u];
            if ((place & (2u * step - 1u)) != 0u || e + step >= blocks[turn + 3u]) {
                continue;
            }
            let into = moveAt(e);
            let other = moveAt(e + step);
            if (how == JOIN_COUNT) {
                blocks[into] += blocks[other];
            } else if (how == JOIN_LEAST) {
                blocks[into] = min(blocks[into], blocks[other]);
            } else if (blocks[turn + 4u] != 0u) {
                for (var k = 0u; k < MOVE_WORDS; k++) {
                    blocks[into + k] =
                        bitcast<u32>(bitcast<f32>(blocks[into + k]) + bitcast<f32>(blocks[other + k]));
                }
            }
        }
        pairWait();
    }
}

// The entries' moves, none yet.
fn clearMoves(t: u32, runs: u32) {
    for (var e = t; e < 2u * runs; e += PAIR_GROUP) {
        for (var k = 0u; k < MOVE_WORDS; k++) {
            blocks[moveAt(e) + k] = 0u;
        }
    }
    pairWait();
}

// Body x with its share of its mass, a part in the count of its runs
// without a colour, as the core's ShareMass.
fn shareMass(x: u32, b: ptr<function, Solid>) {
    let n = f32(blocks[turnAt(x) + 4u]);
    (*b).inverseMass *= n;
    for (var k = 0u; k < 6u; k++) {
        (*b).inverse[k] *= n;
    }
}

// What a run left of body x moved it by, into its entry e.
fn storeMove(e: u32, x: u32, b: Solid, stage: u32) {
    let was = solidAt(x);
    let at = moveAt(e);
    if (stage == 2u) {
        storeVector(at, b.v - loadVector(was + 3u));
        storeVector(at + 3u, b.w - loadVector(was + 6u));
        return;
    }
    storeVector(at, b.x - loadVector(was));
    storeRotation(at + 3u, b.q - loadRotation(was + 12u));
    if (stage == 0u) {
        storeRotation(at + 7u, b.q0 - loadRotation(was + 16u));
    } else {
        storeVector(at + 7u, b.w - loadVector(was + 6u));
    }
}

// Moves each body by the mean of its moves, as the core's MoveByMean.
fn moveByMeans(t: u32, live: u32, stage: u32) {
    for (var x = t; x < live; x += PAIR_GROUP) {
        let turn = turnAt(x);
        let left = blocks[turn + 4u];
        if (isEnded(x) || left == 0u || bitcast<f32>(blocks[solidAt(x) + 20u]) == 0.0) {
            continue;
        }
        let at = moveAt(blocks[turn + 2u]);
        let n = f32(left);
        var b = loadSolid(x);
        if (stage == 2u) {
            b.v += loadVector(at) / n;
            b.w += loadVector(at + 3u) / n;
        } else {
            let place = loadVector(at) / n;
            b.x += place;
            b.q += loadRotation(at + 3u) / n;
            if (left > 1u) {
                b.q /= sqrt(dot4(b.q, b.q));
            }
            if (stage == 0u) {
                b.x0 += place;
                b.q0 += loadRotation(at + 7u) / n;
                if (left > 1u) {
                    b.q0 /= sqrt(dot4(b.q0, b.q0));
                }
            } else {
                b.w += loadVector(at + 7u) / n;
            }
        }
        storeMoved(x, b);
    }
    pairWait();
}
