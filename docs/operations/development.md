# Development

Setting up a machine to build and test Maul VFX, and regenerating what is generated.

## Toolchains

| Target | Needs |
|---|---|
| Linux | CMake 3.25, Ninja, GCC 14 and Clang 20 (`gcc-14`, `clang-20`), `clang-tidy-20`, clang-format 22.1.5 (`pip install clang-format==22.1.5`); for the GPU part's suites, lavapipe (`mesa-vulkan-drivers`) and the Vulkan validation layers. |
| Windows | Visual Studio with "C++ Clang tools for Windows" (`clang-cl`). |
| macOS | Xcode's Apple Clang. |
| The web | Emscripten 7.0.1, the version CI pins in `ci.yml` (`EMSDK` set, as `emsdk activate` does), and Node. |

The organization's CI image has everything the Linux cells need. In the workspace, run full checks, large builds and fuzzing through `$RAWFRAME_ROOT/tools/heavy.sh`.

## Building

Every CI cell is a preset of `CMakePresets.json`, built in `out/<preset>`:

```sh
cmake --preset linux-clang-20-asan
cmake --build --preset linux-clang-20-asan
ctest --preset linux-clang-20-asan
ctest --preset linux-clang-20-asan -L effect   # one suite, by its label
```

A plain build works too:

```sh
cmake -B build -G Ninja -DCMAKE_C_COMPILER=clang-20
cmake --build build
ctest --test-dir build
```

The options a developer uses besides the user's: `MAUL_VFX_WERROR`, `MAUL_VFX_SANITIZE` (AddressSanitizer and UBSan), `MAUL_VFX_TSAN`, `MAUL_VFX_COVERAGE`, `MAUL_VFX_FUZZ` (the libFuzzer targets, Clang only), `MAUL_VFX_RHI` (the GPU part, which fetches Maul RHI at configure time unless it is installed) and `MAUL_VFX_DIFFERENTIAL` (the Effekseer differential, which fetches Effekseer).

## Benchmarks

`bench/bench_particles.c` times the library's hot paths on one core with fixed inputs and prints each against its target; `bench/bench_threads.c` the scaling over a host's threads; `bench/bench_gpu.c` the GPU part's step. They build with the library (`MAUL_VFX_BUILD_BENCH`), as `out/<preset>/maul-vfx_bench_particles` and its siblings; a Release preset gives the figures [performance.md](../internals/performance.md) records.

## The Effekseer differential

`tools/effekseer_differential.cc` runs the benchmarks' sprite emitter on the library, on Effekseer's CPU runtime and on a plain loop, each writing the same records, checks each, and prints their instructions and time a particle ([performance.md](../internals/performance.md)). The `linux-differential` preset builds it, fetching Effekseer at the commit `CMakeLists.txt` pins; no CI cell builds it, `tools/check.sh full` does:

```sh
cmake --preset linux-differential
cmake --build --preset linux-differential
out/linux-differential/effekseer_differential      # all three sides
out/linux-differential/effekseer_differential 1    # Effekseer alone
```

A side's argument (0 the library, 1 Effekseer, 2 the plain loop) runs it alone, for a profiler or `perf stat`.

## The GPU differential

`tools/gpu_differential.cc` runs the same emitter on the GPU part and on Effekseer's GPU particles through its Direct3D 11 renderer, at 1,000, 100,000 and 1,000,000 particles, and prints each side's fastest frame and Effekseer's GPU times of compute and drawing ([performance.md](../internals/performance.md#the-gpu-part)). It is built on Windows when both `MAUL_VFX_DIFFERENTIAL` and `MAUL_VFX_RHI` are on, with Effekseer's renderer compiled from the same archive and its committed shaders; from a Visual Studio developer shell:

```sh
cmake -B out/win-gpu -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Release -DMAUL_VFX_RHI=ON -DMAUL_VFX_DIFFERENTIAL=ON -DMAUL_VFX_BUILD_TESTS=OFF
cmake --build out/win-gpu --target gpu_differential
out/win-gpu/gpu_differential
```

Both sides take the fastest hardware adapter (Maul RHI's high-performance preference, DXGI's), and refuse software ones. No CI cell builds or runs it.

## The GPU part's tests

The GPU part's suites need a device. Those that run on Maul RHI's test driver (`rhi_object`, `rhi_uploads`, `rhi_host_calls`, `rhi_mesh_image`) need none, and the `linux-rhi` preset runs them, with the GPU sample (`sample_gpu`) on lavapipe as a smoke test. Those that compare a planned instance with the CPU path on a real device carry the `integration` and `nightly` labels and run in the `linux-rhi-lavapipe` presets, which the nightly check runs:

```sh
cmake --preset linux-rhi-lavapipe
cmake --build --preset linux-rhi-lavapipe
"$RAWFRAME_ROOT/tools/heavy.sh" ctest --preset linux-rhi-lavapipe -R rhi_events
```

A device suite and the GPU sample exit 77 and count as skipped when the adapter search succeeds and finds no adapter, unless `MVFX_RHI_REQUIRED` is set; a failed search, device or GPU object fails them. Those presets set it, to `vulkan`, or `d3d12` in the `windows-rhi-d3d12` preset, and a run on a Mac may set it to `metal`; the device suites and the sample then also refuse an adapter of another driver, and any other value fails them before the search. On D3D12 only `rhi_kernels` runs: WARP, the runners' D3D12 adapter, faults compiling the simulation's kernels ([#65](https://github.com/Rawframe-Project/maul-vfx/issues/65)). The first frame of a run compiles every kernel it dispatches: minutes on lavapipe with an empty shader cache, a fraction of a second with a warm one. lavapipe keys its cache on the CPU, its count included, so pinning a run to other cores (`taskset`) starts it cold.

Every suite that compares the two paths prints its longest frame, from the submit to its end on the device, and fails at 2 seconds (`LONGEST_FRAME` in `test/rhi_harness.c`). Windows resets the graphics driver when a dispatch holds the card for too long, and with it every program there ([#441](https://github.com/Rawframe-Project/maul-vfx/issues/441)). On a card no frame is left out. A software adapter has 3 seconds and compiles a kernel in the frame that first dispatches it, so a scene with a longer frame is run there once more and that run counts; a frame outside `Compare` that compiles says so with `LongFrames`. A new scene that comes near the bound shows a kernel that does too much in one dispatch: cut the work, not the scene.

`MVFX_RHI_ADAPTER` names the card the device suites take: the first whose name holds the text (`MVFX_RHI_ADAPTER=Radeon`). Set it on a machine with several cards. With none of that name the suites fail, whichever cards there are. `bench_gpu` follows it too. The GPU sample does not: it takes the first card, as a small program would, so leave it out of a run that has to spare that card (`ctest -E sample_gpu`).

`MVFX_RHI_PIPELINE_CACHE` names a file the suites keep the driver's compiled pipelines in from one to the next. NVIDIA's Vulkan driver compiles the kernels anew in every process, some five minutes on one core, so set it when running the suites on such a card, one at a time (`-j 1`: each compiling process takes gigabytes).

## Generated files

| Files | Generator | Inputs | In CI |
|---|---|---|---|
| `src/file_fields.c`, `src/file_tags.h`, `test/file_pins.h`, `test/file_layout.h` | `python3 tools/gen_file.py` | the public headers and `tools/file-tags.txt` | checked with `--check`; `test_file_defaults` checks the pinned defaults against the default functions |
| `src/marching_table.c`, `rhi/src/marching_words.c` and `.h`, `rhi/kernels/shared/marching_words.wgsl` | `python3 tools/gen_marching_cubes.py` | none; the cases are derived | checked with `--check` |
| `rhi/kernels/*.container`, `test/kernels/*.container` | `python3 tools/gen_kernels.py <maul-rhi tree>` | the WGSL sources and JSON bindings beside them | committed; `--check` checks the WGSL they carry |
| `test/fixtures/*.mvfx` | `python3 tools/effect_json.py --write test/fixtures` | the JSON forms beside them | checked with `--check`, and against the library's own writing |
| `test/rhi_pair_budgets.h` | `python3 tools/pair_budgets.py --write`, after building `linux-rhi-lavapipe`, through the heavy-job limiter | `rhi_pairs` run as it is and with the CPU path's adopted places moved by k 2^-20 (`MVFX_RHI_PERTURB`) | committed; run again when the kernels' or the core's arithmetic changes, since rigid bodies meeting each other part chaotically |
| `test/corpus/*.tar.gz` | minimized from local fuzzing runs | | seeds only |

`tools/math_constants.py` derives the constants of `src/elementary.c`, and `tools/hash_vectors.py` the reference values `test/test_random.c` checks; both print what the source holds, for review. `hash_evenness`, built with the tests from `tools/hash_evenness.c`, holds the hash to the inputs the library gives it; run it by hand after any change to `src/random.h`, about two minutes, and put what it prints into [determinism.md](../internals/determinism.md).

Run a generator again whenever its inputs change, and commit what it writes. [kernels.md](kernels.md) covers the kernel containers, which need tools CI does not have.

## Family files

Every file that also exists under `maul/files/` in the organization's `.github` repository, and the renamed ones its `maul/libraries.txt` names for this library, is synced from there. Take a new family revision with

```sh
python3 ../../.github/maul/family_sync.py --write maul-vfx
python3 ../../.github/maul/family_sync.py --check maul-vfx
```

in a pull request of its own.
