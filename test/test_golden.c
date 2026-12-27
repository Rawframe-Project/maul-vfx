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
    0xF7EB4E8E2A403603u, 0x082537676B4F8238u, 0xDFC3A4EEDB9FDBF8u, 0x8A4FAB4B36961BF1u,
    0xC163894DCC5B03CDu, 0x499E5B9B80DAFD0Eu, 0xEBBDEC19F8C22CFDu, 0x5194F22E5FCE7E14u,
    0x398509078DB0C128u, 0xE260C7230E2C5840u, 0xD9B64FA47CAF6AEAu, 0x7CC24048A5CD90E5u,
    0xA5305B23F6A5E683u, 0x4278300E449B800Eu, 0xC3ACE9B636802121u, 0x21406B1A77C89849u,
    0xC66A7F5720BB86DAu, 0x15D0A35570179809u, 0x345640317C363C7Fu, 0x8D7F357D0BFF3669u};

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
