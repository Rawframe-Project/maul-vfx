# Maul VFX

A C library that simulates visual effects (particles, ribbons, ropes, cloth, gases, liquids) and hands a renderer what to draw as data. The optional `maul-vfx-rhi` in `rhi/` runs planned effects on a GPU through Maul RHI. [overview.md](docs/internals/overview.md) explains how the parts fit, and [maul-conventions.md](docs/internals/maul-conventions.md) has the Maul family's rules. Tests, documentation and pull requests follow the [repository standard](https://github.com/Rawframe-Project/.github/blob/main/docs/repository-standard.md).

It never compromises on:

1. **The same bits everywhere.** The CPU path gives the same bits for the same steps on every platform, compiler and thread count; what another length of the steps changes is in [determinism.md](docs/internals/determinism.md).
2. **No allocation after creation.** What a capacity refuses is counted, never dropped silently.
3. **Threads are the host's,** and the split never changes a result.
4. **Hostile input.** Effect files and arguments are refused with a status in every build.
5. **The GPU part decides nothing.** It executes the CPU path's plans: integers equal, floats within stated tolerances.

## Commands

```sh
tools/check.sh quick            # what the pre-push hook runs; builds nothing
tools/check.sh changed          # adds clang-tidy on the changed sources and the asan preset
tools/check.sh pr               # the Linux part of the pull request check; full goes further
tools/check.sh extended         # adds the GPU part's suites on lavapipe (up to 2 hours)
cmake --preset linux-clang-20-asan && cmake --build --preset linux-clang-20-asan
ctest --preset linux-clang-20-asan -L effect                   # one suite, by label
out/linux-clang-20/test_golden --print                         # the golden hashes this build computes
python3 tools/gen_file.py       # after changing a def struct or tools/file-tags.txt
```

CI is the full check: before a push, run the tests the change reaches, not a whole tier.

## What to know before a change

- **lavapipe** compiles every kernel of a suite's first frame for minutes when the shader cache is cold. Do not read that as a hang, and run one GPU suite at a time.
- **The effect file.** A def struct's fields are the file's fields. Changing one means `tools/gen_file.py`, the fixtures (`tools/effect_json.py --write test/fixtures`) and a higher `MVFX_FILE_VERSION`.
- **Kernels.** The `.container` files are committed WGSL compiled where naga, SPIRV-Cross and DXC are installed; edit the `.wgsl` and rebuild ([kernels.md](docs/operations/kernels.md)).
- **Determinism.** Random numbers come from a seed, a salt, a serial and a counter, never from state that follows draw order. A parallel item writes only its own slots, and solver passes are gathers.
- **Time** is ticks of 2^-20 seconds. A def's times are rounded once, when its effect is made.
- **Host code calling back in** may only read. A function that changes a context refuses it with `mvfx_errorBusy` and is listed in `test/test_host_calls.c` or `test/test_rhi_host_calls.c`.
- **Refusals name their field:** a new check of an effect def records its field through `src/field_path.h`.
- **`MAUL_VFX_RHI=ON`** fetches Maul RHI at configure time, pinned in `cmake/Rhi.cmake`, unless it is installed.
- **Shared family files.** A file that also exists under `maul/files/` in the organization's `.github` repository, or that `maul/libraries.txt` there names for this library, is synced from it. Change it there first.

## Testing

- `test/test_golden.c` pins the results: a handful of scenes, not one per module. A change meant to move them updates it and says so in the body; [release.md](docs/operations/release.md) says which release may carry it.
- Parallel work keeps `test/test_twins.c` equal. The GPU part is compared with the CPU path through `test/rhi_harness.c`, not with numbers of its own.

## Pull requests

Scopes: `api`, `base`, `step`, `spawn`, `forces`, `collide`, `modules`, `events`, `effect`, `file`, `interaction`, `gas`, `water`, `output`, `ribbon`, `math`, `gpu`, `kernels`, `samples`, `bench`, `tools`, `build`, `family`.

A change to results, the effect file or the GPU part's tolerances says so in its body.
