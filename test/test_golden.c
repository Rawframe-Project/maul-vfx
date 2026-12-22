// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The scene's state hashed after every step against values committed here
// (the same bits on every platform, docs/internals/determinism.md). CI runs
// it on every platform of its matrix; one hash differing anywhere fails. A
// change meant to change results updates the values and says so in the
// changelog. Run it with --print to print the values this build computes.
// The scene runs twice: its effects created from their defs, then through
// effect files, each def written, read and written again to the same bytes,
// and created from them, to the same values. With --seeds <dir> it writes
// those files there, as the effect file fuzz target's first seeds.

// Before every include: the C library's fopen without MSVC's warning.
#define _CRT_SECURE_NO_WARNINGS

#include "vfx_scene_run.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint64_t s_golden[SCENE_STEP_COUNT] = {
    0x5109DEE8E6224581u, 0x864C6FD86F05F356u, 0x7986596D6E91243Cu, 0x727759E359A3F000u,
    0x7EAD28A27F94EB5Cu, 0x52E832B7399E3846u, 0x9A973342E9FF9DCFu, 0x04A5AC5AA009D020u,
    0x839D181D25BE5E07u, 0xF68BB36ED0113445u, 0xAA3900C08EC6C541u, 0x7551A41A4E43843Au,
    0xCEC8C5D2D952B441u, 0xDD27ACD792B20E80u, 0xB2DD43F5A47F17F7u, 0x99C7747238EF9DC6u,
    0x1BDECE522376887Au, 0x9491530200BF18F6u, 0x6EB7B0868AF70DE4u, 0xAB7894F0379762BFu};

// Bytes of memory aligned to 16, by hand, freed through the block.
static void* Aligned(int64_t bytes, void** block)
{
    *block = malloc((size_t)bytes + 16);
    CHECK(*block != NULL, "memory");
    return (void*)(((uintptr_t)*block + 15) & ~(uintptr_t)15);
}

// A def written as a file, its size in size.
static uint8_t* Written(const mvfxEffectDef* def, int64_t* size)
{
    mvfxFileResult measured =
        mvfxWriteEffect(def, s_sceneAssets, s_sceneAssetCount, NULL, 0, size, NULL);
    CHECK(measured.result == mvfx_errorCapacity && *size > 0, "the file measured");
    uint8_t* bytes = malloc((size_t)*size);
    CHECK(bytes != NULL, "file memory");
    int64_t written = 0;
    mvfxFileResult result =
        mvfxWriteEffect(def, s_sceneAssets, s_sceneAssetCount, bytes, *size, &written, NULL);
    CHECK(result.result == mvfx_success && written == *size, "the file written");
    return bytes;
}

// Creates an effect through a file: the def written, read and written
// again to the same bytes, then created from them.
// Where --seeds writes the files, and how many it has written.
static const char* s_seedDir;
static int32_t s_seedCount;

static void WriteSeed(const uint8_t* bytes, int64_t size)
{
    char path[4096];
    int length = snprintf(path, sizeof path, "%s/scene-%d.mvfx", s_seedDir, (int)s_seedCount++);
    CHECK(length > 0 && (size_t)length < sizeof path, "the seed's path");
    FILE* file = fopen(path, "wb");
    CHECK(file != NULL, "the seed opened");
    if (file != NULL)
    {
        CHECK(fwrite(bytes, 1, (size_t)size, file) == (size_t)size, "the seed written");
        CHECK(fclose(file) == 0, "the seed closed");
    }
}

static mvfxResult ThroughFile(mvfxContext* context, const mvfxEffectDef* def,
                              mvfxEffectId* effectOut)
{
    int64_t size = 0;
    uint8_t* bytes = Written(def, &size);
    if (s_seedDir != NULL)
    {
        WriteSeed(bytes, size);
    }
    int64_t needed = 0;
    mvfxEffectDef read;
    mvfxFileResult result = mvfxReadEffect(bytes, size, s_sceneAssets, s_sceneAssetCount, NULL, 0,
                                           &needed, &read, NULL);
    CHECK(result.result == mvfx_errorCapacity && needed > 0, "the def measured");
    void* block = NULL;
    void* memory = Aligned(needed, &block);
    result = mvfxReadEffect(bytes, size, s_sceneAssets, s_sceneAssetCount, memory, needed, &needed,
                            &read, NULL);
    CHECK(result.result == mvfx_success, "the file read");
    int64_t again = 0;
    uint8_t* rewritten = Written(&read, &again);
    CHECK(again == size && memcmp(bytes, rewritten, (size_t)size) == 0,
          "the def read writes the same bytes");
    result = mvfxCreateEffectFromBytes(context, bytes, size, s_sceneAssets, s_sceneAssetCount,
                                       effectOut, NULL);
    free(rewritten);
    free(block);
    free(bytes);
    return result.result;
}

// Expects no body of the scene to have met more bodies than the cap lets
// it: the scene's pairs are those of an uncapped search.
static void ExpectUncapped(mvfxContext* context)
{
    const Scene* scene = SceneOf(context);
    for (int32_t i = 0; i < scene->count; ++i)
    {
        for (int32_t e = 0; e < scene->instances[i].emitterCount; ++e)
        {
            mvfxEmitterStats stats;
            CHECK(mvfxInstance_GetEmitterStats(context, scene->instances[i].id, e, &stats) ==
                          mvfx_success &&
                      stats.rigidCandidateCappedBodyCount == 0,
                  "no body past the candidates' cap");
        }
    }
}

static void RunScene(bool print)
{
    mvfxContextDef def = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&def, &context) == mvfx_success, "context");
    BuildScene(context);
    for (int32_t step = 0; step < SCENE_STEP_COUNT; ++step)
    {
        MoveScene(context, step);
        CHECK(mvfxContext_StepTicks(context, s_sceneSteps[step]) == mvfx_success, "step");
        uint64_t hash = HashScene(context);
        if (print)
        {
            printf("    0x%016" PRIX64 "u,\n", hash);
        }
        CHECK(hash == s_golden[step], "the state matches the committed hash");
    }
    ExpectUncapped(context);
    mvfxDestroyContext(context);
}

int main(int argc, char** argv)
{
    s_seedDir = argc > 2 && strcmp(argv[1], "--seeds") == 0 ? argv[2] : NULL;
    RunScene(argc > 1 && strcmp(argv[1], "--print") == 0);
    s_sceneCreate = ThroughFile;
    RunScene(false);
    return s_failures == 0 ? 0 : 1;
}
