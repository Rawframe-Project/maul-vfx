# Determinism

The CPU path is bit-exact: the same effects, seeds, inputs and sequence of step lengths give the same bits on every platform, compiler and architecture the family builds for, whatever the host's thread count and however its task system splits the work. That covers every particle attribute, count, event, bound, ribbon point and output record. A game that replays, rolls back, or shows the same effect to several players needs particles placed the same way everywhere; a host that renders on different machines needs bounds and draw orders that agree. This page explains each piece that makes it hold, and what breaks it.

## Time in ticks

Time is an integer count of ticks, 2^20 a second (`MVFX_TICKS_PER_SECOND`). A def's times (bursts, delays, durations, lifetimes) are rounded to ticks once, when the effect is compiled, and the simulation reasons in ticks from then on. A float of seconds summed step by step drifts; a tick count does not, so a burst every 0.1 s fires at the same tick on the thousandth loop as on the first.

Each birth happens at its own tick, and an emitter's step brings exactly the births and deaths by age that stepping one tick at a time would bring, each tick's deaths before its births. [simulation.md](simulation.md) shows how the step does that without walking the ticks. The consequence is that two steps of 1/60 s and one step of 1/30 s hold the same particles, born and dead at the same ticks. Where the particles are may differ ([below](#what-a-steps-length-changes)).

## Random numbers by coordinates

Every random draw is a hash of four coordinates: the instance's seed, a salt naming the emitter and the purpose (a lifetime, a place on the shape, a velocity, a burst count), the particle's serial, and a counter ([src/random.h](../../src/random.h)). A value depends only on those, never on how many values were drawn before it or in what order. Parallel work can draw in any order, a module added to an emitter does not shift the draws of the others, and the GPU path, which runs the hash in 32-bit integer arithmetic, draws the same words. `tools/hash_vectors.py` computes the reference values in Python, and `test/test_random.c` checks the C against them.

The hash is the library's own. It adds a constant to each word and takes four rounds, or three for a place in a lattice (a noise's gradients, a neighbor grid's keys); a round folds each word's high half into its low half, multiplies it, and adds each word to the next around the ring. Its five constants are the first 160 bits after the point of the golden ratio, in order. Every step can be undone, so different coordinates never give the same four words. Two rounds fail widely and three pass; the fourth is there for the inputs nobody tested, where it costs nothing to feel. Turbulence hashes eight lattice points an octave for every particle, and there it was felt ([#497](https://github.com/Rawframe-Project/maul-vfx/issues/497)).

[tools/hash_evenness.c](../../tools/hash_evenness.c) is that judgment. It takes the inputs the library gives, 4,194,304 draws a set, and asks chi-square whether the words, their low halves, two of them together, a word beside the next input's, and a word beside the same hashed again fall evenly. Then it flips each input bit and counts how often each output bit follows. It printed:

| Inputs | Tests | Beyond 4 deviations: two, three, four rounds | Worst flip off a half: two, three, four rounds |
|---|---|---|---|
| One word counting by 1 to 1,024, the others still (all 0 and all bits set among them) | 4,480 | 1,165, 1, 1 | 0.0561, 0.0059, 0.0059 |
| Seeds 0, 1, 2, ... with everything else the same | 128 | 29, 0, 0 | 0.0712, 0.0069, 0.0067 |
| Serials of seed 0: from 0, across 2^32 and past it | 128 | 51, 0, 0 | 0.0538, 0.0077, 0.0063 |
| 256 seeds by 16,384 serials | 64 | 19, 0, 0 | 0.0725, 0.0074, 0.0070 |
| The same word twice, three and four times | 128 | 28, 0, 0 | 0.0529, 0.0054, 0.0056 |
| A lattice's cells, a half of them negative, and its diagonals | 128 | 34, 0, 0 | 0.0294, 0.0058, 0.0061 |
| Serials by steps, as a host's module draws | 64 | 10, 0, 0 | 0.0829, 0.0069, 0.0070 |
| Pairs of bodies | 32 | 12, 0, 0 | 0.0704, 0.0064, 0.0076 |
| A hash's own words | 128 | 0, 0, 0 | 0.0350, 0.0057, 0.0059 |

By chance about one test in 16,000 lies beyond 4, and the worst of 16,384 flips about 0.006 off, or 0.008 where the flipped input is another of the set's, since each such pair is counted twice. The farthest any test of three or four rounds lay was 4.1.

Serials are counted per emitter in birth order, and births on the same tick are ordered by a fixed rule: bursts first by index, then the rate, then distance. A particle's serial is therefore part of its identity across platforms and across the CPU and GPU paths.

## Floating point

- **No contraction, no fast math.** `cmake/CompilerFlags.cmake` builds with `-ffp-contract=off` and refuses fast-math flags: a fused multiply-add rounds once where the source rounds twice, and compilers choose differently.
- **Exactly rounded library functions only.** `<math.h>` functions other than those IEEE 754 rounds exactly may differ by an ulp between C libraries. The library calls only the ones in `tools/libm-allowed.txt` (`sqrt`, `floor`, `frexp`, `ldexp` and the like), and `tools/check_source.py` refuses any other.
- **Its own transcendental functions.** Sine, cosine, exponential and power are written in [src/elementary.c](../../src/elementary.c): each reduces its argument and sums its series in binary64, then rounds once to binary32, so the result is within one ulp of the true value and the same everywhere. `tools/math_constants.py` derives the reduction constants exactly, and the manual sweeps compare every binary32 input of their domains against a reference.
- **Minimum and maximum** are a compare and a select, not `fminf`, whose treatment of signed zeros and NaNs varies.
- **The rounding mode.** A host may run its threads with flush-to-zero, denormals-are-zero or another rounding mode. Every public call that computes floats enters the family's floating-point environment ([src/fpenv.h](../../src/fpenv.h)) and leaves the thread as it found it: round to nearest, subnormals kept, no traps, the control register put back on leaving, sticky flags included. That covers the steps, effect creation and files, meshes, instance inputs, every output, read, sample and plan, and the context-free bakes; the task ranges it hands the host enter it again on whatever thread runs them, and entries nest. The calls that compute no float (defaults, counts, views of stored values, destruction, integer draws, inputs stored as given) are named in `tools/float-env-allowed.txt` under the reason, and `tools/check_float_env.py` fails a public function that neither enters nor is named. A comparison counts as computing: denormals-are-zero reads a subnormal as 0. Host modules run inside the environment, since their results feed the simulation; the allocator and the task hooks compute nothing of the library's and run in the host's own. This holds on x86 and AArch64; WebAssembly has one environment and needs no guard. `test_fpenv` checks the module; `test_hosts` runs every computing call once in the default setting and under each rounding mode with the flush bits off and on, and requires the same bytes; `test_host_calls` checks where host code runs; `test_float_mode` steps a gas scene in flush-to-zero and round toward zero.

## Threads that cannot change results

The library starts no thread. A context's step hands its instances to the host's task hooks, one instance per item: the host splits the items into ranges of its choosing and runs them on any thread in any order. Each item writes only its own instance, and nothing an item reads is written by another, so the split and the schedule cannot change a bit. Gases and water surfaces spread their cells over tasks the same way: every pass of their solvers is a gather, each cell reading the previous buffer and writing its own, never a scatter whose sums would depend on order. Where a scatter is inherent (particles splatting into a gas), it runs serially in the particles' order.

## Wide coordinates

Instance origins are `double`. A world-space emitter stores its particles as `float` offsets from an anchor near its instance. When the instance has gone `MVFX_REBASE_DISTANCE` from the anchor, the step moves the anchor to it and shifts every offset once. Output writes places relative to the view's eye. The precision of a particle therefore does not depend on how far from the world's origin it plays, and the anchor's moves are part of the deterministic state.

## What a step's length changes

The same steps give the same bits. When the same time is cut into other steps, one rule says what changes: **what is counted in ticks does not, and whatever is asked once a step does.**

Counted in ticks are the births an emitter's rate and bursts owe, lifetimes, deaths by age, the random draws of each particle and all that follows its age, such as colors over life. The motion under a constant gravity and drag is solved exactly over any step, so it changes by rounding alone: after a fall of 7.7 units, 30 and 1,024 steps a second ended 2e-5 units apart.

Everything else asks something once a step and holds the answer over it, or acts once a step, so its result depends on the steps' lengths. For example:

- **Forces that vary,** in space or in time (a turbulence, a field, an attractor, a strength on a curve, the host's wind), are taken at the step's start. Under a turbulence of strength 20, 30 and 1,024 steps a second were 0.03 units apart after half a second and 1.6 after a second and a half.
- **Velocity modules** act once a step, the speed limit before the motion and the others after it: a falling particle with a speed limit settles at a speed that depends on the step.
- **Particles that act on each other** (steering, pair forces, contacts) find each other once a step.
- **A contact** is found on the straight line of the step, a little beside the bent way, so off a curved surface a bounce goes a little elsewhere ([collision.md](collision.md#a-bounce-at-the-time-of-its-touch)). On a flat one it does not: the bounce is worked out at the time of its touch, and one dropped from 1 unit at a restitution of 1 comes back to 1 within 0.1% at 30 steps a second.
- **Solvers** (units, rigid bodies, liquids, gases, water) cut each step into substeps of their own.

What hangs on where a particle is follows it: a death by a contact or a kill rule, a birth from such an event or by distance on a way that turns. A small difference can also grow, in a turbulence or over several bounces off a curved surface, whatever the solver. So a program that needs two machines to agree gives them the same steps, not only the same time.

A cover shows the sequence of steps by design. Its cells grow in the step its body outgrows them and shrink only once the body fits four fifths of the next smaller size, so that a body swaying about a size keeps its map still: cut into other steps, the same time may hold another size for a while. A stop that clears and a restart forget the size.

## What proves it

- `test/test_golden.c` steps a scene (`test/vfx_scene.h`: endless, looping and mesh emitters over seven instances, full and churning pools, rigid particles, gases and liquids) and hashes the whole state (through `mvfxTestHashInstance` in `src/test_hooks.h`) and every output after every step against committed values. Every CI platform runs it; a hash that differs anywhere fails. A change meant to change results updates the values and says so in the changelog; from 1.0.0 no patch release holds one ([release.md](../operations/release.md)). The scene runs a second time through effect files, to the same hashes.
- `test/test_twins.c` steps the same scene serially and through a task system that cuts every step into random ranges run in a shuffled order on four threads, and compares the states after every step, under ThreadSanitizer in CI.
- The tests of births, lifetimes and plain motion compare a step split into pieces with the step whole.

## What breaks it

Determinism is a property of the inputs as well as the library. A host breaks it by giving different inputs: another seed, another sequence of step lengths, transforms set at other steps, a host module that is not deterministic, scene answers from a physics engine that is not. The GPU part is reproducible on one device and driver, equals the CPU path in its integer outputs, and is compared with it within measured tolerances for floats ([gpu.md](gpu.md)).
