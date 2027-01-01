// The sim kernel's rigid pairs' sleeping (spliced into sim.wgsl beside
// sim/rigid_pairs.wgsl), as the core's mvfxWakeTouching and
// mvfxSettleBodies: sleepers an awake body reaches woken, and those that
// reach them through sleepers; and at the step's end the islands of the
// last substep's pairs, each asleep or awake whole.

var<workgroup> pairWoken: atomic<u32>;

// Whether body i slept as the substep began, woken by touch since or not.
fn hasSlept(i: u32) -> bool {
    return (blocks[infoAt(i) + 1u] & (FLAG_ASLEEP | FLAG_WOKEN)) != 0u;
}

// Wakes a sleeping body by touch: its sleep 0, its flags say so.
fn wakeBody(i: u32) {
    let at = infoAt(i) + 1u;
    blocks[at] = (blocks[at] & ~FLAG_ASLEEP) | FLAG_WOKEN;
    source[params.rigid.z * params.counts.x + i] = bitcast<u32>(0.0);
}

// Lowers a body's label to one of its island, counting the change. Of two
// bodies that lower one at once either may win: each label is below the
// round's first, so a round that changes none is reached, and then all that
// reach each other have one label.
fn lowerLabel(i: u32, label: u32) {
    let at = infoAt(i) + 10u;
    if (blocks[at] > label) {
        blocks[at] = label;
        atomicAdd(&pairWoken, 1u);
    }
}

// Joins two bodies that slept and reach each other: both and the bodies
// their labels name take the least label of them all, so that islands join
// whole and a long row takes few rounds, whatever its order.
fn joinSleepers(a: u32, b: u32) {
    let la = blocks[infoAt(a) + 10u];
    let lb = blocks[infoAt(b) + 10u];
    let least = min(min(la, lb), min(blocks[infoAt(la) + 10u], blocks[infoAt(lb) + 10u]));
    lowerLabel(a, least);
    lowerLabel(b, least);
    lowerLabel(la, least);
    lowerLabel(lb, least);
}

// Wakes the sleepers an awake body reaches and those that reach them
// through sleepers, as the core's mvfxWakeTouching; whether one woke. A first
// round over the bodies' searches wakes those an awake body reaches, and
// most substeps end there with none. After it the bodies that slept are
// joined into islands by labels, in rounds until none changes, and an
// island with a woken body wakes whole.
fn pairWake(t: u32, live: u32) -> bool {
    if (bodyContacts() == 0u) {
        return false;
    }
    if (t == 0u) {
        _ = atomicExchange(&pairWoken, 0u);
    }
    workgroupBarrier();
    for (var i = t; i < live; i += PAIR_GROUP) {
        if (!isEnded(i) && (blocks[infoAt(i) + 1u] & FLAG_ASLEEP) != 0u) {
            atomicAdd(&pairWoken, 1u);
        }
        blocks[infoAt(i) + 10u] = i;
        blocks[infoAt(i) + 11u] = 0u;
    }
    pairWait();
    let asleep = pairUniform(t, atomicLoad(&pairWoken));
    if (asleep == 0u) {
        return false;
    }
    let grid = pairLevels(t, live);
    if (asleep == grid.count) {
        return false;
    }
    // A round of labels that goes on lowers one, so this many end.
    for (var round = 0u; round < live + 2u; round++) {
        if (t == 0u) {
            _ = atomicExchange(&pairWoken, 0u);
        }
        workgroupBarrier();
        for (var a = t; a < live; a += PAIR_GROUP) {
            if (isEnded(a) || (round > 0u && !hasSlept(a))) {
                continue;
            }
            var past = 0u;
            for (var taken = 0u; taken < MOST_CANDIDATES; taken++) {
                let b = nextCandidate(a, past, grid);
                if (b == NONE) {
                    break;
                }
                past = b + 1u;
                if (round > 0u) {
                    if (hasSlept(b)) {
                        joinSleepers(a, b);
                    }
                } else if (pairWanted(a, b, true)) {
                    wakeBody(select(b, a, (blocks[infoAt(a) + 1u] & FLAG_ASLEEP) != 0u));
                    atomicAdd(&pairWoken, 1u);
                }
            }
        }
        pairWait();
        if (pairUniform(t, atomicLoad(&pairWoken)) == 0u) {
            if (round == 0u) {
                return false;
            }
            break;
        }
        // Each label on to its own label's.
        for (var i = t; i < live; i += PAIR_GROUP) {
            blocks[infoAt(i) + 10u] = blocks[infoAt(blocks[infoAt(i) + 10u]) + 10u];
        }
        pairWait();
    }
    for (var i = t; i < live; i += PAIR_GROUP) {
        if ((blocks[infoAt(i) + 1u] & FLAG_WOKEN) != 0u) {
            blocks[infoAt(blocks[infoAt(i) + 10u]) + 11u] = 1u;
        }
    }
    pairWait();
    for (var i = t; i < live; i += PAIR_GROUP) {
        if (!isEnded(i) && (blocks[infoAt(i) + 1u] & FLAG_ASLEEP) != 0u &&
            blocks[infoAt(blocks[infoAt(i) + 10u]) + 11u] != 0u) {
            wakeBody(i);
        }
    }
    pairWait();
    return true;
}

// Settles the step's bodies, as the core's mvfxSettleBodies: each awake
// body's still time grown; the islands of the last substep's pairs (each
// body's label lowered to its runs' partners' in rounds until none
// changes, at most a round a body: the least index of its island, the
// core's union-find root); an island with a body awake and not still the
// sleep time awake whole, its sleepers woken; the rest asleep, their
// velocities none.
fn pairSettle(t: u32, live: u32, found: PairRuns, seconds: f32) {
    for (var i = t; i < live; i += PAIR_GROUP) {
        if (isEnded(i)) {
            continue;
        }
        var b = loadBody(i);
        if (!isAsleep(b)) {
            stillBody(&b, seconds);
            storeBody(i, b);
        }
        blocks[infoAt(i) + 10u] = i;
    }
    pairWait();
    // A label falls to its island's least index in fewer rounds than
    // there are bodies, and a last round changes none.
    for (var round = 0u; round <= live; round++) {
        if (t == 0u) {
            _ = atomicExchange(&pairWoken, 0u);
        }
        workgroupBarrier();
        for (var i = t; i < live; i += PAIR_GROUP) {
            if (isEnded(i)) {
                continue;
            }
            var least = blocks[infoAt(i) + 10u];
            let range = bodyRunRange(i, found.runs);
            for (var e = range.x; e < range.y && found.runs > 0u; e++) {
                let head = poolAt(blocks[runStartAt(blocks[bodyRunsAt() + 2u * e + 1u])]);
                let other = select(blocks[head], blocks[head + 1u], blocks[head] == i);
                least = min(least, blocks[infoAt(other) + 10u]);
            }
            // On to that one's own label, of the island and no greater, so
            // that a row of bodies settles in far fewer rounds than it is
            // long.
            least = blocks[infoAt(least) + 10u];
            blocks[infoAt(i) + 11u] = least;
            if (least != blocks[infoAt(i) + 10u]) {
                atomicAdd(&pairWoken, 1u);
            }
        }
        pairWait();
        for (var i = t; i < live; i += PAIR_GROUP) {
            blocks[infoAt(i) + 10u] = blocks[infoAt(i) + 11u];
            blocks[infoAt(i) + 11u] = 0u;
        }
        pairWait();
        if (pairUniform(t, atomicLoad(&pairWoken)) == 0u) {
            break;
        }
    }
    for (var i = t; i < live; i += PAIR_GROUP) {
        let sleep = bitcast<f32>(source[params.rigid.z * params.counts.x + i]);
        if (!isEnded(i) && sleep >= 0.0 && sleep < params.rigidMass.z) {
            blocks[infoAt(blocks[infoAt(i) + 10u]) + 11u] = 1u;
        }
    }
    pairWait();
    for (var i = t; i < live; i += PAIR_GROUP) {
        if (isEnded(i)) {
            continue;
        }
        var b = loadBody(i);
        let awake = blocks[infoAt(blocks[infoAt(i) + 10u]) + 11u] != 0u;
        if (awake && isAsleep(b)) {
            b.sleep = 0.0;
        } else if (!awake && !isAsleep(b)) {
            b.sleep = SLEEP_NEW;
            b.moving.velocity = vec3<f32>(0.0);
            b.moving.turning.angular = vec3<f32>(0.0);
        }
        storeBody(i, b);
    }
    pairWait();
}
