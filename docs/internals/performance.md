# Performance

The library is held to measured targets: against Effekseer, the open effects runtime most like it, and against a plain loop a host might write itself, on the same effect doing the same work; and against its own targets for each hot path. Each figure comes from a program, never from an assertion, and timings are never a CI gate: wall time is not repeatable on shared runners. A target not met links the issue that pursues it.

## How it is measured

The effect is the benchmarks' typical sprite emitter (`bench/bench_sprite.h`): 50,000 particles a second from a sphere of radius 0.5, upward at 2 to 4 m/s within 0.4 rad, under gravity and a drag of 0.5, its colour and size over life, dying at 1.8 to 2.2 s, so about 100,000 live. A step is 1/60 s. Each figure is the best of five runs of 60 steps after 150, per particle a step: user instructions from Linux's hardware counter, which the machine's load does not change, and the nanoseconds beside them, which move with it.

`tools/effekseer_differential.cc` runs the effect on three sides ([development.md](../operations/development.md#the-effekseer-differential)):

- the library, its records written by `mvfxInstance_WriteParticles`;
- Effekseer's CPU runtime at a pinned commit, a one-sprite effect of its examples set in place to the same emitter, its records written by a sprite renderer of the program's own that its `Draw` calls;
- a plain loop: arrays of floats, the same spawn, Euler steps, the dead swapped out, then a loop writing the records.

Every side writes the same record a particle, 24 bytes: position, size, colour in 8 bits a channel, angle. Before it is timed, each side is checked from its records: about 100,000 alive, none above the highest a launch reaches and, with the ground, none below it. Effekseer differs where it cannot match: it places particles on spheres of radius 0 to 0.5 rather than within one, draws velocities from a box of the cone's spread (it has no cone), and its own renderers would go on to expand each sprite into four vertices, which the library leaves to a vertex shader. Its update also builds each particle's matrix and colour, so the like-for-like figure is the update and the records.

`bench/bench_particles.c` times the library's own hot paths against their targets ([development.md](../operations/development.md#benchmarks)).

## Where the targets stand

Measured by the programs named, on an AMD Ryzen 9 9950X (32 logical CPUs, Linux 6.6 under WSL2) at load averages of 5 to 15, built with Clang 20 in Release. Instructions a particle, nanoseconds in brackets.

### Against Effekseer and a plain loop

The targets: at most Effekseer's instructions, and at most twice the plain loop's, the price of determinism, the checks and the features the plain loop has not.

| Scene | Maul VFX | Effekseer | Plain loop | Against Effekseer | Against the plain loop |
|---|---|---|---|---|---|
| Update | 111.8 (5.7 ns) | 1,293.5 (168.1 ns) | 46.9 (2.3 ns) | met: 0.09 of its instructions | not met: 2.4 times ([#364](https://github.com/Rawframe-Project/maul-vfx/issues/364)) |
| Update and records | 491.2 (20.9 ns) | 1,818.5 (298.6 ns) | 229.9 (12.5 ns) | met: 0.27 | not met: 2.1 times ([#356](https://github.com/Rawframe-Project/maul-vfx/issues/356)) |
| Ground collision, update and records | 716.5 (30.9 ns) | 2,098.5 (312.5 ns) | 233.4 (15.0 ns) | met: 0.34 | not met: 3.1 times ([#357](https://github.com/Rawframe-Project/maul-vfx/issues/357)) |

On both the library's side and the plain loop's, size and colour over life are made for the records alone. The records take about 380 instructions a particle against the plain loop's 183, and one ground plane adds 225 where the plain loop's test adds 3.5; the library's collision sweeps the particle's radius and keeps contacts and events, which the plain loop does not. Instruction counts are steady from run to run; each time is the fastest of the program's runs on the day, at load averages of 5 to 15. The ground's instructions were counted again when bounces came to be worked out at the time of their touch (708 before); its time did not move, 35.0 ns before and 34.3 after on one busier day.

### The library's own targets

| Case | Measured | Target | Status |
|---|---|---|---|
| Sprite update | 7.21 ns (133.6) a particle | 10 ns | met |
| Sprite update, one octave of turbulence | 117.37 ns (2,045.5) | 150 ns | met |
| Sprite update, baked turbulence | 63.31 ns (817.1) | 70 ns | met |
| Collision with 3 planes and a sphere, the extra | 15.18 ns (262.7) | 8 ns | not met ([#357](https://github.com/Rawframe-Project/maul-vfx/issues/357)) |
| Packing records | 14.84 ns (379.6) | 3 ns | not met ([#356](https://github.com/Rawframe-Project/maul-vfx/issues/356)) |
| Radix sort for a view, the extra | 11.81 ns (133.0) | 10 ns | not met ([#359](https://github.com/Rawframe-Project/maul-vfx/issues/359)) |
| Ribbon output, 2 pieces a segment | 184.47 ns (2,106.8) a point | 15 ns | not met ([#358](https://github.com/Rawframe-Project/maul-vfx/issues/358)) |
| An idle emitter | 15.89 ns (372.2) a step | 50 ns | met |
| A finished instance | 12.21 ns (316.2) a step | 20 ns | met |
| A sprite particle's memory | 90 bytes | 64 bytes | not met ([#360](https://github.com/Rawframe-Project/maul-vfx/issues/360)) |
| An instance's fixed memory, one emitter | 4,032 bytes | 1,024 bytes | not met ([#361](https://github.com/Rawframe-Project/maul-vfx/issues/361)) |
| The compiled effect's memory | 13,200 bytes | 16,384 bytes | met |
| A rigid body's step, growth from 1,001 to 15,626 bodies of mixed sizes | 0.98 times the instructions (18,189.2 to 17,891.9 a body) | 1.25 times | met |

### The GPU part

`tools/gpu_differential.cc` runs the same emitter at 1,000, 100,000 and 1,000,000 particles on an NVIDIA GeForce RTX 5080 under Windows ([development.md](../operations/development.md#the-gpu-differential)): the library through Maul RHI's Direct3D 12 driver, a planned instance's step and its simulation's passes, then the same with its sprites expanded on the GPU into four vertices of 24 bytes and six indices each, what a host's renderer draws from; and Effekseer 1.8's GPU particles through its Direct3D 11 renderer, its update, its compute and its drawing into a target of 1920 by 1080, its vertex shader building each sprite from the particle buffers. Each figure is a frame from its update to its completion, each frame waited for alone by checking it until it finishes on both sides, so neither includes the time the system takes to wake a sleeping thread, the fastest of 360, since other programs share the GPU; for Effekseer, also the GPU's time of its compute and of its drawing from timestamps. The figures are the quietest of the program's runs on the day; on a busier GPU both sides slow alike. Maul RHI's timestamps are written at pass boundaries and two passes' times are not ordered, so the library's figure is the whole frame's, the step on the CPU and the submission included. The library draws nothing; a host's drawing of its quads would add to its figure what Effekseer's drawing costs.

The target: the library's simulation and quads at most Effekseer's whole frame, and its frame with next to no particles at most twice Effekseer's.

| Particles | Maul VFX: simulation | Maul VFX: simulation and quads | Effekseer: frame | Effekseer's GPU compute | Effekseer's GPU drawing | Status |
|---|---|---|---|---|---|---|
| 1,000 | 0.166 ms | 0.196 ms | 0.037 ms | 0.010 ms | 0.006 ms | not met: 5.3 times ([#366](https://github.com/Rawframe-Project/maul-vfx/issues/366)) |
| 100,000 | 0.221 ms | 0.309 ms | 0.233 ms | 0.021 ms | 0.179 ms | not met: 1.3 times ([#365](https://github.com/Rawframe-Project/maul-vfx/issues/365)) |
| 1,000,000 | 0.850 ms | 1.637 ms | 2.200 ms | 0.172 ms | 1.906 ms | met: 0.74 |

The library's frame is a wall-clock interval and Effekseer's compute a GPU interval, so the two compare by what each particle adds: from 1,000 particles to a million the library's simulation adds 0.684 ms, about 0.68 ns a particle, and Effekseer's compute 0.162 ms, about 0.16 ns, some four times less. Most of Effekseer's frame at a million is drawing a million sprites.
