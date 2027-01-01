# Changelog

All notable changes to this project are recorded here, grouped as
Added, Changed, Fixed, Removed and Security. The project uses
[Semantic Versioning](https://semver.org/). Before 1.0.0, any release
may change the API, the ABI, the effect file format and the
simulation's results.

## [0.30.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.29.0...v0.30.0) (2027-01-01)


### ⚠ BREAKING CHANGES

* **collide:** rigid bodies that touch something turn otherwise than in 0.29.0: they keep the momentum their contacts leave them. Recorded inputs do not replay to the same frames.
* **collide:** rigid bodies that touch along a line or at a point rub otherwise than in 0.29.0: a lying capsule rolls however it is pushed, a thrown one no longer gains energy from friction, and a box that stands on a face less than half as wide as long tips where it slid when it is pushed askew. Recorded inputs do not replay to the same frames.
* **gpu:** the GPU part needs Maul RHI 0.53.1. On Direct3D 12 a pipeline that finds no memory fails with `mvfx_errorCapacity` where it was `mvfx_errorPlatform`, and a buffer or texture refused for another reason than memory with `mvfx_errorPlatform` where it was `mvfx_errorCapacity`.

### Fixed

* **collide:** balance a patch's friction only where its load can move ([#543](https://github.com/Rawframe-Project/maul-vfx/issues/543)) ([ddc1554](https://github.com/Rawframe-Project/maul-vfx/commit/ddc15543cc6a8e5d980d3a0edb34bfc87c8f6c28))
* **collide:** keep the momentum of a body its contacts turn ([#544](https://github.com/Rawframe-Project/maul-vfx/issues/544)) ([67dcdf8](https://github.com/Rawframe-Project/maul-vfx/commit/67dcdf854dae65ddece40337082465a169da51f1))


### Changed

* **collide:** ask only the colliders a flight can reach ([#540](https://github.com/Rawframe-Project/maul-vfx/issues/540)) ([8ab412c](https://github.com/Rawframe-Project/maul-vfx/commit/8ab412c1d4a2c4a9e8156edfc7e36aefd49500bf)), refs [#357](https://github.com/Rawframe-Project/maul-vfx/issues/357)
* **kernels:** hide the counts of loops with much in them ([#537](https://github.com/Rawframe-Project/maul-vfx/issues/537)) ([afc48b7](https://github.com/Rawframe-Project/maul-vfx/commit/afc48b763738cc81f05c02ec46c0e51c402a21ad))
* **ribbon:** work a ribbon's curve out four numbers at once ([#539](https://github.com/Rawframe-Project/maul-vfx/issues/539)) ([a8e7a59](https://github.com/Rawframe-Project/maul-vfx/commit/a8e7a59b141471ba30e3761151af0fae9f224cee)), refs [#358](https://github.com/Rawframe-Project/maul-vfx/issues/358)


### Build

* **gpu:** take Maul RHI 0.53.1, which tells memory from other faults ([#542](https://github.com/Rawframe-Project/maul-vfx/issues/542)) ([5b8215c](https://github.com/Rawframe-Project/maul-vfx/commit/5b8215c3b3d0726ced2769d149ee408e7af7bf53))

## [0.29.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.28.1...v0.29.0) (2027-01-01)

**Spinning bodies keep their spin, and particles cost less on the CPU.** A ball
spun fast on a smooth floor lost half its spin in a second by itself, and keeps
all of it now. Moving a sprite and writing what a renderer draws takes 184
instructions a particle, where 0.28.1 took 491 and a loop written by hand takes
230.

### Before you update

- **Write your effect files again.** Their format is 11, and files of earlier
  releases are refused with `mvfx_errorVersion`. A JSON form changes only the
  number at its head, to `"format": 13`. Put the library's version into the key
  of any cache of such files.
- **Compile your program again.** `mvfxCoverCoupling` has a new field
  `readOnly` between `covers` and `opacity`, so an initializer that names no
  fields has to be adapted. `mvfxEmitterStats` has a new last field, and the GPU
  part's statistics record 57 words instead of 56.
- **Programs with their own GPU code for covers must honor `readOnly`:** an
  emitter's particles are no part of the covers whose bits it sets.
- **Effects with rigid bodies look a little different, so look at them once.**
  Bodies that touch something keep the spin they used to lose. Where you set
  less friction or angular drag to make up for that, set it back. Take
  recorded states and hashes of every effect with rigid bodies that collide
  anew. All other effects keep every bit on the CPU path. Play the same
  version on every machine that has to get the same result.

### Added

- **An emitter may only read some of its covers**
  ([#513](https://github.com/Rawframe-Project/maul-vfx/pull/513)). Leaves in
  smoke can darken the ground under the sun and still take the sky's shade
  without casting any there: `mvfxCoverCoupling.readOnly`, a bit a cover.
- **Bodies that found their pool of contacts full are counted**
  ([#527](https://github.com/Rawframe-Project/maul-vfx/pull/527)):
  `mvfxEmitterStats.rigidPoolFullBodyCount`. Above 0, `maxBodyContacts` is too
  small for the pile.

### Fixed

- **A rigid body no longer loses spin by touching something**
  ([#534](https://github.com/Rawframe-Project/maul-vfx/pull/534)). What is left
  after one second of a ball's spin on a floor without friction, at 60 steps a
  second:

  | Spin | 0.28.1, at 1, 2, 4 substeps | Now, at any |
  |---|---|---|
  | 10 rad/s | 94 %, 97 %, 98 % | 100 % |
  | 40 rad/s | 55 %, 69 %, 80 % | 100 % |
  | 80 rad/s | 31 %, 43 %, 56 % | 100 % |

  A body of unequal sides still gains some while it tumbles, less the more
  substeps it has: [the guide](https://rawframe-project.github.io/maul-vfx/) says
  how much, and asks for 4 or more for bodies that tumble fast.
- **Thin needles spin on the GPU as on the CPU**
  ([#531](https://github.com/Rawframe-Project/maul-vfx/pull/531)). On some cards,
  an RTX 5080 among them, their spin about their length drifted by a thousandth
  a step.

### Changed

- **A sprite's step takes about half the time**
  ([#525](https://github.com/Rawframe-Project/maul-vfx/pull/525)), and its
  records a third
  ([#526](https://github.com/Rawframe-Project/maul-vfx/pull/526)):

  | About 100,000 sprites, instructions a particle | 0.28.1 | Now | By hand | Effekseer |
  |---|---|---|---|---|
  | The step | 111 | 63 | 47 | 1,294 |
  | The step and the records | 491 | 184 | 230 | 1,819 |
  | The same on a ground | 717 | 356 | 233 | 2,099 |

  User instructions from the processor's counter, Clang 20, Release, counted by
  `tools/effekseer_differential.cc`.
- **The GPU part needs Maul RHI 0.52.1,** where it took 0.52.0
  ([#514](https://github.com/Rawframe-Project/maul-vfx/pull/514)). A game no
  longer stutters when a frame needs a little more memory than any before.
  Your own shader containers stay good.
- **Ribbons are written in half the time**
  ([#522](https://github.com/Rawframe-Project/maul-vfx/pull/522)): 60 ns a
  point instead of 140 for a ribbon of 40,000 points.
- **A long row of sleeping boxes no longer stops the game when it wakes**
  ([#519](https://github.com/Rawframe-Project/maul-vfx/pull/519)). When a row of
  1,000 crates was touched at one end, that one frame took a third of a second,
  and 4,000 took 5 seconds. Now 4,000 take 6 ms. This is the CPU path; the GPU
  part still wakes them in rounds
  ([#518](https://github.com/Rawframe-Project/maul-vfx/issues/518)).
- **Emitters whose particles live for hours no longer slow down**
  ([#520](https://github.com/Rawframe-Project/maul-vfx/pull/520)). A full
  emitter of 100,000 with the longest life took a second a step and takes
  1.3 ms.
- **Capsules lie on boxes the same way on the CPU and on the GPU**
  ([#516](https://github.com/Rawframe-Project/maul-vfx/pull/516)). Where one
  rests is worked out now, not searched for.
- **A pile of too many bodies costs the CPU what its pool holds**
  ([#527](https://github.com/Rawframe-Project/maul-vfx/pull/527)). One effect file
  of 4.7 KB made a step take 0.73 s; it takes 0.17 now.

### Known

- **A body of unequal sides gains some spin while it tumbles against a
  surface** ([#535](https://github.com/Rawframe-Project/maul-vfx/issues/535)),
  less with more substeps.
- **A rotation speed over life above 1 turns a held rigid body's spin around**
  ([#536](https://github.com/Rawframe-Project/maul-vfx/issues/536)). Leave it
  at 1 for bodies that lie on something.
- **A long thin body can spin up as one end touches a rough floor**
  ([#533](https://github.com/Rawframe-Project/maul-vfx/issues/533)), about 3 of
  100 capsules ten times as long as wide. Make it thicker where that shows.
- **A very heavy effect can still hold a slow card until Windows resets it**
  ([#523](https://github.com/Rawframe-Project/maul-vfx/issues/523)): 16,384 fast
  particles in 16 distance grids did so on the Radeon of a Ryzen with Vulkan.

## [0.28.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.28.0...v0.28.1) (2026-12-31)

**Cloth and rigid bodies start sooner on a GPU that has not compiled their
shaders before.** On the slowest GPU we tested, some of them still take more
than 20 seconds
([#486](https://github.com/Rawframe-Project/maul-vfx/issues/486)).

### Changed

- **An effect compiles less code it does not need**
  ([#511](https://github.com/Rawframe-Project/maul-vfx/pull/511)). Cloth and
  chains that collide have a shader of their own now, and so have bodies in the
  shape of a hull. The rest no longer waits for that code.

  | First compile of one shader, Vulkan | Radeon of a Ryzen | RTX 5080 |
  |---|---|---|
  | Cloth that meets nothing | 30 s, now 11 s | 6.7 s, now 4.1 s |
  | Cloth that collides | 30 s, now 23 s | 6.7 s, now 7.6 s |
  | Rigid bodies | 28 s, now 13 s | 11.5 s, now 6.9 s |
  | Rigid bodies, hulls | 28 s, now 23 s | 11.5 s, now 8.1 s |
  | Births of rigid bodies | 42 s, now 23 s | 15.6 s, now 6.3 s |
  | Births of rigid bodies, hulls | 42 s, now 27 s | 15.6 s, now 9.5 s |

  These are single runs on a PC in use, so the tenths mean little. Colliding
  cloth got slower on the RTX 5080.
- **A program grows by about 2.4 MB** if it uses the GPU part, for the added
  shaders.

### Taking this release

- **Nothing to change.** The API, the effect files and all results of the CPU
  path stay.
- **On the GPU a few last bits can move,** within the tolerances. In our tests
  that was capsules with Vulkan and cloth in wind with Direct3D 12.
- **Every pipeline cache starts anew for the shaders of cloth and rigid
  bodies,** so the first start after the update compiles them once more.

## [0.28.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.27.0...v0.28.0) (2026-12-29)

**Every random number comes from a hash of the library's own.** Before, they
came from a published function that we found no license for.

Two things to know before you take it:

- **The same seed gives another effect.** Its places, speeds, colors and noise
  are drawn anew, on the CPU path and on the GPU. On the whole an effect looks
  as it did. Choose a seed again if you picked it by eye.
- **The GPU part needs Maul RHI 0.52.0,** which refuses every shader container
  cooked before it.

### Changed

- **Random numbers**
  ([#505](https://github.com/Rawframe-Project/maul-vfx/pull/505), closes
  [#497](https://github.com/Rawframe-Project/maul-vfx/issues/497)). All bits of
  a word from `mvfxDrawModuleRandom` can be used now; before, the low ones were
  far from even.
- **Turbulence takes a little longer with Vulkan:** 262,144 particles took
  about 0.02 ms more a frame at 3 octaves on an RTX 5080, and 0.07 ms at 8.
  Direct3D 12 showed no difference.

### Taking this release

- **Cook your own shader containers again** with the tools of Maul RHI 0.52.0,
  if your program uses the GPU part. That includes a cache on a player's disk.
  An older container is refused with `mrhi_errorVersion`. This library's
  kernels come cooked
  ([#507](https://github.com/Rawframe-Project/maul-vfx/pull/507)).
- **A program that brings Maul RHI itself** installs 0.52.0 and compiles against
  it again.
- **Read the notes of Maul RHI**
  [0.51.3](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.51.3)
  and
  [0.52.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.52.0).
  A shader that samples a texture in a way a browser would refuse is now
  refused everywhere, with `mrhi_errorFormat`. A driver built outside its tree
  has to be built again.
- **Take the same version on every machine** that steps an effect for the same
  result, and take recorded states and hashes anew.

### Origins

**If you ship 0.27.0 or an earlier release,** know that its random numbers are
pcg4d, written after the listing in a paper by Mark Jarzynski and Marc Olano
([#497](https://github.com/Rawframe-Project/maul-vfx/issues/497)). We found no
license for that code. This release has none of it.

### Results

- Every random value changes, on both paths, and so does every golden hash.
- The effect file format and the GPU part's tolerances stay as they were.

## [0.27.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.26.0...v0.27.0) (2026-12-28)

**A bounce reaches the same height at every frame rate.** Dropped from 1 m at
a restitution of 1, a particle came back to 1.14 m at 30 steps a second and
climbed with every further bounce. Now it keeps its height, and one that lies
on a floor or a slope moves the same at 30, 60 and 240.

Two things to know before you take it:

- **Every effect whose particles collide moves otherwise,** on the CPU path and
  on the GPU. Births in a mesh's volume lie elsewhere, and some last bits
  change (see Results).
- **The GPU part needs Maul RHI 0.51.2,** where it took 0.49.1.

### Added

- **`mvfxEffect_GetCoverCount`** says how many covers an effect has, whether or
  not an emitter is in them
  ([#490](https://github.com/Rawframe-Project/maul-vfx/pull/490)).
- **An install carries the license,** in `share/licenses/maul-vfx`
  ([#498](https://github.com/Rawframe-Project/maul-vfx/pull/498)).

### Fixed

- **Bounces that gained height at long steps**
  ([#495](https://github.com/Rawframe-Project/maul-vfx/pull/495), closes
  [#488](https://github.com/Rawframe-Project/maul-vfx/issues/488)). A bounce
  is worked out at the time of its touch. Before, the velocity it turned had
  already taken the whole step's gravity.
- **An effect of a gas or a water alone** plays on the GPU
  ([#484](https://github.com/Rawframe-Project/maul-vfx/pull/484), closes
  [#483](https://github.com/Rawframe-Project/maul-vfx/issues/483)). It took an
  emitter beside it before.
- **The map of a cover no emitter is in** is written, and holds no body
  ([#490](https://github.com/Rawframe-Project/maul-vfx/pull/490), closes
  [#485](https://github.com/Rawframe-Project/maul-vfx/issues/485)). Before, the
  frame failed.
- **Births, turns, orbits and pours on drivers that round a division loosely,**
  as NVIDIA's and AMD's do with Vulkan
  ([#440](https://github.com/Rawframe-Project/maul-vfx/pull/440)). The GPU part
  now divides exactly there, with Vulkan and Direct3D 12, so particles that
  orbit or turn far in a step stay by the CPU path. On Metal and in browsers
  nothing changes.
- **A build tree that is kept** builds Maul RHI again when an update moves its
  version ([#500](https://github.com/Rawframe-Project/maul-vfx/pull/500)).
  Before, the old release's objects could stay, and every instance was refused
  with `mrhi_errorVersion`.

### Origins

**Five short pieces are written anew**
([#498](https://github.com/Rawframe-Project/maul-vfx/pull/498), closes
[#496](https://github.com/Rawframe-Project/maul-vfx/issues/496)): a hull's
mass, the nearest points of simplices and of two segments, a random point in a
tetrahedron, and the rounding to a half float. They followed published code of
David Eberly, Christer Ericson, C. Rocchini and P. Cignoni, and Microsoft step
by step. The issue names each file and its source.

**If you ship 0.26.0 or an earlier release,** know that it carries code after
two libraries without their notices: a hull's mass after Geometric Tools
(Boost Software License 1.0) and the rounding to a half float after DirectXMath
(MIT). Pass those two license texts on with it, or move to this release.

**If you ship the GPU part, of this release or any before,** pass on two texts
of Maul RHI: its `LICENSE` and `LICENSES/BSD-3-Clause-tlsf.txt`. Its allocator
follows Matt Conte's TLSF, and no release before this one said so.
[The page of the GPU part](https://github.com/Rawframe-Project/maul-vfx/blob/v0.27.0/docs/user/gpu.md#license-texts-to-pass-on)
says where both lie; Maul RHI carries the second since 0.51.2
([#501](https://github.com/Rawframe-Project/maul-vfx/pull/501)).

**One question is open: the random numbers.** The core and the GPU part still
draw them with pcg4d, after a listing in a paper of Mark Jarzynski and Marc
Olano, and we found no license for that code
([#497](https://github.com/Rawframe-Project/maul-vfx/issues/497)). A function
of our own takes its place in one of the next releases. Every random draw
then changes, on both paths.

### Results

**Particles that collide.** What changes and what stays:

- **At 60 steps a second** friction takes what it took. A bounce is somewhat
  lower than before, since it no longer gains the step's gravity. Raise
  `restitution` where an effect was tuned to bounce as high as it did.
- **A particle comes to rest by itself.** `restSpeed` is needed on level ground
  no more. On a slope a particle slides at a steady speed, and rests with a
  `friction` of 1, or with a `restSpeed` above what the slope's pull gives it
  in 1/60 s. A wind that starts later moves it again when it is that strong.
- **Off a flat surface the frame rate no longer matters:** ten seconds of
  bounces stay within 1.2e-5 of their height at 30, 60 and 240 steps a second.
- **Off a curved one a little is left.** Of sparks on a ball and a floor, 32
  against 256 steps a second, 381 of 29,209 records are more than 1 mm apart
  and the farthest 13 mm. In 0.26.0 it was 19,412, the farthest 0.52 m.

What is asked once a step still depends on the step's length: turbulence,
fields, a speed limit, flocks, and the solvers of cloth, bodies and fluids.
[What a step's length changes](https://github.com/Rawframe-Project/maul-vfx/blob/v0.27.0/docs/internals/determinism.md#what-a-steps-length-changes)
lists it. Machines that must show the same thing take the same steps.

**Births in a mesh's volume** lie elsewhere, as evenly as before.

**Last bits alone** change for bodies that are hulls or touch one, and for
capsules that meet each other. On the GPU part, with Vulkan and Direct3D 12,
they also change for births, for particles that turn or orbit, for balls and
cubes that turn, for bodies that meet, and for what is pushed or poured into
water.

Take recorded states and hashes of such effects anew. A program that steps them
on two machines needs the same version on both. The effect files and the
tolerances stay.

### What it costs

Measured on a GeForce RTX 5080 and a Ryzen 9 9950X against 0.26.0's kernels or
the step before.

- **A frame on the GPU** takes what it took: sparks, cloth, gases, water, bodies
  and births. The largest difference that held in most rounds is 3 % on
  balls with Direct3D 12, 0.04 ms for 65,536 of them.
- **Particles that turn and orbit** take less with Vulkan on the RTX 5080: 262,144
  of them 0.40 ms a frame instead of 0.50, the middle of six rounds and less in
  each of them ([#500](https://github.com/Rawframe-Project/maul-vfx/pull/500)). The
  kernels are cooked otherwise; what they compute is the same.
- **The first compile of the birth kernels** takes longer. Drivers keep the
  result, so a player waits for it once.

  | Seconds, before → now | RTX 5080, Vulkan | RTX 5080, Direct3D 12 | Radeon of the Ryzen, Vulkan |
  |---|---|---|---|
  | births | 2.5 → 3.5 | 1.6 → 1.9 | 3.2 → 3.7 |
  | births among colliders | 5.6 → 8.2 | 3.8 → 4.6 | 7.1 → 7.5 |

- **On the CPU path** a particle that lies on a floor takes 12 ns a step where it
  took 24, and one that bounces now and then 11 where it took 7. A particle
  that meets nothing takes the same.

### Update

- **If your program brings Maul RHI itself,** install 0.51.2, compile against
  it again and hand the GPU part devices of it. Read its notes of
  [0.50.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.50.0) to
  [0.51.2](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.51.2).
  Containers your program cooked load as they are; a driver of your own is
  built again. On Direct3D 12 a device now opens on cards whose driver
  refuses one of Maul RHI's own programs, and what the card still uses is no
  longer released after a wait that ran out of time. A program can also ask why
  a card was left out.
- **The first pipelines on Direct3D 12 take longer,** once for a device: its
  first compute pipeline, and your own first graphics pipeline whose vertex
  shader reads the vertex or instance number, each 16 to 143 ms at the first
  start on a computer. `mrhiDevice_PrepareIndirect` takes both while the
  program loads.
- **If your program holds the Direct3D 12 queue with a fence of its own,**
  signal it before the next submission, or from another thread:
  `mrhiDevice_SubmitFrame` may now wait for earlier frames.
- **A driver of Maul RHI outside its tree** has three more conformance cases to
  pass: `binding.free_math`, `api.queries_dropped` and
  `binding.sampler_tables_turn`.
- **A pipeline cache that a program kept** no longer holds the kernels that
  changed, those of the simulation above all: the first start after the update
  compiles them once more.
- **`mvfxEmitterPlan` has a new field, `slideDrag`,** for a simulation of your
  own that runs the plans.

## [0.26.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.25.1...v0.26.0) (2026-12-26)

**Cloth takes Vulkan a twelfth of the time on an RTX 5080:** 256 sheets take
2.3 ms a frame, where they took 29. A crowd of 512 boxes that meet each other
takes 24 ms, where it took 35. On an integrated Radeon cloth is 3.6 times as
fast.

Two things to know before you take it:

- **The GPU part needs Maul RHI 0.49.1,** where it took 0.47.0.
- **Gases with MacCormack's advection move otherwise,** on the CPU path too.

### Faster

- **Cloth, chains and rigid bodies that meet each other, with Vulkan**
  ([#479](https://github.com/Rawframe-Project/maul-vfx/pull/479),
  [#482](https://github.com/Rawframe-Project/maul-vfx/pull/482), closes
  [#472](https://github.com/Rawframe-Project/maul-vfx/issues/472)). The
  drivers of NVIDIA and AMD ran a kernel's function calls as calls. For the
  two kernels where it pays the calls now stand in their place. Milliseconds a
  frame with Vulkan, the middle of three rounds:

  | | 0.25.1 | 0.26.0 |
  |---|---|---|
  | 65,536 particles of cloth, RTX 5080 | 29.3 | 2.3 |
  | one crowd of 512 boxes, RTX 5080 | 35.5 | 24.4 |
  | 20 crowds of 16 boxes, RTX 5080 | 12.7 | 9.5 |
  | 16,384 particles of cloth, integrated Radeon | 184 | 50 |

  Lone rigid bodies and births take what they took, and so does everything
  with Direct3D 12. On the Radeon a crowd of 128 boxes gains nothing that
  counts, 16.7 to 16.4 ms.

**What it costs:**

- **The very first start with cloth or chains is long on an integrated Radeon
  with Vulkan** (Windows, driver 24.10.24 of June 2024): 32 to 51 s to
  compile the kernel, where it took 8. The RTX does not pay that. A newer AMD
  driver, Linux's own and phones were not tried. Set `hostBuilds` in
  `mvfxGpuDef` and build the pipelines on a thread of your own, so that the
  program goes on; until the effect is ready it can play on the CPU path.
  Without it the calling thread stands still for that time. Keep the pipeline
  cache: then only the first start pays, and the first after a new driver or
  an update that refuses the cache, as this one does
  ([the GPU part](https://github.com/Rawframe-Project/maul-vfx/blob/v0.26.0/docs/user/gpu.md)).
- **Every program that links the GPU part grows** by 1.5 MB, whatever API it
  draws with, since each carries the kernels for all of them.
- **The pipelines a program keeps** on NVIDIA's Vulkan grow as well, for one
  with a crowd of boxes from 13.3 to 23.6 MB.

### Results

**A gas with `mvfx_gasMacCormack` moves otherwise,** on the CPU path and on the
GPU ([#480](https://github.com/Rawframe-Project/maul-vfx/pull/480)). It is
sharper, with peaks that stay higher: 0.96 where they were 0.88 in a test. Past
the range of the points a value was sampled from, the correction now fades back
to the plain value and is not cut off, so a last bit at that range's end no
longer parts the CPU and the GPU. A rarer place where one still can is left
([#429](https://github.com/Rawframe-Project/maul-vfx/issues/429)). Look again
at effects tuned with it, and take recorded states and hashes anew. A program
that steps such a gas on two machines needs the same version on both.

All else keeps its bits on the CPU path, the default advection among it. The
effect files, the API and the tolerances stay.

### Update

- **If your program brings Maul RHI itself,** install 0.49.1, compile against
  it again and hand the GPU part devices of it. Read its notes of
  [0.48.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.48.0),
  [0.49.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.49.0) and
  [0.49.1](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.49.1):
  on Metal pictures overlap again, transfer passes run where their copies are
  used, and times read from the GPU are right on AMD with Vulkan.
- **Containers your program cooked for 0.47.0** load as they are. A
  WebAssembly program should mind its stack, which 0.48.0's notes explain.
- **A pipeline cache that a program kept** is refused once and made anew.
- Building with `MAUL_VFX_KERNEL_BYTES` is for tools that only read the code
  ([#478](https://github.com/Rawframe-Project/maul-vfx/pull/478)); leave it
  empty.

## [0.25.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.25.0...v0.25.1) (2026-12-26)

**Rigid hulls that lie on a box take Direct3D 12 a sixth of the time:** 32,768
of them take an RTX 5080 4.4 ms a frame, where they took 28. Boxes, capsules
and hulls on a plane or a box gain another 15 to 20 % with Direct3D 12.

Nothing in the API, the effect files or the tolerances changes, and Maul RHI
stays at 0.47.0. A pipeline cache that your program kept is still taken, but
the simulation's kernels are compiled again on the first start.

### Faster

- **Hulls against a box or a sphere**
  ([#475](https://github.com/Rawframe-Project/maul-vfx/pull/475)). The search
  for how deep two shapes overlap handed a large table from function to
  function, and with Direct3D 12 each call copied it. With Vulkan hulls on a
  box take 6.6 ms, where 0.25.0 took 6.8.
- **Rigid bodies on a plane or a box**
  ([#477](https://github.com/Rawframe-Project/maul-vfx/pull/477)), for the
  same reason. The mean of 131,072 of them on an RTX 5080 with Direct3D 12,
  ms a frame, three rounds that agree within 4 %:

  | Bodies | 0.25.0 with #475 | 0.25.1 |
  |---|---|---|
  | boxes on a box | 5.4 | 4.3 |
  | capsules on a box | 4.0 | 3.4 |
  | hulls on a plane | 4.9 | 4.1 |

  With Vulkan capsules gain 8 %. Rigid births, and bodies that meet each
  other, take what they took.

### Results

The CPU path gives the same bits. On the GPU **NVIDIA's Vulkan driver** rounds
a few scenes otherwise than with 0.25.0, though their code did not change:
capsules, and boxes and hulls on height fields and distance grids. The
differences stay within the tolerances. From 0.24.0 to 0.25.0 the same had
happened, and those notes did not say so
([#475](https://github.com/Rawframe-Project/maul-vfx/pull/475)). Direct3D 12
and Metal gave the numbers of 0.25.0 in every scene compared.

### Known

- **Cloth is far slower with Vulkan than with Direct3D 12** on an RTX 5080, 29
  against 2.8 ms for 256 sheets. The cause is found: that driver runs a
  kernel's function calls as calls. The mend needs the next release of
  Maul RHI's shader tools
  ([#472](https://github.com/Rawframe-Project/maul-vfx/issues/472)).

## [0.25.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.24.0...v0.25.0) (2026-12-25)

**Many small crowds of rigid bodies run side by side on the graphics card,**
if your program steps its simulations in one call. Twenty emitters of 16 boxes
take an RTX 5080 8.8 ms a frame with Direct3D 12, where they took 61 ms, and
13 ms with Vulkan, where they took 119. Nearly all of that time was one
emitter waiting for the other. **Stepped one by one they still take 61 ms with
Direct3D 12,** as in 0.24.0, and 85 with Vulkan.

Rigid bodies that are born all the time and cloth in wind take about half the
time, and most of their kernels compile several times faster.

Results are the same bits as in 0.24.0 on the CPU path, and effect files stay
at version 10.

### Before you upgrade

**Take Maul RHI 0.47.0.** The GPU part builds with that release exactly,
where 0.24.0 took 0.45.1. If your program brings Maul RHI itself, install
0.47.0, compile against it again and hand the GPU part devices of it.

- **A pipeline cache that your program kept is refused once** and made anew,
  so the first start after the upgrade compiles all kernels again.
- **You cook shaders with Maul RHI's tools, or use subgroup operations over
  clusters.** Read its notes of
  [0.46.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.46.0)
  and [0.47.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.47.0):
  both refuse containers that earlier releases took.
- **On Vulkan** 0.46.0 also lists adapters and their capabilities more
  strictly. Its notes know of no driver that this concerns.

**Step all simulations of a frame in one call:** `mvfxGpu_AddSimPasses` and
`mvfxGpu_RecordSims`, with one list, in place of `mvfxGpuSim_AddPasses` and
`mvfxGpuSim_Record` for each. Nothing breaks if you do not, but small crowds
then gain nothing.

**Work out your command memory again** (`frameCommandBytes` of the device)
with `mvfxGpuSim_GetCommandBytes`. An emitter of rigid bodies that meet each
other now takes up to 12 KiB for its rigid pass at 4 substeps, 24 at 8 and 84
at 32. With their other passes, eleven such emitters at 4 substeps pass Maul
RHI's default of 1 MiB, seven at 32.

### Added

- **How far an effect's kernels are,** for a loading screen:
  `mvfxGpu_CountEffectPipelines` gives how many pipelines an effect needs and
  how many are built
  ([#471](https://github.com/Rawframe-Project/maul-vfx/pull/471)).

### Faster

- **Small crowds of rigid bodies** share their passes, up to 16 emitters a
  pass ([#469](https://github.com/Rawframe-Project/maul-vfx/pull/469)). A
  crowd shares if its `capacity` times `maxBodyContacts` is at most 4,096.
  Four substeps, RTX 5080, ms a frame, all stepped in one call:

  | Emitters | Boxes each | Driver | 0.24.0 | 0.25.0 |
  |---|---|---|---|---|
  | 20 | 16 | Direct3D 12 | 61.0 | 8.8 |
  | 20 | 16 | Vulkan | 118.7 | 12.8 |
  | 1 | 512 | Direct3D 12 | 29.0 | 29.2 |

- **Rigid births** are worked out once a step and not up to three times
  ([#467](https://github.com/Rawframe-Project/maul-vfx/pull/467)). 12,000
  boxes born a second: 1.9 to 0.9 ms with Direct3D 12, 2.7 to 1.4 with Vulkan.
  This takes 152 bytes more GPU memory for each particle of a rigid emitter's
  capacity, 232 where the emitter writes the events of contacts.
- **Cloth:** 256 sheets of 16 by 16 points in wind, 4.9 to 2.8 ms with
  Direct3D 12, 75 to 30 with Vulkan
  ([#468](https://github.com/Rawframe-Project/maul-vfx/pull/468)).
- **The first start on a card.** The slowest kernels compile faster
  ([#463](https://github.com/Rawframe-Project/maul-vfx/pull/463),
  [#466](https://github.com/Rawframe-Project/maul-vfx/pull/466)). An RTX 5080 without a pipeline cache, in seconds:

  | Kernel of | Driver | 0.24.0 | 0.25.0 |
  |---|---|---|---|
  | rigid bodies that meet each other | Vulkan | 43.3 | 30.1 or less |
  | ropes and cloth | Vulkan | 25.6 | 5.7 |
  | | Direct3D 12 | 20.7 | 3.6 |
  | rigid births, the killed | Direct3D 12 | 19.5 | 13.3 |
  | rigid births, the kept | Direct3D 12 | 21.9 | 1.1 |
  | rigid births, their events | Direct3D 12 | 18.7 | 1.6 |

  The first row was measured with #463 alone; #466 shortens it further. The
  three of births are two runs with unequal load on the PC, the later one
  with more.

### Changed

- **Maul RHI 0.47.0** ([#473](https://github.com/Rawframe-Project/maul-vfx/pull/473)).
  With Direct3D 12, indirect draws in a row go to the card in one call. That
  helps a program that draws many effects with nothing set between them.

### Known

- **Cloth is far slower with Vulkan than with Direct3D 12** on an RTX 5080:
  30 against 2.8 ms for the sheets above. It was so in 0.24.0 too
  ([#472](https://github.com/Rawframe-Project/maul-vfx/issues/472)).
- **Rigid hulls on a box take 8 % longer with Vulkan** than in 0.24.0: 6.7
  against 6.2 ms for 32,768 of them on an RTX 5080. With Direct3D 12 they
  take 6 % less, and on a sphere nothing is lost with either
  ([#474](https://github.com/Rawframe-Project/maul-vfx/issues/474)).

## [0.24.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.23.0...v0.24.0) (2026-12-25)

**Crowds of rigid bodies no longer hold the graphics card.** Hundreds of
small bodies on one large body of the same emitter could keep a GPU busy for
seconds, until Windows reset the graphics driver for every program. The work
now grows with their number and not with its square: 200 boxes on one large
box take an RTX 5080 26 ms a frame at the longest, where they took 228 ms.

**Results change on both paths, in one case:** rigid bodies that meet each
other, where one of them touches more than 32 others or where very many
overlap. There, bodies are in other places than in 0.23.0. Everywhere else the
results are the same bits. Effect files stay at version 10.

### Before you upgrade

**Take Maul RHI 0.45.1.** The GPU part builds with that release exactly,
where 0.23.0 took 0.44.0. If your program brings Maul RHI itself, install
0.45.1, compile against it again and hand the GPU part devices of it. Shaders
you have cooked already need not be cooked again.

- **A pipeline cache that your program kept is refused once** and made anew,
  so the first start after the upgrade compiles all kernels again.
- **You have a driver of Maul RHI built outside its tree.** Change it for
  version 31 of the driver interface, as the notes of
  [0.45.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.45.0)
  and [0.45.1](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.45.1)
  say.

### Fixed

- **Many rigid bodies on one of their own emitter.** They are solved in at
  most 32 groups, whatever the scene; the pairs left over are solved together,
  each with a share of its bodies' masses
  ([#459](https://github.com/Rawframe-Project/maul-vfx/pull/459)).
  The longest frame of boxes at four substeps, before and after:

  | Boxes | RTX 5080, Direct3D 12 | Integrated Radeon, Vulkan | Apple M5 Pro |
  |---|---|---|---|
  | 50 on one large box | 31, 21 ms | 80, 49 ms | 63, 42 ms |
  | 100 on one large box | 78, 25 ms | 207, 56 ms | 145, 46 ms |
  | 200 on one large box | 228, 26 ms | not run, 62 ms | not run, 49 ms |
  | 400 on one large box | not run, 37 ms | not run, 88 ms | not run, 61 ms |
  | 100 born at one place | 77, 56 ms | 194, 132 ms | 189, 95 ms |
  | 400 born at one place | 273, 190 ms | not run | not run |

  A heavy body that lies on more than 32 light ones sinks up to 0.4 mm deeper
  into them than before. Bodies that meet each other take more GPU memory: 88
  bytes for each of a body's `maxBodyContacts` and 20 for each body, about
  0.3 MB for 400 boxes with 8 contacts.

**Not solved yet:** hundreds of rigid bodies born at one place are still
slow, as the last two rows show. A thousand on an integrated GPU, or some
thousands on a large one, may still come near the reset. Give them room, or
run such an effect on the CPU
([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)).

### Changed

- **Maul RHI 0.45.1.** Kernels load faster, since the check of each takes the
  processor's own instructions for it, and a program on Direct3D 12 can show
  its first picture sooner by asking for one graphics card (`maxAdapters`)
  ([#460](https://github.com/Rawframe-Project/maul-vfx/pull/460)).
  All tests of the GPU part passed with it on Vulkan and Direct3D 12 in
  software, and with Metal on an Apple M5 Pro.

## [0.23.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.22.1...v0.23.0) (2026-12-25)

**Smoke that shades itself now runs on a GPU.** Lit smoke, steam and clouds
use covers, the maps by which a body of particles shades itself and the
ground. The GPU part refused every effect that has one. It now works them out
on the card, with nothing read back, and writes the shadow on the ground into
your own buffers.

No result of the CPU path changes, and an effect without covers gives the
same on a GPU as before. Effect files stay at version 10.

**Not solved yet:** hundreds of small rigid bodies on one large body of the
same emitter may still reset the graphics driver on a GPU
([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)). What to do
until then is in the notes of
[0.22.0](https://github.com/Rawframe-Project/maul-vfx/releases/tag/v0.22.0).

### Before you upgrade

**Take Maul RHI 0.44.0.** The GPU part builds with that release exactly,
where 0.22.1 took 0.42.0. If your program brings Maul RHI itself, install
0.44.0, compile against it again and hand the GPU part devices of it. Read
Maul RHI's notes of 0.43.0 to
[0.44.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.44.0)
first if you do one of these:

- **A native pass of yours on Vulkan samples a depth texture.** It finds the
  texture in `VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL`, where it was
  `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL`. Name that layout to the library
  you call and leave the texture in it.
- **You cook shaders of your own.** The cook now refuses a texture whose
  sample type is not `float` read through a filtering sampler, and a texture
  and its sampler in one slot. Shaders you have cooked already need not be
  cooked again.
- **You have a driver of Maul RHI built outside its tree.** Build it again.

**Reserve the card's memory while you load** if you use Direct3D 12. Buffers
and sampled textures now share blocks of up to 64 MiB there, so making one is
quick, but a program still pauses, for longer than before, when a new block is
needed. Call `mrhiDevice_ReserveMemory` while you load and it does not.

### Added

- **Covers on the GPU.** Create the simulation as before: an effect with
  covers is no longer refused, and the record field `mvfx_recordCover` works
  in every output. The covers of the simulations you step in one call share
  their work
  ([#455](https://github.com/Rawframe-Project/maul-vfx/pull/455),
  closes [#447](https://github.com/Rawframe-Project/maul-vfx/issues/447)).
  What one cover adds to a frame, for effects of 2,000 particles:

  | Map | RTX 5080, Vulkan | RTX 5080, Direct3D 12 | Integrated Radeon | Apple M5 Pro |
  |---|---|---|---|---|
  | 64 x 64 x 32, the default, one effect | 87 us | 85 us | 432 us | 44 us |
  | the same, 16 effects at once, each | 21 us | 13 us | 318 us | 16 us |
  | 32 x 32 x 16, 16 effects at once, each | 15 us | 11 us | 90 us | 10 us |
  | 128 x 128 x 64, one effect | 115 us | 109 us | 1,138 us | 89 us |

  A cover takes 512 KiB of GPU memory at its default size, and 20 bytes for
  each particle that its emitters have room for.
  Very many particles as wide as their whole body are the one costly case:
  20,000 of them at one place took the Radeon 111 ms a frame. The guide says
  what to do then
  ([gpu](https://github.com/Rawframe-Project/maul-vfx/blob/main/docs/user/gpu.md#shade-on-the-gpu)).
- **The shadow on the ground in your own buffers.** `mvfxGpuSim_AddCoverMap`
  writes a cover's map at an offset you name, and where the map lies as an
  entry of 64 bytes in a second buffer. A shader can so read the maps of many
  effects through two bindings
  ([#455](https://github.com/Rawframe-Project/maul-vfx/pull/455)).
- `mvfxGpuSim_GetCoverPasses` gives the passes that covers add to a frame, to
  size your device's `framePasses` by, and `mvfxInstance_GetCoverPlan` gives
  a renderer of your own what a cover needs
  ([#455](https://github.com/Rawframe-Project/maul-vfx/pull/455)).

### Changed

- **Maul RHI 0.44.0,** which mends passes on Vulkan that did not wait for one
  that only reads depth, and lets a program have the memory for its buffers
  made while it loads
  ([#450](https://github.com/Rawframe-Project/maul-vfx/pull/450),
  [#456](https://github.com/Rawframe-Project/maul-vfx/pull/456)).

**Measured since 0.22.1:** the faster step of effects with several emitters
that came with that release, on an RTX 5080. A frame of 48 effects with three
plain emitters each and births every step took about 7 ms in place of 11.4 ms
on Vulkan, and 5.9 ms in place of 10.4 ms on Direct3D 12, with other programs
on the card
([#449](https://github.com/Rawframe-Project/maul-vfx/pull/449)).

## [0.22.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.22.0...v0.22.1) (2026-12-24)

**Results change on the CPU path in one case:** rigid particles that meet
each other, where they have more contacts than `maxBodyContacts` a body
leaves room for. There, bodies are in other places than in 0.22.0 from the
first step that drops contacts. An effect whose
`mvfxEmitterStats.rigidContactsDropped` stays 0 is not concerned, and
everything else gives the same bits as before. No golden hash of the library
shows this change, since none of its scenes drops contacts between bodies.
If you compare results between machines, move them all to 0.22.1 together.

So the CPU and the GPU now move such bodies alike. The release also makes GPU
effects of several emitters cheaper.

The GPU part's results, the API and effect files (version 10) are as they
were. The GPU part still builds with Maul RHI 0.42.0.

**Not solved yet:** hundreds of small rigid bodies on one large body of the
same emitter may still reset the graphics driver on a GPU
([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)). What to do
until then is in the notes of
[0.22.0](https://github.com/Rawframe-Project/maul-vfx/releases/tag/v0.22.0).

### Changed

- **GPU effects of several emitters step faster.** Emitters of one simulation
  waited for each other, though nothing they do hangs on it. A frame of 48
  effects with three plain emitters each, 256 particles an emitter, took
  2.4 ms in place of 8.0 ms with births each step on an Apple M5 Pro, and
  1.6 ms in place of 3.5 ms without. Not measured on Direct3D 12 or Vulkan.
  A simulation takes 256 bytes more of GPU memory for each emitter, and 252
  more once
  ([#449](https://github.com/Rawframe-Project/maul-vfx/pull/449),
  closes [#445](https://github.com/Rawframe-Project/maul-vfx/issues/445)).

### Fixed

- **Rigid bodies whose contacts pass the pool move alike on the CPU and the
  GPU.** The CPU path forgot that a body had been touched when the pool had no
  room for its contacts, and moved it as one that touches nothing. Every release
  with rigid bodies that meet each other had this. In the library's own test
  of 100 spheres born at one place, 96 parted from the GPU's in 0.22.0 and 2
  do now
  ([#446](https://github.com/Rawframe-Project/maul-vfx/pull/446)).

## [0.22.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.21.0...v0.22.0) (2026-12-24)

**Take this release if your GPU effects have rigid bodies that meet each
other.** Where many of them overlapped, a hundred born at one place for
example, one frame could hold the graphics card for seconds, and Windows
then reset the graphics driver, with every program on that card. Every
earlier release that runs such bodies on a GPU has this fault.

**One case is not solved yet: hundreds of small bodies on one large body of
the same emitter.** It may still reset the driver
([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)). The next
minor release is planned to solve it. Measured on an integrated Radeon,
with boxes at four substeps:

| Boxes on one large box | Longest frame |
|---|---|
| 25 | 37 ms |
| 50 | 81 ms |
| 100 | 209 ms |
| 700 | not run: 2 s and more in one piece, counted from the code |

Until then, do one of these for such an effect:

- keep the sizes in the emitter alike,
- give the large piece as a collider, which is not concerned however many
  bodies lie on it, or
- run the effect on the CPU.

**Also known:** where rigid bodies have more contacts with each other than
`maxBodyContacts` a body leaves room for, the CPU and the GPU move them
differently. The next patch release mends the CPU path there.

This release also makes many small effects at once much cheaper on a GPU,
and lets an emitter be shaded by smoke without taking part in it, as leaves
or sparks are.

**Results change in one place:** an emitter in a cover with an `opacity` of
0, and the emitters beside it, get other covers, since the map now fits the
body alone. Rigid bodies on the GPU move as they did in 0.21.0. How many of
them may part from the CPU path in the library's own tests was measured
anew, since older changes had moved it: eight of those bounds rise, boxes on
a floor from 64 to 99, and two fall.

### Before you upgrade

**Take Maul RHI 0.42.0.** The GPU part builds with that release exactly,
where 0.21.0 took 0.41.1. If your program brings Maul RHI itself, install
0.42.0 and hand the GPU part devices of it. Read the notes of
[0.42.0](https://github.com/Rawframe-Project/maul-rhi/releases/tag/v0.42.0)
first if you record dispatches of your own: one that binds a buffer both to
be written and to be only read is now refused.

**Check your device's `frameCommandBytes` if many emitters have rigid
bodies that meet each other.** Such an emitter now takes up to 68 KiB of
commands a step at 32 substeps, more past 4,096 bodies, where it took 4 KiB.
Sixteen of them pass Maul RHI's default of 1 MiB, and `mvfxGpuSim_Record`
then fails each frame. The new `mvfxGpuSim_GetCommandBytes` gives the number
for your effects.

Calls you make today go on working, and effect files stay at version 10.

### Added

- **Many effects in one call.** `mvfxGpu_AddSimPasses` and
  `mvfxGpu_RecordSims` take all the simulations you step together, and
  their plain emitters share passes. On an RTX 5080 a frame of 48 effects
  of 256 particles that give births took 1.6 ms on Direct3D 12 and 2.5 ms on
  Vulkan, where it took 5.8 and 7.3 ms. The calls for one simulation stay
  ([#424](https://github.com/Rawframe-Project/maul-vfx/pull/424)).
- **Leaves in smoke.** An emitter with a cover `opacity` of 0 is shaded
  by the others wherever its particles are, and no longer stretches the
  map to them, so the smoke's own shade stays fine
  ([#437](https://github.com/Rawframe-Project/maul-vfx/pull/437),
  [#439](https://github.com/Rawframe-Project/maul-vfx/pull/439)).
- **The commands of a step.** `mvfxGpuSim_GetCommandBytes` gives the bytes
  its commands take at most, to size a device's frame by
  ([#443](https://github.com/Rawframe-Project/maul-vfx/pull/443)).

### Fixed

- **Rigid bodies that overlap hold the graphics card far more briefly.**
  Pairs are put in order with less work: the scene that reset a driver took
  0.35 s a frame in place of 3.85 s on a software renderer. Each substep is
  now a piece of work of its own, and for many bodies its parts are too.
  On an RTX 5080 the longest frame of the library's own scenes of such
  bodies, up to 119 at once and 5,000 in one of them, was 63 ms, and 133 ms
  with 50 spheres born at one place; 100 at one place were not run there
  ([#442](https://github.com/Rawframe-Project/maul-vfx/pull/442),
  [#443](https://github.com/Rawframe-Project/maul-vfx/pull/443)).

## [0.21.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.20.0...v0.21.0) (2026-12-24)

This release mends the direction of a turbulence that scrolls: its
pattern now moves along `mvfxNoise.scroll`, as the header always said,
where it moved the other way. If you set a scroll by eye, turn its sign,
as below.

**Results change** for every effect whose turbulence scrolls, on the CPU
path and the GPU part, for particles and gases. An effect without such a
turbulence gives the bits it gave. The GPU part's tolerances, its kernels
and Maul RHI's version, 0.41.1, stay as they were.

### Before you upgrade

**Look at each turbulence with a scroll.** A pattern set by eye now goes
the opposite way. To keep the look you had, turn the sign of each
component of `noise.scroll`, in code and in effect files. If you had
already turned the wind's velocity round to make eddies go with it, take
that back.

The effect file's format stays at version 10, so files need not be
written again unless you change their scroll. For a file you have only in
its binary form, make its JSON form with
`python3 tools/effect_json.py to-json effect.mvfx effect.json`, turn the
three numbers of `scroll` under the force's `noise`, and write it with
`python3 tools/effect_json.py --write folder`.

### Fixed

- **Eddies that drift with the wind.** Give a turbulence's `noise.scroll`
  the wind's velocity, and its eddies go with the air, as a plume's do.
  The scroll of a ribbon's texture is another field and did not change
  ([#434](https://github.com/Rawframe-Project/maul-vfx/pull/434)).

## [0.20.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.19.0...v0.20.0) (2026-12-23)

This release shortens the wait at an effect's first start on a GPU, and
lets it happen on a thread of your own, so that a game's window need not
stand still. It mends the GPU part on Metal, where a step could lose
births at random. An emitter can now pulse with the way it goes. Hosts of
the GPU part have to change a few calls, and effect files are written
again, both as below.

The CPU path's results do not change for any effect you have, nor do the
GPU part's tolerances. The GPU part's own results move within them on
every device.

### Before you upgrade

**Ask for the pipelines of your effects.** `mvfxCreateGpu` no longer
builds any. For each effect call `mvfxGpu_RequestEffect`, go on calling
`mvfxGpu_Notify` with the device's events, and wait while
`mvfxGpu_GetEffectReadiness` says `mvfx_gpuBuilding`. Only then call
`mvfxCreateGpuSim`, which returns `mvfx_errorState` before. To have every
pipeline built at creation as before, set `mvfxGpuDef.allKernels`; that
is a long wait. `mvfxGpu_IsReady` is gone: compare
`mvfxGpu_GetReadiness` with `mvfx_gpuReady`, which it also says while you
have asked for nothing.

**Take Maul RHI 0.41.1.** The GPU part builds with that release exactly,
where 0.19.0 took 0.38.1. If your program brings Maul RHI itself, install
0.41.1 and hand the GPU part devices of it. Read
[Maul RHI's notes](https://github.com/Rawframe-Project/maul-rhi/releases)
from 0.38.2 to 0.41.1 first: `mrhiImportSharedTexture` answers a
malformed description with `mrhi_errorFormat` now, and shaders you cook
yourself for Metal or Direct3D 12 may have to be cooked again. A wrong
one is not refused, it computes wrongly. On Metal, source that the system
refuses now shows as an effect that failed, and no longer as an error of
`mvfxCreateGpu`.

**Write your effect files again.** The format's version rises from 9 to
10, and a file of an older version is refused with `mvfx_errorVersion`.
Effects made in code are written again from their defs. For a file you
have only in its binary or JSON form:

1. If it has no JSON form, make one with 0.19.0's tool:
   `python3 tools/effect_json.py to-json effect.mvfx effect.json`.
2. In the JSON form, set `format` to 12. Nothing else changes.
3. Put the JSON files in one folder and write them with this release's
   tool: `python3 tools/effect_json.py --write folder`.

From 0.18.0 or older, follow the notes of each release between first, and
set `format` to 12 at the end.

### Added

- **Pipelines for the effects you use.** A plain sprite emitter needs 13
  pipelines, where every program waited for all 121 before. One that
  fails to build fails only the effects that need it, says why, and is
  built again when you ask again
  ([#418](https://github.com/Rawframe-Project/maul-vfx/pull/418)).
- **Pipelines built on your own threads.** With `mvfxGpuDef.hostBuilds`
  set, a request compiles nothing. `mvfxGpu_TakeBuild` hands out the
  pipelines one by one, and you have each built with
  `mrhiComputePipeline_Build` on a thread of yours while your frame loop
  goes on. A build cannot be stopped. The library still starts no thread.
  The longest frame meanwhile was 0.3 ms on an Apple M5 Pro, but 292 and
  623 ms on an RTX 5080 in a busy PC; whether the builds or the other
  programs held those up is not known yet
  ([#422](https://github.com/Rawframe-Project/maul-vfx/pull/422)).
- **Births that pulse with the way.** `distanceCurve` shapes
  `ratePerDistance` over a stretch of `distancePeriod` units, for a steam
  engine's exhaust, dust from hooves or a dashed trail. On a straight way
  steps of any length give the same births.
  `mvfxInstance_SetTravel` sets how far the instance has gone, to keep
  the beat with a wheel of yours
  ([#427](https://github.com/Rawframe-Project/maul-vfx/pull/427)).

### Changed

- **A shorter first start.** The kernels every emitter runs no longer
  hold what only rigid bodies, colliders or liquids need. With code the
  driver had never seen, plain sprites were ready after 2.6 s on an Apple
  M5 Pro. On an RTX 5080 (Vulkan) it was 40 and 73 s on a PC busy with
  other programs, and 22 s with four threads building; of 0.19.0's 121
  pipelines, 33 alone took 445 s of processor time there. That is still
  long: ask for a level's effects while it loads, and keep the pipeline
  cache between runs, as the guide says. An emitter of rigid bodies waits
  about as long as before
  ([#420](https://github.com/Rawframe-Project/maul-vfx/pull/420)).
- **Effects with nothing to do cost next to nothing.** An emitter in
  which nothing lives adds no passes to the frame, and a step without
  births leaves out the passes only births need. Twelve empty sprite
  effects took 0.025 ms a frame on an Apple M5 Pro, where they took 0.70
  ms; twelve half full without births 0.63 ms instead of 0.85 ms
  ([#423](https://github.com/Rawframe-Project/maul-vfx/pull/423)).

### Fixed

- **Metal: births lost at random.** A step could lose births that come
  from another emitter's events, without a word in the statistics, and
  did so far more often while another program used the GPU. 0.19.0 has
  this fault too
  ([#430](https://github.com/Rawframe-Project/maul-vfx/pull/430)).
- **The GPU part agrees with the CPU path on Metal.** Boxes in contact,
  units, gases and water were further apart there than the tolerances
  allow. On NVIDIA's Vulkan driver a unit's frame lost components, and
  the gas's lift was rounded otherwise
  ([#414](https://github.com/Rawframe-Project/maul-vfx/pull/414)).
- **A step the device never took.** When a frame was dropped or given no
  step, a clear in it was lost and the particles stayed, and particles in
  the world's space could stand some 1,024 units off for the rest of
  their lives
  ([#423](https://github.com/Rawframe-Project/maul-vfx/pull/423)). A
  frame drawn without a step could show them off by as much
  ([#432](https://github.com/Rawframe-Project/maul-vfx/pull/432)). If you
  read the particles from their buffers yourself, keep the anchor of the
  last recorded step's plan: they are offsets from that one.

### Known

On an RTX 5080 (Vulkan) five of the GPU part's test suites still part
from the CPU path by more than the tolerances in some scenes, nearly all
of them at extremes: bodies some nanometres across, hulls at their
largest reach, sheets at the largest spacing, water past what 32-bit
numbers hold. The driver's division and square root are up to a unit in
the last place off, as Vulkan allows. 0.19.0 failed there in more scenes;
one that passed with it, a confined fire carried by MacCormack's, is now
0.0027 off
([#429](https://github.com/Rawframe-Project/maul-vfx/issues/429)).

## [0.19.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.18.0...v0.19.0) (2026-12-22)

This release shades an emitter's particles from several lights at once,
such as the sun and the open sky. A layout that reads the cover field may
need more components, and effect files are written again, both as below.
No effect's results change, nor do the GPU part's tolerances.

### Before you upgrade

**Name covers by a mask.** `mvfxCoverCoupling` has `covers`, a bit for
each of the effect's covers, in place of `enable` and `cover`. Write
`covers = 1u << c` for the cover `c` it named; 0 is none.

**Give the cover field the components it needs.** An emitter's depth is
now in the component of its cover: one that named cover `c` above 0 is
read from component `c`. Give the layout's `mvfx_recordCover` at least
`c + 1` components, or it reads 0 and the shade is gone without an error.
An emitter that named cover 0 reads as before.

**Write your effect files again.** The format's version rises from 8 to
9, and a file of an older version is refused with `mvfx_errorVersion`.
Effects made in code are written again from their defs. For a file you
have only in its binary or JSON form:

1. If it has no JSON form, make one with 0.18.0's tool:
   `python3 tools/effect_json.py to-json effect.mvfx effect.json`.
2. In the JSON form, set `format` to 11. In an emitter's `cover`, replace
   `enable` and `cover` with `covers`: 1 for cover 0, 2 for cover 1, 4
   for cover 2, 8 for cover 3. Leave it out where `enable` was off.
3. Put the JSON files in one folder and write them with this release's
   tool: `python3 tools/effect_json.py --write folder`.

From 0.17.0, make the JSON form with 0.17.0's tool and set `format` to
11; it has no covers to change. From 0.16.1, make it with 0.16.1's tool,
make the changes that step 2 of 0.17.0's notes lists, and set `format` to
11 instead of 9. From an older release, follow the notes of each release
between first.

### Added

- **Particles shaded from several lights.** An emitter's particles can be
  in up to four of the effect's covers, and `mvfx_recordCover` has 1 to 4
  components, component `c` for cover `c`. For a plume outdoors, make one
  cover toward the sun and one straight up for the sky, which may be
  coarse (32 cells in 16 slices). `cover.opacity` stays one number, the
  same in every cover
  ([#411](https://github.com/Rawframe-Project/maul-vfx/pull/411)).

An emitter in one cover costs what it did. A second cover of 32 by 32
cells in 16 slices adds about 0.16 ms to a step of 1,900 large particles
on one core of a desktop CPU, and holds 64 KiB. Each cover also holds 36
bytes for each particle its emitters can hold. The GPU part still refuses
an effect with a cover.

## [0.18.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.17.0...v0.18.0) (2026-12-22)

This release shades a body of particles by itself and gives the shadow it
leaves on the ground. Effect files are written again, as below. No
effect's results change, nor do the GPU part's tolerances. The golden
hashes move only because their scene now has a cover.

### Before you upgrade

**Write your effect files again.** The format's version rises from 7 to
8, and a file of an older version is refused with `mvfx_errorVersion`.
Effects made in code are written again from their defs. For a file you
have only in its binary or JSON form:

1. If it has no JSON form, make one with 0.17.0's tool:
   `python3 tools/effect_json.py to-json effect.mvfx effect.json`.
2. In the JSON form, set `format` to 10. Nothing else changes.
3. Put the JSON files in one folder and write them with this release's
   tool: `python3 tools/effect_json.py --write folder`.

From 0.16.1, make the JSON form with 0.16.1's tool, make the changes that
step 2 of 0.17.0's notes lists, and set `format` to 10 instead of 9. From
an older release, follow the notes of each release between first.

### Added

- **A thick plume darkens on the side away from the light.** An effect
  lists maps facing a light (`mvfxEffectDef.covers`, `cover.h`), and an
  emitter names one (`mvfxEmitterDef.cover`, off unless enabled). The
  record field `mvfx_recordCover` then gives each particle the optical
  depth between it and the light, and `exp(-cover)` of the light reaches
  it. Emitters that name one map shade each other. The light's direction
  is fixed or read from an instance parameter. A particle hides
  `cover.opacity` times its alpha
  ([#408](https://github.com/Rawframe-Project/maul-vfx/pull/408)).
- **The body's shadow on the ground.** `mvfxInstance_ReadCover` writes
  what the whole body hides into a buffer for a two-channel texture, and
  `mvfxInstance_GetCoverInfo` says where the map lies in the world. The
  map keeps still while the body moves slowly, so the shadow does not
  swim ([#408](https://github.com/Rawframe-Project/maul-vfx/pull/408)).
  The first value of a cell is the depth, and `exp(-depth)` of the light
  reaches the ground behind the body; the second is that depth times the
  body's mean distance along the light, as a share of `away`. A cover's
  `direction` points toward the light. The guide has the steps:
  [Shade within a body and under it](https://github.com/Rawframe-Project/maul-vfx/blob/v0.18.0/docs/user/output.md#shade-within-a-body-and-under-it).

Covers run on the CPU path. The GPU part refuses an effect with one
(`MVFX_FEATURE_COVER`), and units, rigid bodies, ribbons and beams cannot
name one yet. An effect without a cover pays nothing. With the default
map, a step of 1,900 large particles takes 0.24 to 0.32 ms on one core of
a desktop CPU, where it takes 0.01 ms without a cover. Each cover of an
instance holds 512 KiB by default, and 36 bytes for each particle its
emitters can hold.

## [0.17.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.16.1...v0.17.0) (2026-12-22)

This release lets a host drive an effect's births while it plays, runs
the GPU part on Metal, and settles names before 1.0.0. Code that sets a
velocity's speed changes, and effect files are written again: both are
below. The CPU path's results, the golden hashes and the GPU part's
tolerances are unchanged.

### Before you upgrade

**Set a velocity's speed as a value source.** `mvfxVelocity.speed` was a
range and is a `mvfxScalarSource`:

- Write `mvfxMakeRangeSource(a, b)` for a range `{a, b}`, or
  `{.kind = mvfx_sourceRange, .range = {a, b}}` in a static initializer.
- Look for each braced `{a, b}` left as it was: it may still compile,
  and means something else.
- A def built by hand rather than by `mvfxDefaultEmitterDef` also sets
  the new `rateParameter` to -1.

**Write your effect files again.** The format's version rises from 5 to
7, and a file of an older version is refused with `mvfx_errorVersion`.
Effects made in code are written again from their defs. For a file you
have only in its binary or JSON form:

1. If it has no JSON form, make one with 0.16.1's tool:
   `python3 tools/effect_json.py to-json effect.mvfx effect.json`.
2. In the JSON form, set `format` to 9, then change these where they
   stand:
   - each emitter's `velocity.speed`, from `{"min": a, "max": b}` to
     `{"kind": "mvfx_sourceRange", "range": {"min": a, "max": b}}`;
   - `selfContacts` to `maxSelfContacts`, `bodyContacts` to
     `maxBodyContacts`;
   - `boxSize` to `halfExtents`, with half its values. Left whole they
     give a box twice as large, with no error;
   - the values `mvfx_gasLocal`, `mvfx_gasWorld`, `mvfx_gasSphere` and
     `mvfx_gasBox` to `mvfx_volumeLocal`, `mvfx_volumeWorld`,
     `mvfx_volumeSphere` and `mvfx_volumeBox`.
3. Put the JSON files in one folder and write them with this release's
   tool: `python3 tools/effect_json.py --write folder`.

### Added

- **A parameter can drive an emitter's rate.**
  `mvfxEmitterDef.rateParameter` names the instance parameter whose x
  multiplies `rate` and `ratePerDistance`, so an exhaust can follow its
  engine without a new effect. A step holds the value it starts with, a
  value below 0 counts as 0, and what the emitter owed when the value
  changed stays owed, so no birth is lost or repeated. While the
  parameter may raise the rate from 0 the emitter counts as spawning, so
  the instance does not end. The default, -1, reads none
  ([#406](https://github.com/Rawframe-Project/maul-vfx/pull/406)).
- **The host can ask an emitter for a burst.** `mvfxInstance_Spawn`
  takes a request with `positions` NULL: the particles then draw their
  places, velocities and values from the emitter's own shape and
  sources, as a burst of that count would
  ([#406](https://github.com/Rawframe-Project/maul-vfx/pull/406)).

### Changed

- **Breaking: a birth's speed comes from a value source.**
  `mvfxVelocity.speed` is a `mvfxScalarSource`: a range, a curve over
  the emitter's age or a parameter, as every other initial value has. A
  speed below 0, refused before, sets off the other way.
  `mvfxVelocityView.speedMin` and `speedMax` are `speed.min[0]` and
  `speed.max[0]`
  ([#406](https://github.com/Rawframe-Project/maul-vfx/pull/406)).
- **Breaking: contact caps and a force's box are named as their kin.**
  `mvfxUnitDef.selfContacts` is `maxSelfContacts`,
  `mvfxRigidDef.bodyContacts` is `maxBodyContacts`, and
  `mvfxForce.boxSize` is `halfExtents`, which takes half the size along
  each axis: halve the old size
  ([#401](https://github.com/Rawframe-Project/maul-vfx/pull/401)).
- **Breaking: record fields, tube shapes and volumes have names of their
  own.** `mvfxField` is `mvfxRecordField`, `mvfxTubeDef` is
  `mvfxTubeShape`, `mvfxGasSpace` is `mvfxVolumeSpace`
  (`mvfx_volumeLocal`, `mvfx_volumeWorld`), `mvfxGasShape` is
  `mvfxVolumeShape` (`mvfx_volumeSphere`, `mvfx_volumeBox`), and
  `mvfxContext_GetParticles` is `mvfxContext_GetHeldParticles`. The
  other `mvfx_gas*` values keep their names
  ([#402](https://github.com/Rawframe-Project/maul-vfx/pull/402)).
- **Breaking: the GPU part builds with Maul RHI 0.38.1.** A host hands it
  devices of that release. Before 1.0 Maul RHI's package accepts only
  its exact version, so an installed 0.15.0 is passed over and the build
  fetches 0.38.1, whose archive it checks by its SHA-256
  ([#390](https://github.com/Rawframe-Project/maul-vfx/pull/390),
  [#392](https://github.com/Rawframe-Project/maul-vfx/pull/392)).

### Fixed

- **The GPU part runs on Metal.** `mvfxCreateGpu` refused every Metal
  device, since Metal could not compile some of the kernels. Its results
  there are not yet all within the stated tolerances: 19 of the 24 GPU
  suites pass on an Apple M5 Pro, and
  [#393](https://github.com/Rawframe-Project/maul-vfx/issues/393) lists
  the other five
  ([#394](https://github.com/Rawframe-Project/maul-vfx/pull/394)).

## [0.16.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.16.0...v0.16.1) (2026-12-05)

This release makes the GPU part's step of many particles cheaper. The
simulation's results, the golden hashes, the effect file format and the
GPU part's tolerances are unchanged.

### Changed

- **The GPU part steps many particles faster.** A step now spawns an
  emitter's births in a pass of their own before the pass that moves the
  surviving particles into place, which no longer carries the births'
  long code and so runs many more workgroups at once. In the GPU
  differential on an NVIDIA GeForce RTX 5080 under Direct3D 12, a million
  sprites' simulation takes 0.850 ms, down from 1.678 ms, and their
  simulation and quads 1.637 ms, down from 2.322 ms. An emitter's step
  records one pass more, so `mvfxGpuSim_GetEmitterPasses` counts one more
  for each emitter
  ([#369](https://github.com/Rawframe-Project/maul-vfx/pull/369)).

## [0.16.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.15.0...v0.16.0) (2026-12-04)

This release lets a host stop an instance at a moment of its clock,
exactly, within whatever step reaches it, and read that clock. The
simulation's results, the golden hashes, the effect file format and the
GPU part's tolerances are unchanged.

### Added

- **An instance can stop at a moment of its clock.**
  `mvfxInstance_StopAt` stops every emitter of an instance from spawning
  past a moment, in ticks of its clock, within whatever step reaches it:
  nothing is born after the moment, so steps of any lengths give the same
  particles, and an effect that lasts while something exists ends at the
  same tick on every machine whatever its frame lengths. With
  `mvfx_stopAndClear` its particles, gases and water surfaces go at the
  end of the step that reaches the moment. A moment its last step has
  passed stops it at once, as `mvfxInstance_Stop` does; one among the
  ticks an off-screen throttle holds is placed exactly too. A later stop
  never lifts an earlier one, and `mvfxInstance_Restart` lifts a stop
  and its clear.
  `mvfxInstance_GetClock` reads the instance's clock: the ticks it has
  been given since it was made or restarted, those a throttle holds
  included. Both work on the CPU path and the GPU part
  ([#376](https://github.com/Rawframe-Project/maul-vfx/pull/376)).

## [0.15.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.14.2...v0.15.0) (2026-12-04)

This release lets effects follow one wind the host drives and adds a
turned box among a force's falloffs. The effect file format's version
rises to 5 (the JSON form's to 6) for the box's two new fields: a file
of version 4 is refused with `mvfx_errorVersion`, and is written again
from its JSON form (`tools/effect_json.py`). A planned emitter uploads
256 bytes more a frame. The simulation's results, the golden hashes and
the GPU part's tolerances are unchanged.

### Added

- **Effects can follow the host's wind.** `mvfxContext_SetWind` sets one
  wind on the context, in the world's space, and `mvfxContext_GetWind`
  reads it back. A force of the new kind `mvfx_forceHostWind` pulls
  toward that wind as a wind force pulls toward its own velocity, with
  its own strength and falloff. Particles, ribbons, ropes and cloth
  (whose points are particles) and gases follow it, on the CPU path and
  the GPU part. Each step reads the wind at its start, so a game that
  sets its wind once a step, gusts included, moves every effect with it,
  and the same winds before the same steps give the same bits
  ([#371](https://github.com/Rawframe-Project/maul-vfx/pull/371)).
- **A force can fall off within a turned box.** `mvfx_falloffBox` weighs
  a force by the largest share, over the box's axes, of a particle's
  distance from its center along the axis over the half extent there,
  through the falloff's exponent: full at the center, none on the faces
  and past them. Its `halfExtents` and `rotation` are new `mvfxFalloff`
  fields, in the force's space, so a box of a force in the instance's
  space turns and grows with it, and one in the world's space stays put.
  It suits regions such as a water volume's current or a doorway's
  draught
  ([#374](https://github.com/Rawframe-Project/maul-vfx/pull/374)).

### Changed

- **Stepping sprites costs less.** A step no longer walks the particles
  ahead of the first one it killed, and finds an emitter's bounds and
  its largest size eight values at a time. The sprite update of the
  Effekseer differential takes 111.8 instructions a particle, down from
  133.6, with the same bits
  ([#370](https://github.com/Rawframe-Project/maul-vfx/pull/370)).

### Fixed

- **The host's particles queued into an emitter a quality level leaves
  out are dropped and counted.** When every emitter of an instance that
  was not stopped was left out, the instance counted as finished at
  once, so its host queue was never taken: the particles were neither
  dropped nor counted, and once the queue was full `mvfxInstance_Spawn`
  refused more with `mvfx_errorCapacity`. An instance is now unfinished
  while a host queue holds particles, and its next step drops and counts
  them in `mvfxEmitterStats.birthsDropped`
  ([#350](https://github.com/Rawframe-Project/maul-vfx/pull/350)).

## [0.14.2](https://github.com/Rawframe-Project/maul-vfx/compare/v0.14.1...v0.14.2) (2026-11-28)

This release makes rigid hulls meet large colliders as they meet small
ones on both paths: box colliders the particles' space turns, large
spheres, and on the GPU part box colliders a few times the body's size.
Results change on the CPU path for hulls against turned boxes and against
spheres, and the golden hashes change with the turned boxes. The effect
file format and the GPU part's tolerances are unchanged.

### Fixed

- **The GPU part no longer flings a hull resting on a box.** A hull at
  rest over the middle of a box collider a few times its size, such as
  a table 16 across under a body 0.3 across, could be thrown sideways
  at speeds past 100 on the GPU part while the CPU path kept it still.
  The GPU part's convex search lost the nearest point of a thin
  triangle of the box's corners and the hull's in binary32; it now
  finds it from the triangle's plane
  ([#346](https://github.com/Rawframe-Project/maul-vfx/pull/346)).
- **A rigid hull meets a turned box collider as it meets an unturned
  one.** A box the particles' space turns was searched whole, so its
  size set the search's tolerances: hulls resting on a turned box of
  half size 1e6 settled 1.3e-2 away from those on one of half size 10.
  Both paths now clip a turned box to the hull's neighbourhood in the
  box's own frame, as they clip an unturned one, and hulls on a turned
  box of half size 1e6 settle bit for bit as on one of 10
  ([#347](https://github.com/Rawframe-Project/maul-vfx/pull/347)).
- **A rigid hull rests on a large sphere collider as on a plane.** A
  hull met a sphere at its one point nearest the center, its gap held
  only to a rounding of the radius, and on a large sphere that point
  wanders over a face lying on it. On a sphere of radius 1,000 of the
  hull's reaches or more, the hull now meets it by its vertices, as on
  a plane, each at its signed distance from the sphere, rounded once on
  the CPU path. On a smaller sphere it meets it at its nearest point as
  before. Hulls on a sphere of radius 1e6 now settle within 1.5e-4 of
  those on the plane through its top (0.036 before), and the GPU part
  agrees with the CPU path on spheres of radius 1e3 and 1e6
  ([#348](https://github.com/Rawframe-Project/maul-vfx/pull/348)).

## [0.14.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.14.0...v0.14.1) (2026-11-28)

This release fixes two cases where the CPU path's convex search answered
rigid hulls wrongly: against a box collider much larger than the body,
and where two shapes touch face to face. Results change only in those
cases. The golden hashes, the effect file format and the GPU part's
tolerances are unchanged.

### Fixed

- **A rigid hull meets a large box collider as it meets a small one.**
  The CPU path's search took its tolerances from the size of the
  shapes it compared, so against a box of half size 1e6
  (`MVFX_MAX_EXTENT`) a body 0.1 to 0.5 across could be reported
  touching 2e-3 away, and settled differently than on a small box:
  1.2e-2 apart in place after 45 steps. A box the particles' space
  does not turn is now searched clipped to the hull's neighbourhood,
  so its size no longer matters, and the GPU part, which searches the
  whole box, agrees with the CPU path on it. A turned box and a sphere
  are still searched whole; `mvfxRigidDef.hull` states their measured
  limit
  ([#339](https://github.com/Rawframe-Project/maul-vfx/pull/339)).
- **Shapes touching face to face are found touching.** Where two flat
  faces lay in one plane and touched along an edge, the search could
  end on a point far from the true one and report them apart by up to
  0.04, so a contact at a margin of 0.01 was missed. It now keeps the
  nearer answer. In a million box pairs checked against an exact
  answer, 119 touching pairs were missed before and none now. The GPU
  part does the same
  ([#341](https://github.com/Rawframe-Project/maul-vfx/pull/341)).

## [0.14.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.13.0...v0.14.0) (2026-11-08)

This release bounds what the GPU part's binary32 search of rigid hulls
must carry, refusing or killing what would overflow it, fixes the convex
search's answer in a rare overlap, makes a depth image's inputs safe for
both paths, and fixes a water crossing at the edge of a surface's grid.
Results change only in those cases. The golden hashes, the effect file
format and the GPU part's tolerances are unchanged.

### Changed

- **Breaking: a rigid hull born reaching past `MVFX_MAX_HULL_REACH`
  (2^28) from its center**, at the most its size over life scales it,
  is killed as it is born, on the CPU path and the GPU part alike, and
  counted in `valueKillCount`. The GPU part's convex search runs in
  binary32 and overflowed for shapes wider than about 4.3e9, where the
  two paths parted. The GPU part's statistics record has a new word,
  `MVFX_GPU_VALUE_KILL_COUNT`, so `MVFX_GPU_STATISTICS_WORDS` is 56
  ([#328](https://github.com/Rawframe-Project/maul-vfx/pull/328)).
- **Breaking: a planned instance's step is refused with
  `mvfx_errorLimit` by `mvfxGpuSim_AddPasses`** when an emitter of rigid
  hulls is kept out of a box collider with a half size, or a sphere with
  a radius, past `MVFX_MAX_PLANNED_COLLIDER` (2^28) in the particles'
  space. A collider reaches that size when the instance's scale carries
  it there, as a world box of half size 1e6 seen by a local emitter of
  an instance scaled by 1e-4; there the GPU part's search overflowed and
  parted from the CPU path. Steps within the bound are unchanged
  ([#330](https://github.com/Rawframe-Project/maul-vfx/pull/330)).
- **Breaking: `mvfxInstance_SetDepthImage` refuses a projection that
  binary32 cannot carry**, with `mvfx_errorInvalid`: one with an entry
  of it or of its inverse past 2^40 in size, or with its largest entry
  times its inverse's past 2^32. Before, such a projection, as one
  scaled by 1e-39 or one almost singular, was taken, and a planned
  instance handed the GPU infinite or subnormal entries
  ([#323](https://github.com/Rawframe-Project/maul-vfx/pull/323)).
- **Breaking: a depth image's turn given off unit (within 0.001) is
  normalized when it is set**, as an instance's transform is. Before,
  the CPU path turned and scaled the image's points and normals by the
  quaternion as given, while a planned instance composed it into one
  turn, so a local emitter's normals on the two paths were about 3e-4
  apart. The CPU path's
  collisions with such an image change
  ([#324](https://github.com/Rawframe-Project/maul-vfx/pull/324)).

### Fixed

- **Breaking: the convex search (a rigid hull against a box collider, or
  two hulls) no longer answers from a face its EPA step removed.** When
  the step's point lay in line with an edge of its horizon, as for a
  hull of size 0 along an axis inside a box, the search took its depth
  and normal from whatever the face's slot held, and a body could be
  pushed out 2 units along the wrong axis. Each step is now added whole
  or not at all. Every other search gives the same bits
  ([#317](https://github.com/Rawframe-Project/maul-vfx/pull/317)).
- **Breaking: a particle crossing a water surface at the low edge of its
  grid is decided by the water there.** The crossing point could round
  an ulp off the grid; the CPU path then read the surface's height
  uninitialized, and the GPU part read the crossing's normal at the
  grid's far corner. Every other crossing is unchanged
  ([#302](https://github.com/Rawframe-Project/maul-vfx/pull/302)).
- On the GPU part, a rigid hull of size 0 along an axis meeting a box
  collider now matches the CPU path. Its faces across that axis kept a
  normal about 1e30 long, because binary32 could not square it
  ([#325](https://github.com/Rawframe-Project/maul-vfx/pull/325)).
- `MVFX_NODISCARD` is the `[[nodiscard]]` attribute under GCC 14's C23
  mode too, so a program built with GCC 14 is warned when it drops a
  status. GCC 14 reports `__STDC_VERSION__` as 202000L there, and the
  macro expanded to nothing
  ([#305](https://github.com/Rawframe-Project/maul-vfx/pull/305)).

## [0.13.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.12.0...v0.13.0) (2026-11-04)

This release closes a gap in the rule that host code may not change a
context while it runs: five setters of a planned instance, and the GPU
part's two reports that call them, did not refuse it. A host that calls
them only outside its allocator, task hooks and host modules sees no
change. The simulation's results, the golden hashes, the effect file
format and the GPU part's tolerances are unchanged.

### Fixed

- **Breaking: `mvfxInstance_SetGasHolds`, `mvfxInstance_SetLiquidSpeed`,
  `mvfxInstance_SetWaterHolds`, `mvfxInstance_SetWaterSpeed` and
  `mvfxInstance_SetWaterCounts` now return `mvfx_errorBusy` when called
  from the context's host code** (its allocator, task hooks or host
  modules), count it as misuse and change nothing, as every other call
  that changes a context does. Before, called from a host module, each
  changed a gas's or water surface's state in the middle of the step,
  and no misuse was counted. `mvfxGpuSim_ReportGas` and
  `mvfxGpuSim_ReportWater` call them, so they now return
  `mvfx_errorBusy` there too
  ([#294](https://github.com/Rawframe-Project/maul-vfx/pull/294)).

## [0.12.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.11.0...v0.12.0) (2026-11-04)

This release bounds the work of rigid bodies that meet each other: a
body meets at most 64 of the bodies within its reach in a substep.
Results change only for a body with more than 64 bodies within its
reach, as when many overlap; no golden scene has one. The golden hashes
change only because the state they hash now holds the new counter. The
effect file format and the GPU part's tolerances are unchanged.

### Changed

- **Breaking: a rigid body meets at most `MVFX_MAX_BODY_CANDIDATES`
  (64) of the bodies within its reach in a substep**, the first in the
  particles' order, on the CPU path and the GPU part alike. Before, a
  body met every one, and each pair went through the narrow phase even
  after the pool was full and its contacts were only dropped, so bodies
  that overlap, as a burst born at one point does, made a substep's work
  grow with the square of the bodies: an effect of 3616 hulls born
  together took 20.4 s for a step of 1/30 s, built Release on one
  thread, and now takes 1.23 s. A body with more is counted once a
  substep in the new `mvfxEmitterStats.rigidCandidateCappedBodyCount`,
  and in the GPU part's statistics record's new word
  `MVFX_GPU_RIGID_CANDIDATE_CAPPED_BODY_COUNT`, so
  `MVFX_GPU_STATISTICS_WORDS` is 55
  ([#288](https://github.com/Rawframe-Project/maul-vfx/pull/288)).

## [0.11.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.10.0...v0.11.0) (2026-11-04)

This release changes how rigid bodies turn at their contacts, so every
rigid body that meets a collider or another body moves differently in
rounding, and the golden hashes change. It also ends a convex search in
an overlap shallow to rounding at once, and states how far the two paths
agree on a needle's spin. The effect file format and the GPU part's
tolerances are unchanged.

### Changed

- **Breaking: a contact's turn is taken in the body's frame**, on the
  CPU path and the GPU part. The impulse is rotated into the frame of
  the pose that places the contact's point on the body, the cross
  product and the inverse inertia are taken there, and only the turn is
  rotated out; friction's lever is built in the body's frame from its
  patch's point. Taken in the world, each rounding leaked about 2^-24 of
  the turn into the axis of a body's least moment, which a thin body's
  inverse inertia magnified by the square of its length over its width.
  A capsule pushed along a normal through its axis now gets no turn
  about that axis to rounding of its own size, not the world's. Every
  rigid body that meets a collider or another body turns differently in
  rounding, and a thin one by far more: of 419 capsules and boxes
  landing on a floor, those that one unit in the last place of every
  contact's lever parted by more than 1e-3 fell, rolling onto it and
  dropped upright, from 263 and 122 to 8 and 49 for boxes 1e-6 across,
  and from 114 and 44 to 39 and 32 for capsules 1/40 of their length
  across. The golden hashes change
  ([#281](https://github.com/Rawframe-Project/maul-vfx/pull/281)).
- **Breaking: EPA ends a search whose nearest face has the origin just
  outside it** once a step gains no more than a millionth of the face's
  distance, whichever side the origin is on. In an overlap shallow to
  rounding a convex search between rigid hulls ran its 64 steps without
  growing, and was counted as stopped; it now ends at once on the same
  face, so `mvfxEmitterStats.rigidSearchStopCount` no longer counts it,
  and a contact found there can differ in rounding. A pile of six hulls
  stopped a search in 7 of 81 rounding variants, and now in none. The
  golden hashes are unchanged by this
  ([#283](https://github.com/Rawframe-Project/maul-vfx/pull/283)).
- `mvfxRigidDef` and the guide state a measured limit: a body thinner
  than about 1/40 of its length takes its spin about its length from
  rounding once it meets something, so the CPU path and the GPU part
  agree on such bodies only statistically. Of 256 capsules and boxes
  1e-8 of their length across landing on a floor, 9 to 102 part between
  the paths at their first contacts, against at most one of those 1/4
  across. Results are unchanged
  ([#282](https://github.com/Rawframe-Project/maul-vfx/pull/282)).

## [0.10.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.9.0...v0.10.0) (2026-11-03)

This release changes rigid hulls' mass properties and refuses hulls too
thin or too small to resolve. The golden hashes and the GPU part's
tolerances are unchanged.

### Changed

- **Breaking: a rigid hull's volume, centroid and moments are
  integrated over its hull's triangles**, not over fans across its
  faces. A face gathers triangles whose corners lie within four
  tolerances of its plane, so a fan over it missed a sliver: a needle 1
  long with a ring of 6 points had its volume off by up to 3.5e6%, and a
  negative second moment at 29 widths. The volume is now within 2.6
  tolerances over the hull's width and the centroid within 0.4
  tolerances, as `mvfx_rigidHull` states. A hull with a face of more
  than three corners can move in its last bits; a hull of triangles
  only does not. The GPU part reads the same volume and moments
  ([#278](https://github.com/Rawframe-Project/maul-vfx/pull/278)).
- **Breaking: a hull no more than 8 tolerances deep behind any of its
  triangles, or whose volume or a second moment is below `FLT_MIN`, is
  refused** with the status points that span no volume get:
  `mvfxCreateEffect` of a rigid hull emitter over such a mesh returns
  `mvfx_errorUnsupported`, `mvfxMesh_GetHullCenter` gives no hull and
  `mvfxMesh_GetHullVertexCount` gives 0. A tolerance is three float
  epsilons of the sum of the positions' largest magnitudes on each axis
  (1.1e-6 within 1 of the origin). A needle 1 long about the origin is
  refused up to about 3e-6 across, and 10 from the origin up to about
  1e-4; a cube under about 4e-8 across is refused
  ([#278](https://github.com/Rawframe-Project/maul-vfx/pull/278)).

## [0.9.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.8.0...v0.9.0) (2026-11-03)

This release changes the simulation's results for thin and nearly
symmetric rigid bodies, and adds one constant. The golden hashes, the
effect file format and the GPU part's tolerances are unchanged.

### Added

- `MVFX_MIN_INERTIA_SHARE` (2^-18), in `maul-vfx/effect.h`: the least
  share of its trace a rigid body's least moment of inertia is held at
  (see Changed)
  ([#275](https://github.com/Rawframe-Project/maul-vfx/pull/275)).

### Changed

- **Breaking: a thin rigid body's least moment of inertia is held at
  `MVFX_MIN_INERTIA_SHARE` (2^-18) of its trace or more**, on both
  paths. Results change only for bodies thinner than that bound: boxes
  thinner than 1/512 of their length, capsules thinner than about
  1/440, and hulls whose least moment is under 2^-18 of their trace.
  Such a needle now turns about its length as a needle at the bound
  does, whatever its shape and however it lies in its mesh. Before, a
  needle hull lying along a diagonal of its mesh, from 1e-6 to 1.1e-4
  of its length across, did not turn about its length at all, and below
  1e-3 the GPU part gave its inertia differently from the CPU path (at
  1e-4 they parted by 0.43). The internal ceiling of 2^40 on a body's
  inverse inertia is gone
  ([#275](https://github.com/Rawframe-Project/maul-vfx/pull/275)).
- **Breaking: a free rigid body's two largest principal moments are
  held equal when within 2^-21 of the larger**, and their gap is ramped
  back to its own between 2^-21 and 2^-20. Both paths take the same
  middle moment, to the bit while the largest moment is at least
  2^-101. A body whose two largest moments are within 2^-20 of the
  larger and not already equal turns differently: needles and rods with
  a symmetric cross-section, mostly rigid hulls of such meshes. Bodies
  whose two largest moments are equal, as boxes and capsules with equal
  sides are, or more than 2^-20 apart keep their results. Diagonal
  needle hulls 2e-3 and 3.2e-3 of their length across, which parted
  between the GPU part and the CPU path in their first step by 1.4e-3,
  now agree within 1.2e-5
  ([#277](https://github.com/Rawframe-Project/maul-vfx/pull/277)).

## [0.8.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.7.0...v0.8.0) (2026-11-02)

This release adds one call to the GPU part. The simulation's results,
the effect file format and the GPU part's tolerances are unchanged.

### Added

- `mvfxGetGpuBudgets` gives how many shaders and pipelines of its
  device's budgets (`mrhiDeviceBudgets`' `shaders` and `pipelines`) a
  GPU object holds from its creation to its destruction: 20 and 120 in
  this release. A device that holds n GPU objects beside the program's
  own needs n times each more. It is a call rather than constants, so a
  host sizes its budgets for the library it links, and a later release
  may add fields at the end of its `mvfxGpuBudgets`
  ([#270](https://github.com/Rawframe-Project/maul-vfx/pull/270)).

## [0.7.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.6.0...v0.7.0) (2026-11-01)

This release changes the simulation's results: rigid bodies turn by a
new flow, rigid spheres' and capsules' unused sizes are tied to X, the
coupled water's lift rounds differently, and spawn draws take unbiased
bits, so the golden hashes move. The effect file format rises from
version 1 to 4 (files of earlier versions are refused), and the public
API takes the family's names, types and results throughout.

### Added

- A refused effect names the field at fault.
  `mvfxCreateEffect`, `mvfxWriteEffect`, `mvfxReadEffect` and
  `mvfxCreateEffectFromBytes` take an optional last parameter,
  `mvfxEffectRefusal*`, which holds the status, the refused field's path
  of file tags with the item of each array, and the emitter, gas or
  water surface it is in. `mvfxGetEffectFieldPath` writes that path as
  text, such as `emitters[2].overLife.size.curve.keys[3].time`. A def an
  effect file holds that the validator refuses is now reported at the
  refused field's offset, not at the effect section's
  ([#182](https://github.com/Rawframe-Project/maul-vfx/pull/182)).
- A force's strength is a value source (`mvfxScalarSource`), resolved
  per instance per step: a range draws once per instance and force, a
  curve reads the emitter's loop age at the step's start, and a
  parameter reads its x at each step. An effect can now ramp a force over
  its loop or give each instance its own strength without driving a
  parameter every frame. `strengthFromParameter` and `parameter` are
  removed; a parameter source says the same. A strength of one value
  resolves bit for bit as the old float did. The golden scene now drives
  its forces by curves and a range, so its hashes change
  ([#184](https://github.com/Rawframe-Project/maul-vfx/pull/184)).

### Changed

- **Breaking: the effect file is written as tagged fields and leaves
  defaults out.** Each field carries a 32-bit tag and its length, a
  reader gives an absent field its default and refuses a tag it does not
  know, and the writer leaves out every field that holds its default, so
  a field added to a def no longer changes every file's bytes. The
  golden scene's smallest effect goes from 2,492 bytes to 1,704. With
  the force's strength above and the kinds' types below,
  `MVFX_FILE_VERSION` goes from 1 to 4 and the effect JSON form from
  format 1 to 5; files of earlier versions are refused with
  `mvfx_errorVersion`. Results are unchanged by the format itself
  ([#180](https://github.com/Rawframe-Project/maul-vfx/pull/180),
  [#184](https://github.com/Rawframe-Project/maul-vfx/pull/184),
  [#206](https://github.com/Rawframe-Project/maul-vfx/pull/206)).
- **Breaking: results take the family's shared values and meanings.**
  Every error result but invalid and capacity takes the family's value
  (stale -3, state -6, version -7, limit -9, busy -10, missing -32), and
  the new `mvfx_errorUnsupported` (-4) and `mvfx_errorFormat` (-8) are
  returned. A call from the context's host code answers
  `mvfx_errorBusy` instead of `mvfx_errorState`; a call needing a
  planned or an unplanned instance, or an effect the GPU part does not
  run, answers `mvfx_errorUnsupported`; a creation past a table of the
  context's def answers `mvfx_errorCapacity` instead of
  `mvfx_errorLimit`; malformed effect file bytes answer
  `mvfx_errorFormat` instead of `mvfx_errorInvalid`.
  `mvfxPlannedBirth`'s `reserved[2]` are `eventKeyLow` and
  `eventKeyHigh`
  ([#123](https://github.com/Rawframe-Project/maul-vfx/pull/123)).
- **Breaking: a value past one of the library's named bounds
  (`MVFX_MAX_*`, `MVFX_MIN_*`) is refused with `mvfx_errorLimit`**, where
  it answered `mvfx_errorInvalid`, in defs and direct arguments alike,
  and a def past a bound counts no misuse. NaN, infinities and ranges
  without a named constant still answer `mvfx_errorInvalid`. Every def
  and argument accepted before is accepted now
  ([#145](https://github.com/Rawframe-Project/maul-vfx/pull/145)).
- **Breaking: public names follow the family's naming rule.** Getters
  take `Get` (`mvfxResultName` is `mvfxGetResultName`,
  `mvfxGetContextMisuse` is `mvfxContext_GetMisuse`), hook types end in
  `Function` (`mvfxTaskFn` is `mvfxTaskFunction`), switch fields take
  `enable` (`enabled` is `enable`, `sceneQueries` is
  `enableSceneQueries`), and outputs end in `Out`; the pull request lists
  every rename. A counter is named by what it counts (`...Count`,
  `...Dropped`, `...Refused`) in `mvfxEmitterStats`, `mvfxEmitterPlan`,
  `mvfxWaterInfo` and the GPU part's statistics words.
  `mvfxRangeSource` is `mvfxMakeRangeSource`, the GPU part's
  `mvfxGpuSim_Expand*` calls are `mvfxGpuSim_Add*Expansion`, and
  `mvfxContext_Step`, `mvfxContext_StepTicks` and
  `MVFX_MAX_STEP_SECONDS` move to `maul-vfx/context.h`. Four reads take
  a `const mvfxContext*` and are not refused as busy
  ([#179](https://github.com/Rawframe-Project/maul-vfx/pull/179),
  [#212](https://github.com/Rawframe-Project/maul-vfx/pull/212),
  [#215](https://github.com/Rawframe-Project/maul-vfx/pull/215)).
- **Breaking: every kind is an `int32_t` and every flag set a
  `uint32_t`.** The 45 kind typedefs were `uint8_t`, so a kind kept in an
  `int` was truncated instead of refused: -1 became 255, and
  `INT32_MIN` became 0, a valid kind. `mvfxGasWalls` and
  `mvfxWaterWalls` are `uint32_t`, the event masks are the new
  `mvfxEventMask`, and the raw `space` fields are `mvfxSimulationSpace`,
  which moves to `modules.h`. Struct layouts change, and a negative kind
  is refused everywhere
  ([#206](https://github.com/Rawframe-Project/maul-vfx/pull/206)).
- **Breaking: `plan.h`'s layouts are final for 1.0.**
  `mvfxPlannedKillRule.minimumAgeTicks` is `int64_t`, and
  `mvfxWaterPlan.dt` is `mvfxWaterPlan.substepSeconds`
  ([#216](https://github.com/Rawframe-Project/maul-vfx/pull/216)).
- **Breaking: a mesh's hull is built once, when the mesh is created.**
  `mvfxMesh_GetHullCenter` and `mvfxMesh_GetHullVertexCount` take a
  `const mvfxContext*`, no longer fail with `mvfx_errorCapacity` or count
  misuse, and give the hull of the positions the mesh was created with.
  A rigid hull no longer follows a `mvfxMesh_SetPositions` done before
  the effect is made
  ([#191](https://github.com/Rawframe-Project/maul-vfx/pull/191)).
- **Breaking: a rigid hull over a mesh with no hull** (vertices that span
  no volume) is refused with `mvfx_errorUnsupported`, not
  `mvfx_errorInvalid`
  ([#223](https://github.com/Rawframe-Project/maul-vfx/pull/223)).
- **Breaking: a refused output call clears its outputs.** It zeroes the
  program's buffers over the span it is given, except layout records
  with a NULL context or a stale layout, and gives counts, sizes and
  bounds of 0 even when the context or another output is NULL. A call
  refused as busy from host code writes none of its outputs
  ([#173](https://github.com/Rawframe-Project/maul-vfx/pull/173)).
- **Breaking: `mvfxCreateEffect` and `mvfxCreateEffectFromBytes` give the
  null id when the context is NULL**, instead of leaving the id as it
  was
  ([#172](https://github.com/Rawframe-Project/maul-vfx/pull/172)).
- **Breaking: `mvfxHash64` takes its byte count as `int64_t`**, so one
  call hashes 2 GiB or more. Its result is unchanged for every count
  that fits in `int32_t`
  ([#186](https://github.com/Rawframe-Project/maul-vfx/pull/186)).
- **Breaking: the GPU part (`maul-vfx-rhi`) builds on Maul RHI 0.15.0**
  instead of 0.8.0, so a host that uses Maul RHI itself moves with it.
  A host makes the device and passes it in, calls Maul RHI by its 0.12.0
  names (`mrhiPass_Begin`, `mrhiDevice_CompileFrame`,
  `mrhiRequest_TakeReadback` and the rest) and sets its device's
  `budgets`, as the guide shows. Maul RHI's enumerations are `int32_t`,
  its bit sets `uint32_t`, `mrhiPass_WriteBuffer` takes a `size_t`
  count, `mrhiResourcePlan.usage` is `bufferUsage` and `textureUsage`,
  and `mrhiQuerySetDef.type` is `kind`. A device's refusal of a call
  from inside its own allocator answers `mvfx_errorBusy`, and a creation
  past a device limit within the adapter's answers
  `mvfx_errorCapacity` where it answered `mvfx_errorUnsupported`. On
  D3D12 the kernels' float math now runs as written (DXC no longer
  reorders it), so results there can differ from those of builds
  against Maul RHI 0.10.0
  ([#138](https://github.com/Rawframe-Project/maul-vfx/pull/138),
  [#166](https://github.com/Rawframe-Project/maul-vfx/pull/166),
  [#210](https://github.com/Rawframe-Project/maul-vfx/pull/210),
  [#214](https://github.com/Rawframe-Project/maul-vfx/pull/214)).
- **Breaking: `mvfxCreateGpu` and `mvfxCreateGpuSim` answer the device's
  status when it refuses to make an object** (`mvfx_errorCapacity`,
  `mvfx_errorUnsupported`, `mvfx_errorState` for a device not ready yet,
  or the new `mvfx_errorPlatform`) instead of `mvfx_errorState`, which a
  host retried for ever; `mvfxCreateGpuSim` answers
  `mvfx_errorCapacity` when its allocator fails inside a part
  ([#125](https://github.com/Rawframe-Project/maul-vfx/pull/125)).
- **Breaking: a gas def whose `cellSize` is below `MVFX_MIN_GAS_CELL`
  (1e-6) is refused** with `mvfx_errorLimit`; see the gas fix below
  ([#149](https://github.com/Rawframe-Project/maul-vfx/pull/149)).

### Fixed

- **Breaking, results change: rigid bodies turn by a Casimir splitting
  of their free flow**, their spin and orientation together, on both
  paths. The old explicit gyroscopic step froze needles (93 of 504 in a
  probe) and drifted from the true motion: a box spun near a principal
  axis had its world momentum off by up to 1.8% and its energy by 19%
  over 10 s. Every spinning body that is not of one moment about every
  axis moves differently, and angular drag slows a body's spin before it
  turns. The golden hashes change
  ([#120](https://github.com/Rawframe-Project/maul-vfx/pull/120)).
- **Breaking, results change: a rigid sphere's Y and Z and a capsule's Z
  are held at X.** Those axes meant nothing to the solver, yet any value
  was stored, so a host drew a sphere of size {1, 3, 2} as an ellipsoid
  and the GPU part took a sphere of size {1e-20, 1e6, 1e6} as a point.
  An effect, effect file or spawn request that sets them unlike X is
  refused with `mvfx_errorInvalid`, a host module that writes such a
  size has its particle killed (counted in `valueKillCount`), and a drawn,
  a parameter's or an inherited size takes X's value there. The golden
  hashes change
  ([#109](https://github.com/Rawframe-Project/maul-vfx/pull/109)).
- **Results change: a box's surface and shell births and every speed
  drawn from a range take unbiased bits.** A burst of 40,000 particles on
  a box's surface put 75% on the negative faces, and speeds fell in
  alternate bands of their range. Both paths change alike, so a planned
  instance still matches its CPU twin. The golden hashes change, and the
  GPU part's flocking test scenes take their own tolerances (1e-3 in a
  view cone, 2.1e-4 in a full view, from 1e-4), since a close
  neighbor's separation magnifies the paths' rounding there
  ([#240](https://github.com/Rawframe-Project/maul-vfx/pull/240)).
- **Breaking, results change: water heights and depths are held within
  the new `MVFX_MAX_WATER_DEPTH`** (1e12 of its lengths) after each
  step's pushes, crossings, pours and sources. Four inputs the library
  accepts overflowed a depth or a normal. A coupled particle's
  lift is computed in another order and rounds differently, so the
  golden scene's coupled water changes from its 14th step
  ([#178](https://github.com/Rawframe-Project/maul-vfx/pull/178)).
- Rigid bodies stay finite at the size, density and scale ends the
  validator accepts. A body is solved in its own units, a pair in the
  lighter body's, and a needle's inverse inertia is held at 2^40 in its
  units. In local probes of the cases the validator accepts, 90 of 396
  bodies went non-finite and 69 more lost their spin, and at least 54
  of 504 needles went non-finite; now all of them stay finite and keep
  their spin, and with the new flow above no needle stops turning. Results
  within binary32's normal range are the same bits, except for needles
  thinner than about a millionth of their length
  ([#106](https://github.com/Rawframe-Project/maul-vfx/pull/106),
  [#110](https://github.com/Rawframe-Project/maul-vfx/pull/110),
  [#113](https://github.com/Rawframe-Project/maul-vfx/pull/113)).
- A rigid body's velocity is held to `MVFX_MAX_SPEED` after its own
  contacts, and its spin is checked after a host module against what its
  own step gives it, so a host module that never wrote a body's velocity
  or spin no longer gets it killed
  ([#128](https://github.com/Rawframe-Project/maul-vfx/pull/128),
  [#130](https://github.com/Rawframe-Project/maul-vfx/pull/130)).
- **Breaking: a fast particle's speed is held along its heading.** The
  step clamped each axis apart, so a particle at (2e9, 1e9) under a bound
  of 1e9 turned from 26.6 to 45 degrees. It now scales the velocity, and
  the host modules' check kills a speed past the bound rather than a
  component past it. Results change only for particles past the bound
  off an axis
  ([#135](https://github.com/Rawframe-Project/maul-vfx/pull/135)).
- The core's sine and cosine reduce an argument past 2^24 exactly,
  where they gave sin 0 and cos 1: a body turning more than 2^24 radians in half a
  substep never turned. Results up to 2^24 are unchanged
  ([#133](https://github.com/Rawframe-Project/maul-vfx/pull/133)).
- Units stay finite where a squared length passes binary32's range:
  at the largest spacing and scale, or with places
  past 2^63 apart, a sheet's drag, a projection and a tear's direction
  went NaN, infinite or zero. Values within range keep their bits
  ([#146](https://github.com/Rawframe-Project/maul-vfx/pull/146)).
- **Breaking: a short vector is measured scaled up**, so no square
  flushes on a device that flushes subnormals. Every length the core
  measures changes its bits only for a vector whose
  largest component is below 2^-38 and some of whose squares were
  subnormal
  ([#159](https://github.com/Rawframe-Project/maul-vfx/pull/159)).
- **Breaking: a sheet's cross product flushes below the least normal
  alike on every device.** Each scaled edge component, product and
  difference below 2^-126 is +0 on both paths, as D3D12 does by
  specification; a triangle whose cross product becomes 0 takes no drag
  ([#154](https://github.com/Rawframe-Project/maul-vfx/pull/154)).
- A sheet's air share is decided past a sixth before its product can
  overflow, on both paths
  ([#153](https://github.com/Rawframe-Project/maul-vfx/pull/153)).
- A smoke gas's faces are held to `MVFX_MAX_SPEED`: at the forces'
  limits they went NaN within the first step. Results change only where
  a face passed 1e9
  ([#149](https://github.com/Rawframe-Project/maul-vfx/pull/149)).
- A gas cell's density, temperature and fuel are held within 2^80 in its
  buoyancy, so splats from many particles no longer make a face infinite,
  or NaN under a drag
  ([#155](https://github.com/Rawframe-Project/maul-vfx/pull/155)).
- The GPU part matches the CPU path where it did not:
  - a needle's mass no longer flushes to 0, which made it a point that
    does not turn
    ([#124](https://github.com/Rawframe-Project/maul-vfx/pull/124));
  - a NaN or infinite velocity is left to the kill rules instead of a
    clamp a device may turn finite
    ([#137](https://github.com/Rawframe-Project/maul-vfx/pull/137));
  - finiteness is tested on the bits, which a device may not fold away
    as WGSL allows it to fold compares
    ([#140](https://github.com/Rawframe-Project/maul-vfx/pull/140),
    [#141](https://github.com/Rawframe-Project/maul-vfx/pull/141));
  - every angle is reduced exactly in the kernels' sine and cosine, so
    turns match the CPU path's at any angle; GPU results change
    ([#142](https://github.com/Rawframe-Project/maul-vfx/pull/142));
  - a quotient below 2^-126 rounds as C divides, where it built a NaN or
    a wrong number
    ([#152](https://github.com/Rawframe-Project/maul-vfx/pull/152));
  - a grid cell past 2^24 is taken in integers, as the core floors it
    ([#164](https://github.com/Rawframe-Project/maul-vfx/pull/164)).
- Destroying an object frees its slot before its memory, so a host's
  `free` hook that reads the destroyed id no longer reads freed memory
  ([#194](https://github.com/Rawframe-Project/maul-vfx/pull/194)).
- `mvfxContext_GetMisuse` and `mvfxContext_GetParticles` answer 0 for a
  NULL context instead of crashing
  ([#218](https://github.com/Rawframe-Project/maul-vfx/pull/218)).
- Planning a kill rule converts its `minimumAge` to ticks only for
  `mvfx_killSlower`, the kind that reads it. A NaN or 1e30 there, which
  other kinds accept, was undefined behavior
  ([#220](https://github.com/Rawframe-Project/maul-vfx/pull/220)).
- `mvfxReadEffect` refuses memory that overlaps the file's bytes with
  `mvfx_errorInvalid`, where it laid the def over bytes it was still
  reading
  ([#226](https://github.com/Rawframe-Project/maul-vfx/pull/226)).
- An out-of-range `neighbors.source` is refused naming
  `emitters[i].neighbors.source`, not the emitters as a whole
  ([#204](https://github.com/Rawframe-Project/maul-vfx/pull/204)).

## [0.6.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.5.0...v0.6.0) (2026-10-27)

### Changed

- **Breaking: the GPU part (`maul-vfx-rhi`) builds on Maul RHI 0.8.0**
  instead of 0.7.0. A host that uses Maul RHI itself moves to 0.8.0
  too: every new device texture reads as zeros in its first frame,
  cleared in Maul RHI's own zero pass, and drivers built outside Maul
  RHI's tree declare driver interface version 8. The GPU part's own
  textures are its 1-pixel depth and normal images, which no kernel
  reads, so its results are unchanged. The core, the simulation's
  results, the effect file format and the GPU part's tolerances are
  unchanged
  ([#101](https://github.com/Rawframe-Project/maul-vfx/pull/101)).
- **Breaking: `mvfxPlannedLiquid` gains `unit`, after `radius`.** Its
  `square`, `poly6`, `spiky`, `restInverse`, `softening`,
  `tensileInverse` and `tensileScale` are now in that unit rather than
  in the particles' space; see the fix below
  ([#95](https://github.com/Rawframe-Project/maul-vfx/pull/95)).
- On WebAssembly the float environment's entries compile away, so each
  public function that works with floats compiles to its worker alone:
  the web build's library is 1.4%
  smaller, with the same results. Native builds are unchanged
  ([#105](https://github.com/Rawframe-Project/maul-vfx/pull/105)).

### Fixed

- A particle liquid stays finite over its kernel radius's whole valid
  range. Before, a radius near either end, such as a world-space liquid
  under an instance's largest or smallest scale, made its kernel
  factors overflow or round to 0, and its particles' places and
  velocities went non-finite by the second step. The kernels now
  measure lengths in a unit, the power of two that leaves the radius
  from 1 to 2 in it. Every scaling is exact, so results within
  binary32's normal range are the same bits and the golden hashes are
  unchanged
  ([#95](https://github.com/Rawframe-Project/maul-vfx/pull/95)).
- The GPU part's liquid kernel moves a correction out of the unit by a
  product, exact on every device, rather than a division, which WGSL
  allows to be 2.5 ULP off
  ([#98](https://github.com/Rawframe-Project/maul-vfx/pull/98)).

## [0.5.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.4.0...v0.5.0) (2026-10-26)

### Changed

- **Breaking:** the GPU part (`maul-vfx-rhi`) now builds on Maul RHI
  0.7.0 instead of 0.3.0. Its public headers include Maul RHI's, and a
  host hands it its own Maul RHI device, so a host that uses Maul RHI
  itself moves to 0.7.0 too. What a host gets from Maul RHI 0.3.0 to
  0.7.0:
  - every new buffer reads as zeros until the frame graph writes it,
    on every backend, cleared in the first frame that imports it by a
    pass of Maul RHI's own that takes nothing from the frame's budgets;
    the buffers `mvfxGpuSim_GetParticles` hands out are therefore
    zeroed in the frame of the simulation's first step, though until
    that frame has run they stay undefined, as `sim.h` says;
  - shader containers are version 2, and version 1 is refused: the GPU
    part's kernel containers are rebuilt with 0.7.0's tools, and a
    host's own containers must be written again with them;
  - a pipeline cache is read only under the Maul RHI ABI version that
    wrote it, so caches from 0.6.0 or earlier are refused;
  - every failed call sets the pointers and ids it was given to NULL or
    the null id;
  - a program's pass ids start at 2;
  - on Direct3D 12, a transfer pass that clears runs on the compute
    queue, since copy lists cannot clear: the GPU part's contacts' and
    self-collision's write passes every step, a grid's the first time
    it empties its counts, an emitter's at the first step, and a gas's
    and a water surface's after a clear;
  - conformance mustpass lists for driver interface versions 4 to 6 are
    gone, and diagnostic codes are no longer promised to stay fixed.

  The core is unchanged, and so are the simulation's results, the
  effect file format and the GPU part's tolerances. On Direct3D 12
  (WARP) the drag factors stay at #84's measure: decay 8.01e-7, carry
  1.85e-7 and push 2.20e-7 against bounds of 4e-6, 2e-6 and 2e-6
  ([#91](https://github.com/Rawframe-Project/maul-vfx/pull/91)).
- `sim.h` and the user guide say that every buffer
  `mvfxGpuSim_GetParticles` gives is undefined until the simulation's
  first step is recorded and its frame has run
  ([#89](https://github.com/Rawframe-Project/maul-vfx/pull/89)).

### Fixed

- The GPU sample builds on Windows with warnings as errors again: it
  defines `_CRT_SECURE_NO_WARNINGS` for its `getenv`, as the tests do.
  The nightly Direct3D 12 job had stopped at its build since #69, in
  0.4.0 ([#92](https://github.com/Rawframe-Project/maul-vfx/pull/92)).

## [0.4.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.3.2...v0.4.0) (2026-10-26)

### Changed

- **Breaking:** every value a particle stores or shows now stays within
  a limit for its role, so every output (records, sprites, ribbons,
  lights, events, bounds) is finite for an effect without a solver of
  its own. Before, the products formed after a birth were unbounded: a
  size, alpha or rotation speed over life could reach 1e48, any space
  scale past 3.4 made a size drawn near `MVFX_MAX_DRAW` infinite, and a
  host module could leave a NaN. A limit applies where the value comes
  from:
  - **Refused** (`mvfx_errorInvalid`): an effect whose life curve's
    value times its largest baked sample passes the new
    `MVFX_MAX_LIFE_SCALE` (1e6), whose gradient key passes the new
    `MVFX_MAX_COLOR` (1e6), or whose value source can draw past its cap:
    a size's axis past `MVFX_MAX_EXTENT` over its size over life, a
    colour's channel past `MVFX_MAX_COLOR` over its colour over life, a
    spin or angular velocity past the new `MVFX_MAX_SPIN` (1e6 rad/s)
    over its rotation speed over life, a custom attribute past
    `MVFX_MAX_VALUE` over its scale, anything else past
    `MVFX_MAX_DRAW`. So are a parameter default or a value set with
    `mvfxInstance_SetParameter` that takes a source reading it past its
    cap, and a `mvfxSpawnRequest` colour or size past its emitter's cap.
  - **Held:** an event's inherited colour and size, to the spawning
    emitter's caps; each moved particle's velocity, within the new
    `MVFX_MAX_SPEED` (1e9) per axis, times the instance's scale for a
    world-space emitter.
  - **Killed:** a particle a host module leaves with a place past the
    new `MVFX_MAX_PLACE` (1e30) on an axis, a non-finite angle or
    orientation, a velocity past the hold or a value past its cap. It
    is counted in the new `mvfxEmitterStats.valuesKilled`, apart from
    `killed`.

  `mvfxOverLifeView` gains `colorCaps` and `sizeCaps`, so a host's own
  GPU path can hold inherited values as the library does. Every effect
  in the samples, the tests and the user guide is taken unchanged, and
  the largest value any of them uses, apart from the tests written at
  the limits, is at least 1,500 times below its limit. The check after
  a host module costs under 1 ns a particle a step (measured on 100,000
  sprites, one core, Release). The simulation's results for every
  effect still taken, the effect file's bytes and version, and the GPU
  part's tolerances are unchanged. Solvers (liquids, rigid particles,
  contacts and units, gases, water surfaces) keep their own state and
  are not yet bounded this way
  ([#79](https://github.com/Rawframe-Project/maul-vfx/pull/79)).

### Fixed

- The GPU part's drag factors no longer lose precision in binary32 just
  past their series cutoff. A birth's move, a particle with its own drag
  scale, a particle under winds with a falloff and a particle in water
  took a push up to 16.9 times off its value; the push is now within
  3.6e-7 of the core's (relative), and every factor within 9e-7. GPU
  results change within the GPU part's tolerances, which do not change.
  The CPU path, its results and the effect file are unchanged
  ([#84](https://github.com/Rawframe-Project/maul-vfx/pull/84)).
- An emitter whose speed limit is off no longer carries that limit's
  dampen into its step, so a NaN there no longer reaches the binary64
  exponential's conversion, which sanitizers reported as undefined
  behaviour; the binary64 exponential also gives a NaN back before
  converting. No output changed; results are unchanged
  ([#82](https://github.com/Rawframe-Project/maul-vfx/pull/82)).

### Security

- The GPU part (`MAUL_VFX_RHI=ON`) now writes every byte of the buffers
  `mvfxGpuSim_GetParticles` hands to the host at a simulation's first
  step, before any of them holds a step's results. After a clear and at
  a simulation's first step, the whole statistics record is uploaded,
  with every word the emitter does not keep at 0. At that first step
  the two particle buffers, the events buffer and the plexus links
  buffer are cleared. `sim.h` states that unkept statistics words hold
  0, and `sim.h` and the user guide state that slots and entries past
  each count are undefined and not to be read. Results, the effect file
  and the GPU part's tolerances are unchanged
  ([#86](https://github.com/Rawframe-Project/maul-vfx/pull/86),
  [#87](https://github.com/Rawframe-Project/maul-vfx/pull/87),
  [GHSA-hj35-99h7-jf52](https://github.com/Rawframe-Project/maul-vfx/security/advisories/GHSA-hj35-99h7-jf52)).

## [0.3.2](https://github.com/Rawframe-Project/maul-vfx/compare/v0.3.1...v0.3.2) (2026-10-25)

### Fixed

- `mvfxCreateGpuSim` no longer builds the 2 MB simulation struct as a
  temporary. An unoptimized build put that temporary on the stack,
  where its 2,160,296-byte frame overflowed a Windows thread's default
  1 MB stack on every call. Optimized builds were not affected.
  Results, the effect file and the GPU part's tolerances are unchanged
  ([#63](https://github.com/Rawframe-Project/maul-vfx/pull/63)).

## [0.3.1](https://github.com/Rawframe-Project/maul-vfx/compare/v0.3.0...v0.3.1) (2026-10-25)

### Fixed

- The GPU part's kernels are compiled with naga's Restrict index policy:
  an index into an array, a buffer or a texture is held in range, so a
  kernel's result is defined on every driver for any input, as the
  core's is. The kernel containers' headers grow by 5.9% (74,257,784 to
  78,646,288 bytes). Results, the effect file, the CPU path and the GPU
  part's tolerances are unchanged
  ([#60](https://github.com/Rawframe-Project/maul-vfx/pull/60)).

## [0.3.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.2.0...v0.3.0) (2026-10-25)

### Changed

- **Breaking:** every value a source draws is now finite. The new
  `MVFX_MAX_DRAW` (1e38, `value.h`) bounds it: a source's base at its
  largest size times the larger size of its ends must be at most that.
  The base is a curve's largest baked value (a cubic's rise between keys
  counts, not only its keys), a gradient's largest colour or alpha key,
  or a parameter's value. Refused:
  - an effect with a curve or gradient source past the bound, made from
    a def or read from an effect file;
  - an effect whose parameter defaults take a source reading them past
    it, each component checked against the ends of the sources that
    read it;
  - a value set with `mvfxInstance_SetParameter` that does the same,
    with `mvfx_errorInvalid`, counted as misuse; a component no source
    reads takes any finite value.

  Before, a curve key of 1e18 between ends of 1e30 drew an infinite
  value. The effect file's bytes and version are unchanged, and so are
  the simulation's results for every effect still taken. Values can
  still become infinite after a birth, through the over-life products (a
  size times its size over life, a colour times its colour over life, a
  rotation speed times its scale), which
  [#53](https://github.com/Rawframe-Project/maul-vfx/issues/53) tracks
  ([#55](https://github.com/Rawframe-Project/maul-vfx/pull/55)).

### Fixed

- The GPU part gives a NaN the value the CPU path gives wherever a
  kernel turns a float into an integer (a lattice cell, a sample count,
  a curve's sample, a capsule's core spans, a contact's tick). It holds
  the float as the core's `fminf(fmaxf(v, low), high)` does, taking a
  NaN to `low`, where before the integer depended on the driver. Every
  finite value converts as before, so results and the GPU part's
  tolerances are unchanged
  ([#54](https://github.com/Rawframe-Project/maul-vfx/pull/54)).

## [0.2.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.1.2...v0.2.0) (2026-10-25)

### Changed

- **Breaking:** the GPU part (`maul-vfx-rhi`) now builds on Maul RHI
  0.3.0 instead of 0.0.1. Its public headers include Maul RHI's, and a
  host hands it its own Maul RHI device, so a host that uses Maul RHI
  itself moves to 0.3.0 too. A Maul RHI driver built outside Maul RHI's
  tree must be rebuilt for its driver interface version 7. What a host
  gets from Maul RHI 0.1.0 to 0.3.0:
  - on Direct3D 12, the GPU part's transfer passes (uploads, clears and
    copies, all of buffers) run on a copy queue of their own, each after
    the passes it depends on; a device also takes more memory from the
    host's allocator when it is made;
  - a buffer read in a second read state takes the barrier it was
    missing, which can raise a frame's barrier count.

  The core is unchanged, and so are the simulation's results, the effect
  file format and the GPU part's tolerances
  ([#49](https://github.com/Rawframe-Project/maul-vfx/pull/49)).

### Fixed

- A planned instance's births that the host spawns before a looping
  emitter's start delay ends now report a `sourceAge` of 0 in their plan
  (`mvfxPlannedBirth`), the loop's start, instead of a negative share of
  the loop. What those births draw is unchanged
  ([#50](https://github.com/Rawframe-Project/maul-vfx/pull/50)).

## [0.1.2](https://github.com/Rawframe-Project/maul-vfx/releases/tag/v0.1.2) (2026-10-24)

### Changed

- The allocator's `alloc` and `free` and the task hooks' `enqueueTask`
  and `finishTask` now run in the host thread's own floating-point
  setting, even when the library calls them from inside a step or an
  effect's creation. Called from there, they used to run in the
  library's. Host modules still run in the library's setting, since
  their results feed the simulation.

### Fixed

- Every public call that computes floats now runs in the library's
  floating-point setting (round to nearest, subnormals kept, no
  traps). It leaves the thread's setting as it found it, sticky
  exception flags included, and on 32-bit x86 the x87 control word too.
  Until 0.1.1 only a step, a prewarm, an effect's compile and the task
  ranges did this. Every other call ran in the host thread's setting,
  so a host with flush-to-zero, denormals-are-zero or another rounding
  mode could get different bits, and the call's arithmetic could leave
  exception flags behind. The same bits under any host setting now
  hold for:
  - effects: `mvfxCreateEffect`, `mvfxCreateEffectFromBytes`,
    `mvfxReadEffect`, `mvfxWriteEffect`, `mvfxEffect_GetEmitterView`;
  - meshes: `mvfxCreateMesh`, `mvfxMesh_SetPositions`,
    `mvfxMesh_HullCenter`, `mvfxMesh_HullVertexCount`;
  - instances: `mvfxCreateInstance`, `mvfxInstance_SetTransform`,
    `mvfxInstance_SetColliders`, `mvfxInstance_SetAttachFrames`,
    `mvfxInstance_SetDepthImage`, `mvfxInstance_WakeBodies`,
    `mvfxInstance_PushWater`, `mvfxInstance_AnswerSceneQueries`,
    `mvfxInstance_Stop`, `mvfxInstance_Restart`,
    `mvfxInstance_GetEmitterStats`;
  - steps: `mvfxContext_Step`, `mvfxContext_StepTicks`,
    `mvfxInstance_Prewarm`;
  - output: `mvfxInstance_WriteParticles`, `mvfxInstance_WriteLights`,
    `mvfxInstance_WriteRibbons`, `mvfxInstance_WritePlexus`,
    `mvfxInstance_WriteSurfaceMesh`, `mvfxInstance_ExpandSprites`,
    `mvfxInstance_ExpandRibbons`, `mvfxInstance_ExpandTubes`,
    `mvfxInstance_ExpandSheets`, `mvfxInstance_ExpandPlexus`,
    `mvfxInstance_GetBounds`, `mvfxContext_OrderEmitters`;
  - gases and water: `mvfxInstance_ReadGas`, `mvfxInstance_ReadGasAs`,
    `mvfxInstance_SampleGas`, `mvfxInstance_GetGasInfo`,
    `mvfxInstance_ReadWater`, `mvfxInstance_SampleWater`,
    `mvfxInstance_GetWaterInfo`;
  - planned instances: `mvfxInstance_GetEmitterPlan`,
    `mvfxInstance_GetEmitterStepPlan`, `mvfxInstance_GetGasPlan`,
    `mvfxInstance_GetGasStepPlan`, `mvfxInstance_GetWaterPlan`,
    `mvfxInstance_GetWaterStepPlan`, `mvfxInstance_SetLiquidSpeed`,
    `mvfxInstance_SetWaterSpeed`, `mvfxInstance_SetWaterCounts`;
  - without a context: `mvfxSrgbSteps`, `mvfxBakeCurlNoise`.

  The other public calls compute no float and need no change:
  defaults, counts, views of stored values, destruction, integer draws,
  grids' values (converted to binary16 by their bits) and inputs stored
  as given.

## [0.1.1](https://github.com/Rawframe-Project/maul-vfx/releases/tag/v0.1.1) (2026-10-24)

### Fixed

- A context step ran the gas substeps (pours, splats, buoyancy, push,
  confinement, burning and solids) and the planning of planned gas
  instances in the host thread's floating-point mode. A host running
  with flush-to-zero, denormals-are-zero or another rounding mode could
  get different gas results. The whole step now runs in the library's
  mode, and the host's mode is restored after it.

## [0.1.0](https://github.com/Rawframe-Project/maul-vfx/compare/v0.0.1...v0.1.0) (2026-10-24)

### Changed

- **Breaking:** the GPU part's def, `mvfxGpuDef`, carries the ABI version after its cookie, as the context's def does. `mvfxDefaultGpuDef` is now built into the program from the headers it includes, no longer exported by the library. Rebuild against the 0.1.0 headers: `mvfxCreateGpu` refuses a def made with other headers with `mvfx_errorVersion`.
- **Breaking:** `mvfxMesh_HullCenter` takes a `bool* hullOut` before `centerOut`, which says whether the mesh has a hull a rigid particle can take. A mesh whose vertices span no volume, or whose hull has more than `MVFX_MAX_HULL_VERTICES` vertices, now gives `mvfx_success` with `hullOut` false and a zero center, where it gave `mvfx_errorInvalid`. `mvfxMesh_HullVertexCount` gives `mvfx_success` with a count of 0 for a mesh whose vertices span no volume.
- **Breaking:** the misuse count (`mvfxGetContextMisuse`) now counts only arguments a correct program never passes:
  - `mvfxCreateEffectFromBytes` counts nothing for a file refused for its contents, including what the file asks of the asset table's grids and meshes (a grid of the wrong shape, a mesh without the shape's mode or without a hull).
  - `mvfxCreateEffectFromBytes` counts one for each invalid argument of the program's own: NULL bytes with a size, a negative size, and a NULL or invalid asset table.
  - `mvfxCreateEffect` and the hull queries count nothing for a mesh with no hull, since its vertices are a model's data.
  - A program that asserts the count stays at zero now fails only on its own mistakes, never on a bad file or model.

## [0.0.1](https://github.com/Rawframe-Project/maul-vfx/releases/tag/v0.0.1) (2026-10-23)

The first release: visual effects simulated on the CPU with the same
bits on every platform and thread count, handed to any renderer as
data, and an optional GPU part that runs them through Maul RHI.

### Added

- Contexts that take the program's allocator, task hooks and limits;
  effects compiled once from defs; instances that play them at a
  place, with a seed, a quality level and an off-screen policy; steps
  in ticks of 2^-20 seconds whose results do not depend on how time
  is split.
- Emission by rate and rate curve, bursts, distance travelled, other
  emitters' events and the program's own requests, from points,
  lines, circles, spheres, hemispheres, boxes, cones and meshes.
- Motion integrated exactly under gravity and drag; wind, attractors,
  vortices, curl-noise turbulence (analytic or baked into a grid),
  vector fields and a gas's velocity; velocity modules, values over
  life, kill rules, custom attributes, instance parameters and the
  program's own modules.
- Collision with planes, spheres, boxes, heightfields and distance
  grids along each step's whole path, with the program's scene through
  queries it answers, and with the camera's depth image.
- Neighbor grids, flocking and steering, pair forces, contacts and
  plexus links; ropes, chains and cloth by XPBD that pin, tear, take
  the wind and keep off themselves; rigid spheres, capsules, boxes and
  convex hulls that tumble, stack and sleep.
- Smoke and fire on grids, liquids by position-based fluids or APIC,
  surfaces of particles meshed by marching cubes, and water surfaces
  of waves or shallow water that particles float on, push and pour
  into.
- Output in the program's own layouts: particle records sorted
  stably, quads, ribbons, tubes, beams, plexus strips, lights, sheet
  meshes, surface meshes, gas and water fields and samples, bounds and
  draw order.
- Events, sub-emitters, quality levels and a particle budget.
- Effect files, read as hostile input with the offset of any fault,
  and a JSON form for diffs and authoring (`tools/effect_json.py`).
- The GPU part, `maul-vfx-rhi`: planned instances simulated in WGSL
  kernels on Vulkan, Direct3D 12, Metal and WebGPU through Maul RHI,
  equal to the CPU path in every count and within stated tolerances
  in its floats, with every output written on the device.
- Support for Linux (x86-64 and arm64), macOS, Windows and the web.
