// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Random numbers where a host meets them: mvfxDrawModuleRandom's words
// against the hash written out again from its description, which is itself
// checked against the vectors tools/hash_vectors.py prints, over many
// serials, streams and steps; and the uniform values a range draws for
// each particle, read from its record: multiples of 2^-24 below 1, with
// the mean, the variance and the bins of a uniform distribution.

#define PEEK_MOST 65536

#include "particles.h"
#include "test_harness.h"

#include "maul-vfx/instance.h"

#include <math.h>
#include <string.h>

typedef struct Words
{
    uint32_t of[4];
} Words;

// The hash as docs/internals/determinism.md describes it: a constant added
// to each word, four rounds (the high half folded into the low, a multiply,
// and each word added to the next around the ring) and a last fold.
static Words HashAgain(Words v)
{
    static const uint32_t added[4] = {0x9E3779B9u, 0x7F4A7C15u, 0xF39CC060u, 0x5CEDC834u};
    for (int32_t i = 0; i < 4; ++i)
    {
        v.of[i] += added[i];
    }
    for (int32_t step = 0; step < 16; ++step)
    {
        if (step % 4 == 0)
        {
            for (int32_t i = 0; i < 4; ++i)
            {
                v.of[i] = (v.of[i] ^ v.of[i] >> 16u) * 0x1082276Bu;
            }
        }
        v.of[step % 4] += v.of[(step + 3) % 4];
    }
    for (int32_t i = 0; i < 4; ++i)
    {
        v.of[i] ^= v.of[i] >> 15u;
    }
    return v;
}

// Inputs and outputs printed by tools/hash_vectors.py.
static const struct
{
    Words input;
    Words output;
} s_vectors[] = {
    {{{0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u}},
     {{0x9EB557D6u, 0x379BC92Au, 0xA8DDB50Du, 0x581638F8u}}},
    {{{0x00000001u, 0x00000002u, 0x00000003u, 0x00000004u}},
     {{0xDE7299D8u, 0x6420E79Cu, 0x16FC9EC8u, 0x102302FBu}}},
    {{{0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu}},
     {{0xE9AD4A4Au, 0x2C4BA458u, 0x82A90EACu, 0x74CA973Au}}},
    {{{0x12345678u, 0x9ABCDEF0u, 0x0F1E2D3Cu, 0x4B5A6978u}},
     {{0xCF551AF7u, 0xD3B47203u, 0xE8D0654Bu, 0xB81B2633u}}},
    {{{0x0000002Au, 0x00000007u, 0x000F4240u, 0x00000003u}},
     {{0x259E69A8u, 0x0D5B69A5u, 0x230FD035u, 0x79E04D11u}}},
    {{{0x80000000u, 0x00000001u, 0x7FFFFFFFu, 0xDEADBEEFu}},
     {{0x34A90E07u, 0xBBEF8119u, 0x5D135E1Au, 0xE1BBF8A0u}}},
};

static void TestTheHashGivesTheVectors(void)
{
    bool same = true;
    for (size_t i = 0; i < sizeof s_vectors / sizeof s_vectors[0]; ++i)
    {
        Words out = HashAgain(s_vectors[i].input);
        same = same && memcmp(&out, &s_vectors[i].output, sizeof out) == 0;
    }
    CHECK(same, "the hash gives the vectors");
}

// What the module saw: its calls, the words that differed from the
// hash's, the seeds it was given and whether every input bit reached
// every output word.
typedef struct Seen
{
    int32_t calls;
    int32_t differing;
    uint32_t seeds[2];
    int32_t unmoved;
} Seen;

// Draws for serials and streams whose bits span every position, at this
// step's end tick, and compares each with the hash of the
// module's seed, the serial, the stream and the tick.
static void Draw(const mvfxModuleCall* call, void* user)
{
    Seen* seen = user;
    seen->seeds[seen->calls % 2] = call->seed;
    seen->calls += 1;
    for (uint32_t k = 0; k < 64; ++k)
    {
        uint32_t serial = k < 32 ? 1u << k : (k - 32u) * 0x9E3779B9u;
        uint32_t stream = k < 32 ? ~(1u << k) : k;
        uint32_t out[4] = {0};
        mvfxDrawModuleRandom(call, serial, stream, out);
        Words want = HashAgain((Words){{call->seed, serial, stream, (uint32_t)call->endTick}});
        seen->differing += memcmp(out, want.of, sizeof out) != 0 ? 1 : 0;
        // One bit of the serial, then of the stream, changes every word.
        uint32_t moved[4] = {0};
        mvfxDrawModuleRandom(call, serial ^ 1u, stream, moved);
        uint32_t streamed[4] = {0};
        mvfxDrawModuleRandom(call, serial, stream ^ 1u, streamed);
        for (int32_t c = 0; c < 4; ++c)
        {
            seen->unmoved += moved[c] == out[c] || streamed[c] == out[c] ? 1 : 0;
        }
    }
}

static void TestModuleWords(void)
{
    // Two emitters, each running the module, stepped by uneven ticks so the
    // end tick takes many values (and passes 2^32 ticks, where only its
    // low 32 bits reach the hash).
    static Seen seen[2];
    mvfxHostModule modules[2] = {{mvfx_stageAfterMotion, Draw, &seen[0]},
                                 {mvfx_stageAfterMotion, Draw, &seen[1]}};
    mvfxEmitterDef emitters[2];
    for (int32_t e = 0; e < 2; ++e)
    {
        emitters[e] = mvfxDefaultEmitterDef();
        emitters[e].hostModules = &modules[e];
        emitters[e].hostModuleCount = 1;
    }
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = emitters;
    effectDef.emitterCount = 2;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(context, &effectDef, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.seed = 0xC0FFEEu;
    mvfxInstanceId instance = {0};
    CHECK(mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success, "instance");
    for (int32_t s = 0; s < 40; ++s)
    {
        CHECK(mvfxContext_StepTicks(context, 1 + 7919 * s) == mvfx_success, "stepped");
    }
    // Steps of a second, the longest, until the clock passes 2^32 ticks.
    int32_t steps = 40;
    for (int64_t clock = 0; clock <= (1LL << 32); clock += MVFX_TICKS_PER_SECOND)
    {
        CHECK(mvfxContext_StepTicks(context, MVFX_TICKS_PER_SECOND) == mvfx_success, "a second");
        steps += 1;
    }
    mvfxDestroyContext(context);
    CHECK(seen[0].calls == steps && seen[1].calls == steps, "the module ran each step");
    CHECK(seen[0].differing == 0 && seen[1].differing == 0, "the hash's words");
    CHECK(seen[0].unmoved == 0 && seen[1].unmoved == 0, "every coordinate reaches every word");
    CHECK(seen[0].seeds[0] == seen[0].seeds[1] && seen[0].seeds[0] != seen[1].seeds[0],
          "a seed for each module, the same each step");
}

// A custom attribute drawn uniformly from [0, 1) for each particle.
static TestParticle s_records[PEEK_MOST];

static void TestUniformDraws(void)
{
    // The values a range draws are min plus (max - min) times a uniform
    // value; from [0, 1) they are that value. Over 2^16 particles: every
    // one a multiple of 2^-24 below 1, and their mean, variance and counts
    // in 16 bins those of a uniform distribution within six standard
    // deviations of the estimate.
    enum
    {
        COUNT = PEEK_MOST,
        BINS = 16
    };
    mvfxCustomAttribute custom = {
        .components = 4,
        .initial = {.kind = mvfx_sourceRange, .min = {0, 0, 0, 0}, .max = {1, 1, 1, 1}}};
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = COUNT;
    emitter.rate = 0.0f;
    mvfxBurst burst = {.minCount = COUNT, .maxCount = COUNT, .cycles = 1, .probability = 1.0f};
    emitter.bursts = &burst;
    emitter.burstCount = 1;
    emitter.lifetime = mvfxMakeRangeSource(10.0f, 10.0f);
    emitter.custom = &custom;
    emitter.customCount = 1;
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    mvfxContext* context = NULL;
    CHECK(mvfxCreateContext(&contextDef, &context) == mvfx_success, "context");
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxEffectId effect = {0};
    CHECK(mvfxCreateEffect(context, &effectDef, &effect, NULL) == mvfx_success, "effect");
    mvfxInstanceDef instanceDef = mvfxDefaultInstanceDef();
    instanceDef.effect = effect;
    instanceDef.seed = 0xC0FFEEu;
    mvfxInstanceId instance = {0};
    CHECK(mvfxCreateInstance(context, &instanceDef, &instance) == mvfx_success, "instance");
    CHECK(mvfxContext_StepTicks(context, 1) == mvfx_success, "stepped");
    int32_t count = ReadParticles(context, instance, 0, s_records, COUNT);
    mvfxDestroyContext(context);
    CHECK(count == COUNT, "every particle born");
    double sum = 0;
    double squares = 0;
    int32_t bins[BINS] = {0};
    bool grid = true;
    for (int32_t i = 0; i < count; ++i)
    {
        for (int32_t c = 0; c < 4; ++c)
        {
            float value = s_records[i].custom[c];
            double steps = (double)value * 0x1p24;
            grid = grid && value >= 0.0f && value < 1.0f && steps == floor(steps);
            if (c == 0)
            {
                sum += (double)value;
                squares += (double)value * (double)value;
                bins[(int32_t)(value * BINS)] += 1;
            }
        }
    }
    CHECK(grid, "multiples of 2^-24 in [0, 1)");
    double mean = sum / COUNT;
    double variance = squares / COUNT - mean * mean;
    CHECK(fabs(mean - 0.5) < 6.0 * sqrt(1.0 / 12.0 / COUNT), "the mean of a uniform value");
    CHECK(fabs(variance - 1.0 / 12.0) < 6.0 * sqrt(1.0 / 180.0 / COUNT), "its variance");
    double expected = (double)COUNT / BINS;
    double chiSquare = 0;
    for (int32_t i = 0; i < BINS; ++i)
    {
        chiSquare += (bins[i] - expected) * (bins[i] - expected) / expected;
    }
    // 15 degrees of freedom: 37.7 is past the 0.999 quantile.
    CHECK(chiSquare < 37.7, "even bins");
}

int main(void)
{
    TestTheHashGivesTheVectors();
    TestModuleWords();
    TestUniformDraws();
    return s_failures == 0 ? 0 : 1;
}
