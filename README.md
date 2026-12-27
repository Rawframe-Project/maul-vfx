<h1 align="center">Maul VFX</h1>

<p align="center"><b>Visual effects in C that replay to the last bit.</b><br>
Particles, ribbons, cloth, smoke, fire and liquids, handed to any renderer as data.<br>
The core has no dependencies. MIT.</p>

<p align="center">
<a href="https://github.com/Rawframe-Project/maul-vfx/actions/workflows/ci.yml"><img src="https://github.com/Rawframe-Project/maul-vfx/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
<a href="https://github.com/Rawframe-Project/maul-vfx/releases"><img src="https://img.shields.io/github/v/release/Rawframe-Project/maul-vfx?color=ff7a1a" alt="Release"></a>
<a href="LICENSE"><img src="https://img.shields.io/github/license/Rawframe-Project/maul-vfx?color=565d65" alt="License: MIT"></a>
<a href="https://scorecard.dev/viewer/?uri=github.com/Rawframe-Project/maul-vfx"><img src="https://api.scorecard.dev/projects/github.com/Rawframe-Project/maul-vfx/badge" alt="OpenSSF Scorecard"></a>
</p>

<p align="center"><img src="docs/media/cut.webp" width="100%" alt="An abrasive disc cuts into a steel beam in a dark hall. Thousands of sparks fly off, bounce from the floor and a concrete block, split and die, and smoke drifts up."></p>

<p align="center"><a href="docs/user/getting-started.md">Get started</a> · <a href="docs/user/getting-started.md#samples">Samples</a> · <a href="https://rawframe-project.github.io/maul-vfx/">Documentation</a></p>

43,406 sparks, splinters and embers in 3.5 seconds, shown at half speed. Maul VFX computed the path, bounce, heat and end of each one, the smoke, and the lamps that light the steel. STATE is a running hash of the particles and the smoke, and one thread and six give the same one at every step. The run is drawn in Blender, which adds the saw, the beam, the hall and the glow.

## What one millimeter does

<img src="docs/media/one-mm.webp" width="100%" alt="Steel shot pours onto a steel ball in three bins. The first two, stepped on one thread and on eight, match shot for shot. In the third the ball stands 1 mm to the side, and more and more shot turns orange as it leaves its first path.">

Three worlds, the same seeds. The first is stepped on one thread and the second on eight: every shot lands in the same place, and the two hashes agree at every step. In the third, the ball stands 1 mm to the side. A shot turns orange when it is more than 1 cm off the path it took in the first world. Maul VFX computed every shot, and Blender drew them with the bins and the balls.

Effects are that sensitive, so two machines agree only if every bit agrees. On the CPU, Maul VFX is built and tested to give the same bits on every platform, compiler and thread count. An explosion looks the same to every player, and a replay needs only the seed and the steps.

## See it move

<table>
<tr>
<td width="50%"><img src="docs/media/fire.webp" width="100%" alt="Seen from the side, a fire burns under a hanging ball. The flames split around it, curl up on both sides and cool to smoke, with small embers in the draft."><br><b>Smoke and fire, in 2D.</b> Fuel burns on a grid of 240 by 150 cells, flows around the ball and carries embers. The same gas runs in 3D.</td>
<td width="50%"><img src="docs/media/water.webp" width="100%" alt="A block of water collapses, hits an orange ball, throws a curl into the air, runs up the far wall and comes to rest."><br><b>Liquids, in 2D.</b> 5,600 drops keep their distance and get one meshed surface. They run in 3D too, and particles can float on water.</td>
</tr>
<tr>
<td width="50%"><img src="docs/media/cloth.webp" width="100%" alt="A steel ball punches through a hanging orange cloth. The cloth stretches, tears around the ball, swings and hangs still with a hole in it."><br><b>Cloth and ropes.</b> They pin, tear and flutter. Rigid bodies tumble, stack and sleep.</td>
<td width="50%"><img src="docs/media/flock.webp" width="100%" alt="A school of 500 fish swims in a ring around two rocks, white on the way left and orange on the way right."><br><b>Crowds.</b> Flocking, steering, contacts and links between neighbors.</td>
</tr>
</table>

Maul VFX computed what moves in these four, and a small script drew it.

Particles are born at a rate, in bursts or from events, on points, lines, shapes and meshes. Wind, attractors, vortices, turbulence and vector fields move them. They collide with planes, spheres, boxes, heightfields and distance grids, with your scene through queries your program answers, and with the camera's depth image.

**In 2D,** gases, liquids and their surfaces have a form of their own: one layer of cells, drops that keep to a plane, a surface made of lines. Ordinary particles are always 3D. They stay at z = 0 when their shape, velocity, forces and colliders all lie in that plane; turbulence or a cone of directions takes them out of it.

## Any renderer

The library draws nothing. After a step the program asks for what it needs, in its own buffer layout: sorted records, quads, ribbons, tubes, lights, meshes, and gas and water fields.

```c
// Sparks: 900 a second in a cone, falling, bouncing on the floor.
static const mvfxCollider floor = {.kind = mvfx_colliderPlane, .normal = {0.0f, 1.0f, 0.0f}};
mvfxEmitterDef sparks = mvfxDefaultEmitterDef();
sparks.rate = 900.0f;
sparks.lifetime = mvfxMakeRangeSource(0.4f, 1.0f);
sparks.shape.offset[1] = 0.9f;
sparks.velocity = (mvfxVelocity){.mode = mvfx_directionCone,
                                 .direction = {-1.0f, 0.0f, 0.0f},
                                 .coneAngle = 0.2f,
                                 .speed = mvfxMakeRangeSource(5.0f, 11.0f)};
sparks.motion.gravity[1] = -9.81f;
sparks.colliders = &floor;
sparks.colliderCount = 1;
sparks.collision.enable = true;
sparks.collision.restitution = 0.4f;
```

[Getting started](docs/user/getting-started.md#a-first-effect) makes an effect from such an emitter, steps it and reads its particles. Effects can also be [files](docs/user/effect-files.md), which are checked as hostile input when they are read.

## On the GPU

The same effects run in compute kernels on Vulkan, Direct3D 12, Metal and WebGPU, through [Maul RHI](https://github.com/Rawframe-Project/maul-rhi). Counts, serials and life spans equal those of the CPU path; positions and other floats agree within stated tolerances, not to the bit. `-DMAUL_VFX_RHI=ON` adds [the GPU part](docs/user/gpu.md), which also lists what it does not run.

## How fast is it?

<img src="docs/media/benchmark.svg" width="100%" alt="Maul VFX against Effekseer 1808, 100,000 particles, 1 thread: move them, write them out 20.9 to 299 ns, the same, with a ground 30.9 to 312 ns. Maul VFX against a plain C loop, 100,000 particles, 1 thread: move them 5.7 to 2.3 ns, move them, write them out 20.9 to 12.5 ns, the same, with a ground 30.9 to 15 ns.">

Each heading is one match. The bar runs to the side of the winner, orange for Maul VFX and grey for the rival, and the two times stand on the right. The bars are on a logarithmic scale: read the factors, not the lengths. The same emitter with about 100,000 particles alive, and the processor's time for one particle in one step.

- **Ahead:** [Effekseer 1808](https://github.com/effekseer/Effekseer/tree/1808) on the processor.
- **Behind:** Effekseer on the graphics card, at 1,000 particles and still at 100,000: 0.31 against 0.23 ms for a frame, though Maul VFX's draws nothing yet. At a million Maul VFX is ahead, with 1.64 against 2.20 ms. These frames are measured with 0.16.1 on an RTX 5080 under Windows.
- **Behind:** a bare loop that a program might write for itself. That is the price of exact results, checks and features.

The chart is measured by the project on Linux under WSL 2, while other jobs ran. The [performance page](docs/internals/performance.md) has the method, every number and the targets that are not met yet.

## Maul VFX or Effekseer?

| Choose Maul VFX if you need | Choose [Effekseer](https://github.com/effekseer/Effekseer) if you need |
|---|---|
| The same effect on every machine and in every replay | An editor for artists |
| Smoke, liquids, cloth and rigid bodies in one effect | Renderers and engine plugins that are ready to use |
| Data for your own renderer, from a plain C API | An effects tool proven in shipped games |

## Quick start

You need CMake 3.25 and a C23 compiler: GCC 14, Clang 19 or newer, Apple Clang, or `clang-cl` on Windows. Your own code can be C17 or C++17.

```sh
git clone https://github.com/Rawframe-Project/maul-vfx.git
cd maul-vfx
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix /path/to/prefix
```

On Windows, add `-T ClangCL` to the first `cmake` line and `--config Release` to the other two. Visual Studio needs its component "C++ Clang tools for Windows" for that.

On Ubuntu 24.04, whose default compiler is older, install `gcc-14` and add `-DCMAKE_C_COMPILER=gcc-14` to the first `cmake` line, in a fresh build directory. Then, in your project:

```cmake
find_package(maul-vfx REQUIRED CONFIG)
target_link_libraries(app PRIVATE maul-vfx::maul-vfx)
```

`pkg-config maul-vfx` works too.

**Platforms:** Linux on x86-64 and arm64, macOS, Windows, and the web through Emscripten.

## What to know first

- **Below 1.0.** A minor release may change the API or the results of an effect; the [changelog](CHANGELOG.md) says which.
- **The same steps for the same result.** Births and deaths fall on exact ticks however time is cut into steps. Collisions, varying forces and fluids depend on the length of the steps, so machines that must agree step alike.
- **Memory** comes from the program's allocator when an object is made; stepping allocates nothing.
- **Threads** are the program's own. The library starts none and hands its work to the program's task system.

## Learn more

[Effects](docs/user/effects.md) · [Collision](docs/user/collision.md) · [Fluids](docs/user/fluids.md) · [Ribbons, trails and beams](docs/user/ribbons.md) · [Output](docs/user/output.md) · [How determinism works](docs/internals/determinism.md) · [All pages](docs/README.md)

Maul VFX is one of the Maul libraries, standalone C libraries that share one set of conventions. For the solid things around an effect there is [Maul3D](https://github.com/Rawframe-Project/maul3d), a physics engine.

## Contributing

Bug reports and questions are welcome. Pull requests are accepted for issues a maintainer has approved; see [CONTRIBUTING.md](https://github.com/Rawframe-Project/.github/blob/main/CONTRIBUTING.md). Maul VFX is developed with AI coding agents, directed and reviewed by its maintainers; outside contributions follow the [AI policy](https://github.com/Rawframe-Project/.github/blob/main/AI_POLICY.md).

## License

[MIT](LICENSE). A program with the GPU part passes on [two texts of Maul RHI](docs/user/gpu.md#license-texts-to-pass-on) as well.
