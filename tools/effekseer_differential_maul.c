// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "bench_sprite.h"
#include "effekseer_differential.h"

#include "maul-vfx/context.h"
#include "maul-vfx/effect.h"
#include "maul-vfx/instance.h"
#include "maul-vfx/output.h"

#include <stdlib.h>

struct DiffLibrary
{
    mvfxContext* context;
    mvfxInstanceId instance;
    mvfxLayoutId layout;
    DiffRecord* records;
    int32_t capacity;
};

DiffLibrary* DiffLibraryOpen(int32_t capacity, float rate, bool grounded, float ground,
                             DiffRecord* records)
{
    DiffLibrary* library = calloc(1, sizeof *library);
    if (library == NULL)
    {
        return NULL;
    }
    library->records = records;
    library->capacity = capacity;
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    if (mvfxCreateContext(&contextDef, &library->context) != mvfx_success)
    {
        free(library);
        return NULL;
    }
    const mvfxCollider floor = {.kind = mvfx_colliderPlane,
                                .center = {0, ground, 0},
                                .normal = {0, 1, 0},
                                .rotation = {0, 0, 0, 1}};
    mvfxEmitterDef emitter = Sprite(capacity, rate);
    if (grounded)
    {
        emitter.colliders = &floor;
        emitter.colliderCount = 1;
        emitter.collision.enable = true;
        emitter.collision.restitution = 0.5f;
    }
    mvfxEffectDef def = mvfxDefaultEffectDef();
    def.emitters = &emitter;
    def.emitterCount = 1;
    mvfxEffectId effect = {0};
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    static const mvfxLayoutField fields[4] = {
        {.field = mvfx_recordPosition, .format = mvfx_formatFloat32, .components = 3, .offset = 0},
        {.field = mvfx_recordSize, .format = mvfx_formatFloat32, .components = 1, .offset = 12},
        {.field = mvfx_recordColor, .format = mvfx_formatUnorm8, .components = 4, .offset = 16},
        {.field = mvfx_recordAngle, .format = mvfx_formatFloat32, .components = 1, .offset = 20},
    };
    mvfxLayoutDef layoutDef = mvfxDefaultLayoutDef();
    layoutDef.fields = fields;
    layoutDef.fieldCount = 4;
    layoutDef.stride = (int32_t)sizeof(DiffRecord);
    bool made = mvfxCreateEffect(library->context, &def, &effect, NULL) == mvfx_success;
    instanceDef.effect = effect;
    instanceDef.seed = 7u;
    made = made &&
           mvfxCreateInstance(library->context, &instanceDef, &library->instance) == mvfx_success &&
           mvfxCreateLayout(library->context, &layoutDef, &library->layout) == mvfx_success;
    if (!made)
    {
        DiffLibraryClose(library);
        return NULL;
    }
    return library;
}

int32_t DiffLibraryStep(DiffLibrary* library, bool write)
{
    if (mvfxContext_StepTicks(library->context, MVFX_TICKS_PER_SECOND / 60) != mvfx_success)
    {
        return -1;
    }
    if (!write)
    {
        return 0;
    }
    // The benchmarks' view; the emitter sorts nothing, so it needs no
    // scratch.
    static const mvfxView view = {.eye = {0, 1, 8}, .forward = {0, 0, -1}, .up = {0, 1, 0}};
    int64_t written = 0;
    if (mvfxInstance_WriteParticles(library->context, library->instance, 0, library->layout, &view,
                                    NULL, 0, library->records, library->capacity,
                                    &written) != mvfx_success)
    {
        return -1;
    }
    return (int32_t)written;
}

int32_t DiffLibraryAlive(const DiffLibrary* library)
{
    mvfxEmitterStats stats = {0};
    return mvfxInstance_GetEmitterStats(library->context, library->instance, 0, &stats) ==
                   mvfx_success
               ? stats.live
               : 0;
}

void DiffLibraryClose(DiffLibrary* library)
{
    if (library != NULL)
    {
        mvfxDestroyContext(library->context);
        free(library);
    }
}
