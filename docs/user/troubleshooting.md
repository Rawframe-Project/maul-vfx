# Troubleshooting

## A call that fails

Every fallible call says why it failed:

| Result | Meaning |
|---|---|
| `mvfx_errorInvalid` | An argument the call can never take: a null pointer, NaN or an infinity, a value out of a range its documentation gives with no named constant, a def not made by its default function. It also counts one misuse on the context. A def an effect file holds that the library refuses, for what it asks of the program's assets, counts none: a file is untrusted data. |
| `mvfx_errorCapacity` | Room is too small: a buffer the program gave (the call reports the size it needs), a table of the context's def (too many effects, instances, layouts, grids or meshes at once), or the allocator. From the GPU part also a full budget of the device, or memory of the card or the PC that ran out ([when a pipeline fails](gpu.md)). |
| `mvfx_errorStale` | An id whose object was destroyed. |
| `mvfx_errorUnsupported` | The object was made without what the call needs: a planned instance's fields, which its simulation holds; a plan of an instance that is not planned; an effect the GPU part does not run yet. |
| `mvfx_errorPlatform` | A driver refused: the GPU part's device would not make a kernel's shader or pipeline, or a simulation's buffer, for a reason Maul RHI shares no other status for. |
| `mvfx_errorState` | The call is not allowed now, and another call changes that: a planned instance's plans split into steps, a GPU frame not open, a device not ready yet. |
| `mvfx_errorVersion` | The program was built against headers of another release, or a file is of another format version or holds a section or a field this version does not know, which only a later one writes. The offset names the version or the tag. |
| `mvfx_errorFormat` | An effect file's bytes are malformed: a magic, size or hash that does not match, a section or a field out of place or of the wrong length, padding that is not zero, a count past its cap, a def the def validator refuses. The offset names the first byte at fault. |
| `mvfx_errorLimit` | An argument, or a def's field, passes a fixed bound of the library, a named constant (`MVFX_MAX_*`, `MVFX_MIN_*`): more emitters than `MVFX_MAX_EMITTERS`, a size past `MVFX_MAX_EXTENT`, a hull past `MVFX_MAX_HULL_VERTICES` or `MVFX_MAX_HULL_COUNT` vertices, a frame's GPU passes past their `MVFX_GPU_*` count. A def past one counts no misuse; a direct argument past one counts one. When a def fails several checks, the first decides which of the two it answers. |
| `mvfx_errorBusy` | The object is in use: an effect an instance plays, a grid or mesh an effect holds, or a call from the allocator, a task hook or a host module that would change the context while it runs them. The GPU part answers it too when its device refuses a call from inside the device's own allocator. |
| `mvfx_errorMissing` | A name or object the call needs is not in the table it was given, such as an asset of an effect file. |

`mvfxGetResultName` names any result for a log. `mvfxContext_GetMisuse` counts the calls refused as invalid since the context was made: a program can assert in its own tests that it stays at zero, and log it in a release build.

Each function's documentation in its header lists the results it returns and what each means there.

## An effect that is refused

`mvfxCreateEffect` checks every field of the def and its parts, with the ranges each header states; a refused def answers `mvfx_errorLimit` for a field past a named bound, `mvfx_errorInvalid` for any other (`mvfx_errorFormat` when it comes from a file, whatever the check). Given an `mvfxEffectRefusal`, it also says which field it refused, and `mvfxGetEffectFieldPath` writes that field's path as text:

```c
mvfxContextDef contextDef = mvfxDefaultContextDef();
mvfxContext* context = NULL;
if (mvfxCreateContext(&contextDef, &context) != mvfx_success)
{
    return false;
}
mvfxEmitterDef emitters[2] = {mvfxDefaultEmitterDef(), mvfxDefaultEmitterDef()};
emitters[1].lifetime.range.min = 0.0f;
mvfxEffectDef def = mvfxDefaultEffectDef();
def.emitters = emitters;
def.emitterCount = 2;

// Refused, with the field at fault and its path as text.
mvfxEffectId effect = {0};
mvfxEffectRefusal refusal;
char path[64];
int64_t length = 0;
bool named = mvfxCreateEffect(context, &def, &effect, &refusal) == mvfx_errorInvalid &&
             mvfxGetEffectFieldPath(&refusal, path, sizeof path, &length) == mvfx_success &&
             refusal.emitter == 1 && length == 30 &&
             memcmp(path, "emitters[1].lifetime.range.min", 30) == 0;
mvfxDestroyContext(context);
return named;
```

The path is the field's tags in the effect file ([tools/file-tags.txt](../../tools/file-tags.txt)) from `mvfxEffectDef` down, with the item of each array it steps into, and `emitter`, `gas` and `water` name the part it is in. Tags never change their meaning, so a tool may keep a refusal and name its field in a later release. A rule between two fields names the one whose header comment states it; a reference to another emitter, gas or water surface names the field that refers. A refusal of the def as a whole (its cookie, no parts at all) or of no field (a NULL argument, the context's effects all in use, the allocator) has an empty path. `mvfxWriteEffect` names the same field as `mvfxCreateEffect`, and the field that refers to an object its asset table lacks.

An effect file refused by `mvfxReadEffect` or `mvfxCreateEffectFromBytes` comes with the offset of the first byte at fault and, inside the effect's fields, the field's path too: for a def the checks refuse, the offset of that field's tag, or of the nearest struct or item holding it that the file has when the file leaves the field out as its default. `tools/effect_json.py to-json` shows a file whole, and refuses a damaged one, a hash that does not match included.

## Particles that are missing

`mvfxInstance_GetEmitterStats` tells what happened to them:

- **`birthsDropped` above zero:** births past the emitter's capacity. Raise `capacity`, or lower the rate or the lifetime.
- **`killCount`:** kill rules, killing colliders, an attractor's kill radius or a host module ended them.
- **`valueKillCount`:** a host module left them with a value that is not finite or is past its cap ([effects](effects.md#host-modules)).
- **`owed` but not `live`:** they were born and died within a step, which a very short lifetime does.
- **A lower quality level:** the context's particle budget lowered the instance's quality (`mvfxInstance_GetQuality`), which scales capacities and rates and may leave emitters out.
- **`status`:** an emitter that has stopped (its loops ended, or the instance was stopped) spawns no more.

The other counts (`eventsDropped`, `queriesDropped`, `cappedNeighborQueryCount`, `contactCappedParticleCount`, `linksDropped` and the rest) each name the capacity that dropped work.

## Results that differ

The same effects, seeds, inputs and steps give the same bits everywhere. When two runs differ, one of these differs between them:

- **Seeds.** An instance with seed 0 takes its seed from the order the context created its instances.
- **Inputs between steps:** transforms, parameters, the program's spawns, colliders, scene answers, depth images, grids and meshes, and when they were set. How often an instance is moved changes where births along its way fall.
- **The steps:** their sequence in ticks. A span stepped in different pieces has the same births and lifetimes, but particles may go elsewhere: whatever is asked once a step, such as a turbulence, a speed limit or a contact with a curved surface, depends on its length.
- **Host modules,** whose determinism is the program's to keep; `mvfxDrawModuleRandom` gives each module a stream that is deterministic.
- **The library's version.** Before 1.0.0 any release may change results. From 1.0.0 a patch release never does; a minor release may, and its changelog says which effects' results change.

A thread's floating-point setting is not among them: a program may run its threads with flush-to-zero or another rounding mode, and every call that computes sets the library's own and gives the thread its setting back. The allocator and the task hooks run in the thread's setting; host modules run in the library's.

The GPU part matches the CPU path in its integer outputs and within stated tolerances in its floats, not to the bit; see [the GPU part](gpu.md#what-matches-the-cpu-path).

## A step that is slow

- **Capacities.** An emitter's cost follows its live particles, and its memory follows its capacity. Keep capacities near what an effect needs.
- **Task hooks.** A context without them steps every instance on the calling thread; with them, instances step in parallel, and gases and water surfaces spread their cells over tasks.
- **Unseen instances.** Throttle or pause them (`mvfxInstance_SetOffscreen`).
- **Quality levels and the budget** bound the particles a context holds.
- **Turbulence** baked into a grid with `mvfxBakeCurlNoise` costs a grid read a particle instead of three noise gradients.
- **Neighbors** cost a grid build a step and a query a particle; a smaller radius and `maxNeighbors` bound them.
- **Gases** cost their cell count times their substeps; a 2D gas or coarser cells cost far less.
