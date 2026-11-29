// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The library's side of the Effekseer differential, in C: the benchmarks'
// sprite emitter in one instance, stepped at 60 a second, its records
// written each step when asked.

#ifndef MAUL_VFX_TOOLS_EFFEKSEER_DIFFERENTIAL_H
#define MAUL_VFX_TOOLS_EFFEKSEER_DIFFERENTIAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    // A record of 24 bytes a particle: position, size, colour in 8 bits a
    // channel, angle.
    typedef struct DiffRecord
    {
        float position[3];
        float size;
        uint8_t color[4];
        float angle;
    } DiffRecord;

    typedef struct DiffLibrary DiffLibrary;

    // The emitter of capacity particles at rate a second, with a ground at
    // y = ground they bounce off at restitution 0.5 when grounded; its
    // records go to records, room for capacity. NULL when it fails.
    DiffLibrary* DiffLibraryOpen(int32_t capacity, float rate, bool grounded, float ground,
                                 DiffRecord* records);

    // A step, then with write the records: their count, or -1 when it fails.
    int32_t DiffLibraryStep(DiffLibrary* library, bool write);

    int32_t DiffLibraryAlive(const DiffLibrary* library);

    void DiffLibraryClose(DiffLibrary* library);

#ifdef __cplusplus
}
#endif

#endif
