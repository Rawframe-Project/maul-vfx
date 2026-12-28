// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// How even the words of src/random.h are, over the inputs the library gives
// them: the ground docs/internals/determinism.md stands on for the rounds a
// draw and a lattice's place take. Two, three and four rounds are held to
// the same tests; four are mvfxHashWords and three are mvfxHashPlace.
//
// Each set of inputs gives 4,194,304 draws, one after another as i counts.
// 32 tests share them out into 65,536 bins each, and ask chi-square how far
// from even the bins are: each word's high and low half; the high bytes of
// two words; of a word and the same of the next input; two such words'
// exclusive or; of a word and of that word hashed again, as a velocity's
// speed is drawn; of a word and of one round more (mvfxMixWords), as a mesh's
// third draw is. The deviations printed are the chi-square's from its mean:
// by chance about 1 in 16,000 tests lies beyond 4. The kinds of inputs stand
// in s_kinds, with what each word holds.
//
// Then, for every kind, the share of draws in which an output bit flips when
// an input bit does, which should be a half. By chance the worst lies about
// 0.006 off, or 0.008 where the flipped input is another of the set's, as
// that pair is then counted twice.
//
// It fails when three or four rounds have a test beyond FAR deviations or a
// flip farther than LOOSE from a half. About two minutes; built with the
// tests, run by hand.
//
// usage: hash_evenness

#include "random.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define DRAWS      (1u << 22)
#define BINS       65536
#define TESTS      32
#define FLIP_DRAWS (1u << 17)
#define FAR        5.5
#define LOOSE      0.01

// Salts as the library's (src/birth.c, src/rigid_colour.c, src/neighbor.h).
#define LIFE 0x4C494645u
#define PAIR 0x70616972u
#define GRID 0x4E474244u

// Input i of a kind's set.
typedef mvfxWords4 (*Input)(uint32_t i, int32_t set);

// One word counts by a step and the others stand still: 4 words, 7 steps, 5
// rests, among them all words 0 and all bits set.
static mvfxWords4 Counting(uint32_t i, int32_t set)
{
    static const uint32_t steps[7] = {1, 2, 64, 256, 1024, 3, 5};
    static const uint32_t rests[5][4] = {{42, 7, 9, 3},
                                         {0, 0, 0, 0},
                                         {0xC0FFEE, 3u << 16u, 5, 1},
                                         {~0u, ~0u, ~0u, ~0u},
                                         {1, 1u << 20u, 1000, 60}};
    uint32_t v[4];
    memcpy(v, rests[set % 5], sizeof v);
    v[set / 35] += i * steps[set / 5 % 7];
    return (mvfxWords4){v[0], v[1], v[2], v[3]};
}

// Seeds 0, 1, 2, ... as a host numbers its instances: one particle of each,
// of serial 0 or 5, of emitter 0 or 1.
static mvfxWords4 Seeds(uint32_t i, int32_t set)
{
    return (mvfxWords4){i, ((uint32_t)(set / 2) * 0x9E3779B9u) ^ LIFE, set % 2 != 0 ? 5u : 0u, 0};
}

// Seed 0 and its serials: from 0, across 2^32, and past it with a high word
// of 1 and of 3.
static mvfxWords4 Serials(uint32_t i, int32_t set)
{
    static const uint64_t first[4] = {0, (1ull << 32u) - DRAWS / 2, 1ull << 32u, 3ull << 32u};
    uint64_t serial = first[set] + i;
    return (mvfxWords4){0, LIFE, (uint32_t)serial, (uint32_t)(serial >> 32u)};
}

// 256 seeds in a row by 16,384 serials in a row, the seeds or the serials
// counting first.
static mvfxWords4 SeedsBySerials(uint32_t i, int32_t set)
{
    return set == 0 ? (mvfxWords4){i & 255u, LIFE, i >> 8u, 0}
                    : (mvfxWords4){i >> 14u, LIFE, i & 16383u, 0};
}

// The same word twice, three times and in all four; the first two and the
// last two alike.
static mvfxWords4 Alike(uint32_t i, int32_t set)
{
    switch (set)
    {
    case 0:
        return (mvfxWords4){i, i, LIFE, 0};
    case 1:
        return (mvfxWords4){i, i, i, 0};
    case 2:
        return (mvfxWords4){i, i, i, i};
    default:
        return (mvfxWords4){i & 2047u, i & 2047u, i >> 11u, i >> 11u};
    }
}

// A lattice's cells about its origin, a half of them negative on each axis:
// 256 x 256 x 64 for a noise of seed 0 and for a neighbor grid; the diagonal
// of all three, through 0, and the one that falls as the others rise.
static mvfxWords4 Cells(uint32_t i, int32_t set)
{
    uint32_t x = (i & 255u) - 128u;
    uint32_t y = (i >> 8u & 255u) - 128u;
    uint32_t z = (i >> 16u) - 32u;
    uint32_t along = i - DRAWS / 2;
    switch (set)
    {
    case 0:
        return (mvfxWords4){x, y, z, 0};
    case 1:
        return (mvfxWords4){x, y, z, GRID};
    case 2:
        return (mvfxWords4){along, along, along, GRID};
    default:
        return (mvfxWords4){along, 0u - along, along, 0};
    }
}

// What a host's module draws from: 1,024 serials a step of a 60th of a
// second, of stream 0 or 1, its seed a word of the hash.
static mvfxWords4 Steps(uint32_t i, int32_t set)
{
    return (mvfxWords4){0x5A17C0DEu, i & 1023u, (uint32_t)set, (i >> 10u) * 17476u};
}

// Two bodies' indices, 2,048 by 2,048, whose contact takes a turn.
static mvfxWords4 Pairs(uint32_t i, int32_t set)
{
    (void)set;
    return (mvfxWords4){i & 2047u, i >> 11u, PAIR, 0};
}

// Words that are a hash's own already.
static mvfxWords4 Hashed(uint32_t i, int32_t set)
{
    return mvfxHashWords(Seeds(i, set));
}

static const struct
{
    const char* name;
    Input input;
    int32_t sets;
} s_kinds[] = {
    {"one word counting", Counting, 140},
    {"seeds in a row, from 0", Seeds, 4},
    {"serials of seed 0, past 2^32", Serials, 4},
    {"seeds by serials", SeedsBySerials, 2},
    {"equal words", Alike, 4},
    {"cells, negative ones too", Cells, 4},
    {"serials by steps", Steps, 2},
    {"pairs of bodies", Pairs, 1},
    {"a hash of a hash", Hashed, 4},
};

#define KINDS ((int32_t)(sizeof s_kinds / sizeof s_kinds[0]))

static mvfxWords4 Hash(mvfxWords4 v, int32_t rounds)
{
    if (rounds == 4)
    {
        return mvfxHashWords(v);
    }
    if (rounds == 3)
    {
        return mvfxHashPlace(v);
    }
    v.x += 0x9E3779B9u;
    v.y += 0x7F4A7C15u;
    v.z += 0xF39CC060u;
    v.w += 0x5CEDC834u;
    v = mvfxMixWords(mvfxMixWords(v));
    return (mvfxWords4){v.x ^ v.x >> 15u, v.y ^ v.y >> 15u, v.z ^ v.z >> 15u, v.w ^ v.w >> 15u};
}

static void Spread(mvfxWords4 v, uint32_t out[4])
{
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
    out[3] = v.w;
}

typedef struct Result
{
    int32_t tests;
    int32_t past;
    double squares;
    double worst;
} Result;

static uint32_t s_bins[TESTS][BINS];

// Puts the high bytes of two words into a bin.
static void Take(int32_t test, uint32_t a, uint32_t b)
{
    ++s_bins[test][(a >> 24u) << 8u | b >> 24u];
}

static void Even(Input input, int32_t set, int32_t rounds, Result* result)
{
    memset(s_bins, 0, sizeof s_bins);
    uint32_t now[4];
    Spread(Hash(input(0, set), rounds), now);
    for (uint32_t i = 0; i < DRAWS; ++i)
    {
        uint32_t next[4];
        uint32_t again[4];
        uint32_t more[4];
        const mvfxWords4 words = {now[0], now[1], now[2], now[3]};
        Spread(Hash(input(i + 1, set), rounds), next);
        Spread(Hash(words, rounds), again);
        Spread(mvfxMixWords(words), more);
        for (int32_t k = 0; k < 4; ++k)
        {
            ++s_bins[k][now[k] >> 16u];
            ++s_bins[4 + k][now[k] & 0xFFFFu];
            Take(8 + k, now[k], now[(k + 1) % 4]);
            Take(12 + k, now[k], next[k]);
            ++s_bins[16 + k][(now[k] ^ next[k]) >> 16u];
            Take(20 + k, now[k], again[k]);
            Take(24 + k, now[k], more[k]);
            Take(28 + k, now[k], more[(k + 1) % 4]);
        }
        memcpy(now, next, sizeof now);
    }
    const double share = (double)DRAWS / BINS;
    for (int32_t t = 0; t < TESTS; ++t)
    {
        double sum = 0.0;
        for (int32_t b = 0; b < BINS; ++b)
        {
            double off = (double)s_bins[t][b] - share;
            sum += off * off / share;
        }
        double z = (sum - (BINS - 1)) / sqrt(2.0 * (BINS - 1));
        ++result->tests;
        result->past += fabs(z) > 4.0 ? 1 : 0;
        result->squares += z * z;
        result->worst = fmax(result->worst, fabs(z));
    }
}

// The farthest from a half that any output bit's flips lie, over every input
// bit flipped.
static double Flips(Input input, int32_t sets, int32_t rounds)
{
    double worst = 0.0;
    for (int32_t bit = 0; bit < 128; ++bit)
    {
        uint32_t flips[128] = {0};
        for (uint32_t i = 0; i < FLIP_DRAWS; ++i)
        {
            uint32_t in[4];
            uint32_t a[4];
            uint32_t b[4];
            Spread(input(i, (int32_t)(i % (uint32_t)sets)), in);
            Spread(Hash((mvfxWords4){in[0], in[1], in[2], in[3]}, rounds), a);
            in[bit / 32] ^= 1u << (uint32_t)(bit % 32);
            Spread(Hash((mvfxWords4){in[0], in[1], in[2], in[3]}, rounds), b);
            for (int32_t o = 0; o < 128; ++o)
            {
                flips[o] += (a[o / 32] ^ b[o / 32]) >> (uint32_t)(o % 32) & 1u;
            }
        }
        for (int32_t o = 0; o < 128; ++o)
        {
            worst = fmax(worst, fabs((double)flips[o] / FLIP_DRAWS - 0.5));
        }
    }
    return worst;
}

int main(void)
{
    bool held = true;
    printf("rounds | inputs | tests | beyond 4 | rms | worst | flips off a half\n");
    for (int32_t rounds = 2; rounds <= 4; ++rounds)
    {
        for (int32_t k = 0; k < KINDS; ++k)
        {
            Result result = {0};
            for (int32_t set = 0; set < s_kinds[k].sets; ++set)
            {
                Even(s_kinds[k].input, set, rounds, &result);
            }
            double flips = Flips(s_kinds[k].input, s_kinds[k].sets, rounds);
            printf("%d | %s | %d | %d | %.2f | %.1f | %.4f\n", rounds, s_kinds[k].name,
                   result.tests, result.past, sqrt(result.squares / result.tests), result.worst,
                   flips);
            (void)fflush(stdout);
            held = held && (rounds == 2 || (result.worst <= FAR && flips <= LOOSE));
        }
    }
    printf(held ? "three and four rounds held\n" : "FAILED: see three and four rounds\n");
    return held ? 0 : 1;
}
