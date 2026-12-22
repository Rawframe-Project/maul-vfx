// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What the fuzz targets of effect files share: an input's header written
// so that the reader goes on to its sections, whatever version the seed
// is of; and a run that fails when no effect was made of any input, as a
// target whose seeds are all refused fuzzes nothing and finds nothing.

#ifndef MAUL_VFX_TEST_FUZZ_SEAL_H
#define MAUL_VFX_TEST_FUZZ_SEAL_H

#include "maul-vfx/file.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A run of fewer inputs (a finding replayed) is not held to have made one.
#define FUZZ_INPUTS_HELD 100

// The inputs run, and the effects made of them.
static uint64_t s_fuzzInputs;
static uint64_t s_fuzzMade;

static void ExpectMade(void)
{
    if (s_fuzzInputs >= FUZZ_INPUTS_HELD && s_fuzzMade == 0)
    {
        // The form tools/fuzz_target.sh reports.
        fprintf(stderr, "%s:%d: expectation failed: an effect made of one of %llu inputs\n",
                "test/fuzz_seal.h", __LINE__, (unsigned long long)s_fuzzInputs);
        _Exit(1);
    }
}

static void PutLittle(uint8_t* at, uint64_t value, int32_t bytes)
{
    for (int32_t k = 0; k < bytes; ++k)
    {
        at[k] = (uint8_t)(value >> (8 * k));
    }
}

// Writes the header's fixed words over an input of 24 bytes or more: the
// magic, this library's version, the size and the hash. The seeds in
// test/corpus are of the versions they were found in: one that only adds
// fields reads them all, and one that retires a tag refuses those holding
// it, which are then converted.
static void SealFile(uint8_t* bytes, size_t size)
{
    memcpy(bytes, "MVFX", 4);
    PutLittle(bytes + 4, MVFX_FILE_VERSION, 4);
    PutLittle(bytes + 8, size, 4);
    PutLittle(bytes + 16, mvfxHash64(MVFX_HASH_INIT, bytes + 24, (int64_t)size - 24), 8);
}

#endif
