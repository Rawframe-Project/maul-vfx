#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# The hash of src/random.h computed from its description
# (docs/internals/determinism.md) in Python's unbounded integers masked to
# 32 bits, its constants derived from the golden ratio: an implementation
# independent of the library's C, which test/test_random.c checks against
# the vectors this prints.
#
# usage: hash_vectors.py

from math import isqrt

MASK = 0xFFFFFFFF
ROUNDS = 4
# The first 160 bits after the point of (sqrt(5) + 1) / 2, as five words.
BITS = (isqrt(5 << 512) - (1 << 256)) >> 1
ADDED = [BITS >> (224 - 32 * i) & MASK for i in range(4)]
FACTOR = BITS >> 96 & MASK


def hash_words(v):
    v = [(word + add) & MASK for word, add in zip(v, ADDED)]
    for _ in range(ROUNDS):
        v = [(word ^ word >> 16) * FACTOR & MASK for word in v]
        for i in range(4):
            v[i] = (v[i] + v[i - 1]) & MASK
    return [word ^ word >> 15 for word in v]


INPUTS = [
    [0, 0, 0, 0],
    [1, 2, 3, 4],
    [MASK, MASK, MASK, MASK],
    [0x12345678, 0x9ABCDEF0, 0x0F1E2D3C, 0x4B5A6978],
    [42, 7, 1000000, 3],
    [0x80000000, 1, 0x7FFFFFFF, 0xDEADBEEF],
]

for inputs in INPUTS:
    print("    {{0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu},\n     {0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu}},"
          % tuple(inputs + hash_words(inputs)))
