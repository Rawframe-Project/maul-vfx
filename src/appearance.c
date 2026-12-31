// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "appearance.h"

#include <math.h>
#include <string.h>

MVFX_NODISCARD static bool Has(const mvfxCompiledEmitter* emitter, mvfxAttribute attribute)
{
    return mvfxHasAttribute(&emitter->plan, attribute);
}

static const float* Floats(const mvfxInstance* instance, int32_t emitter, mvfxAttribute attribute)
{
    return mvfxAttributeArray((mvfxInstance*)instance, emitter, attribute);
}

// Particle i's age in ticks at the instance's clock, and in seconds.
static uint64_t TicksOf(const mvfxInstance* instance, int32_t emitter, int32_t i)
{
    const uint32_t* low =
        mvfxAttributeArray((mvfxInstance*)instance, emitter, mvfx_attributeBirthLow);
    const uint32_t* high =
        mvfxAttributeArray((mvfxInstance*)instance, emitter, mvfx_attributeBirthHigh);
    int64_t birth = (int64_t)(((uint64_t)high[i] << 32u) | low[i]);
    return (uint64_t)(instance->clock - birth);
}

static double SecondsOf(const mvfxInstance* instance, int32_t emitter, int32_t i)
{
    return (double)TicksOf(instance, emitter, i) / (double)MVFX_TICKS_PER_SECOND;
}

float mvfxNormalizedAge(const mvfxInstance* instance, int32_t emitter, int32_t i)
{
    float inverse = Floats(instance, emitter, mvfx_attributeInverseLife)[i];
    float age = (float)SecondsOf(instance, emitter, i) * inverse;
    return fminf(fmaxf(age, 0.0f), 1.0f);
}

// What a particle's colour or size reads: a stored vector's arrays (NULL
// where the emitter stores none), the velocity's for a value over life
// taken at the speed, and the values over life; resolved once a call or a
// run.
typedef struct Look
{
    const mvfxInstance* instance;
    int32_t emitter;
    const mvfxCompiledOverLife* over;
    const float* stored[4];
    const float* velocity[3];
    float speedScale;
} Look;

static Look LookOf(const mvfxInstance* instance, int32_t emitter, mvfxAttribute first, int32_t n)
{
    const mvfxCompiledEmitter* compiled = &instance->effect->emitters[emitter];
    Look look = {.instance = instance,
                 .emitter = emitter,
                 .over = &compiled->overLife,
                 .speedScale = compiled->space == mvfx_spaceWorld ? instance->to.scale : 1.0f};
    bool stored = Has(compiled, first);
    for (int32_t k = 0; k < n; ++k)
    {
        look.stored[k] = stored ? Floats(instance, emitter, (mvfxAttribute)(first + k)) : nullptr;
    }
    for (int32_t k = 0; k < 3; ++k)
    {
        look.velocity[k] = Floats(instance, emitter, (mvfxAttribute)(mvfx_attributeVelocityX + k));
    }
    return look;
}

// Particle i's normalized age: the given one, or taken now.
static float AgeAt(const Look* look, int32_t i, const float* age)
{
    return age != nullptr ? *age : mvfxNormalizedAge(look->instance, look->emitter, i);
}

// The input an over-life value is taken at: the age, or the speed's share
// of its range, the speed in the emitter's units.
static inline float InputOf(const Look* look, int32_t i, const float* age, mvfxOverLifeInput input,
                            const float range[2])
{
    if (input == mvfx_overAge)
    {
        return AgeAt(look, i, age);
    }
    float v[3] = {look->velocity[0][i], look->velocity[1][i], look->velocity[2][i]};
    float speed = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (look->speedScale != 1.0f)
    {
        speed /= look->speedScale;
    }
    float share = (speed - range[0]) / (range[1] - range[0]);
    return fminf(fmaxf(share, 0.0f), 1.0f);
}

// A stored vector of n components, or ones where the emitter stores none.
static void Stored(const Look* look, int32_t i, int32_t n, float out[])
{
    for (int32_t k = 0; k < n; ++k)
    {
        out[k] = look->stored[k] != nullptr ? look->stored[k][i] : 1.0f;
    }
}

float mvfxLargestStored(const mvfxInstance* instance, int32_t emitter, mvfxAttribute attribute)
{
    if (!Has(&instance->effect->emitters[emitter], attribute))
    {
        return 1.0f;
    }
    const float* values = Floats(instance, emitter, attribute);
    int32_t n = instance->emitters[emitter].count;
    // Eight lanes at a time, which the compiler can vectorize: a magnitude
    // has no zero of the other sign and a NaN is passed over, so the
    // largest is the same in any order.
    enum
    {
        LANES = 8
    };
    float lanes[LANES] = {0};
    int32_t i = 0;
    for (; i + LANES <= n; i += LANES)
    {
        for (int32_t j = 0; j < LANES; ++j)
        {
            float size = fabsf(values[i + j]);
            lanes[j] = size > lanes[j] ? size : lanes[j];
        }
    }
    float largest = 0.0f;
    for (int32_t j = 0; j < LANES; ++j)
    {
        largest = lanes[j] > largest ? lanes[j] : largest;
    }
    for (; i < n; ++i)
    {
        float size = fabsf(values[i]);
        largest = size > largest ? size : largest;
    }
    return largest;
}

void mvfxNormalizedAges(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                        float out[])
{
    const uint32_t* low =
        mvfxAttributeArray((mvfxInstance*)instance, emitter, mvfx_attributeBirthLow);
    const uint32_t* high =
        mvfxAttributeArray((mvfxInstance*)instance, emitter, mvfx_attributeBirthHigh);
    uint64_t clock = (uint64_t)instance->clock;
    int32_t n = run->count;
    int32_t first = run->indices[0];
    uint64_t ticks[MVFX_APPEARANCE_RUN];
    float inverses[MVFX_APPEARANCE_RUN];
    mvfxGatherFloats(Floats(instance, emitter, mvfx_attributeInverseLife), run, inverses);
    for (int32_t j = 0; run->together && j < n; ++j)
    {
        ticks[j] = clock - (((uint64_t)high[first + j] << 32u) | low[first + j]);
    }
    for (int32_t j = 0; !run->together && j < n; ++j)
    {
        int32_t i = run->indices[j];
        ticks[j] = clock - (((uint64_t)high[i] << 32u) | low[i]);
    }
    // mvfxNormalizedAge's operations, several at a time.
    for (int32_t j = 0; j < n; ++j)
    {
        float age = (float)((double)ticks[j] / (double)MVFX_TICKS_PER_SECOND) * inverses[j];
        age = age > 0.0f ? age : 0.0f;
        out[j] = age < 1.0f ? age : 1.0f;
    }
}

// Particle i's colour, at the given normalized age where one is given.
static inline void ColorAt(const Look* look, int32_t i, const float* age, float out[4])
{
    Stored(look, i, 4, out);
    const mvfxCompiledOverLife* over = look->over;
    if (!over->color)
    {
        return;
    }
    if (over->gradient != nullptr)
    {
        float t = InputOf(look, i, age, over->colorInput, over->colorRange);
        float factor[4];
        mvfxGradientTableAt(over->gradient, t, factor);
        for (int32_t k = 0; k < 4; ++k)
        {
            out[k] *= factor[k];
        }
    }
    if (over->scaleAlpha)
    {
        out[3] *= mvfxLifeAt(&over->alpha, AgeAt(look, i, age));
    }
}

// Particle i's size, at the given normalized age where one is given.
static inline void SizeAt(const Look* look, int32_t i, const float* age, float out[3])
{
    Stored(look, i, 3, out);
    const mvfxCompiledOverLife* over = look->over;
    if (!over->size)
    {
        return;
    }
    float t = InputOf(look, i, age, over->sizeInput, over->sizeRange);
    // One curve's sample serves all three axes unless they have their own.
    float scale = mvfxLifeAt(&over->sizes[0], t);
    for (int32_t k = 0; k < 3; ++k)
    {
        out[k] *= over->perAxis ? mvfxLifeAt(&over->sizes[k], t) : scale;
    }
}

// Where each of a run of particles reads a value over life: InputOf's.
static void InputsOf(const Look* look, const mvfxParticleRun* run, const float ages[],
                     mvfxOverLifeInput input, const float range[2], float out[])
{
    int32_t n = run->count;
    if (input == mvfx_overAge && ages != nullptr)
    {
        memcpy(out, ages, (size_t)n * sizeof out[0]);
        return;
    }
    for (int32_t j = 0; j < n; ++j)
    {
        out[j] = InputOf(look, run->indices[j], ages != nullptr ? &ages[j] : nullptr, input, range);
    }
}

// A run's colours of a gradient at places t.
static void GradientsAt(const mvfxGradientTable* gradient, const float t[], int32_t n,
                        float out[][4])
{
    int32_t samples[MVFX_APPEARANCE_RUN];
    float fractions[MVFX_APPEARANCE_RUN];
    for (int32_t j = 0; j < n; ++j)
    {
        samples[j] = mvfxSampleAt(t[j] * (float)(MVFX_CURVE_SAMPLES - 1), &fractions[j]);
    }
    for (int32_t j = 0; j < n; ++j)
    {
        // Copies: four lanes the compiler can take at once.
        float low[4];
        float high[4];
        memcpy(low, gradient->rgba[samples[j]], sizeof low);
        memcpy(high, gradient->rgba[samples[j] + 1], sizeof high);
        for (int32_t c = 0; c < 4; ++c)
        {
            low[c] += (high[c] - low[c]) * fractions[j];
        }
        memcpy(out[j], low, sizeof low);
    }
}

void mvfxColorsOf(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                  const float ages[], float out[][4])
{
    Look look = LookOf(instance, emitter, mvfx_attributeColorR, 4);
    const mvfxCompiledOverLife* over = look.over;
    int32_t n = run->count;
    bool graded = over->color && over->gradient != nullptr;
    if (graded)
    {
        float t[MVFX_APPEARANCE_RUN];
        InputsOf(&look, run, ages, over->colorInput, over->colorRange, t);
        GradientsAt(over->gradient, t, n, out);
    }
    // A colour not stored is 1, by which a factor stays as it is.
    for (int32_t j = 0; (look.stored[0] != nullptr || !graded) && j < n; ++j)
    {
        float stored[4];
        Stored(&look, run->indices[j], 4, stored);
        for (int32_t k = 0; k < 4; ++k)
        {
            out[j][k] = graded ? stored[k] * out[j][k] : stored[k];
        }
    }
    for (int32_t j = 0; over->color && over->scaleAlpha && j < n; ++j)
    {
        out[j][3] *= mvfxLifeAt(
            &over->alpha, AgeAt(&look, run->indices[j], ages != nullptr ? &ages[j] : nullptr));
    }
}

// A run's values of a life curve at places t.
static void LivesAt(const mvfxCompiledLife* life, const float t[], int32_t n, float out[])
{
    const mvfxCurveTable* curve = life->curve;
    float value = life->value;
    if (curve == nullptr)
    {
        for (int32_t j = 0; j < n; ++j)
        {
            out[j] = value;
        }
        return;
    }
    float start = curve->start;
    float scale = curve->scale;
    int32_t samples[MVFX_APPEARANCE_RUN];
    float fractions[MVFX_APPEARANCE_RUN];
    float highs[MVFX_APPEARANCE_RUN];
    for (int32_t j = 0; j < n; ++j)
    {
        samples[j] = mvfxSampleAt((t[j] - start) * scale, &fractions[j]);
    }
    for (int32_t j = 0; j < n; ++j)
    {
        out[j] = curve->samples[samples[j]];
        highs[j] = curve->samples[samples[j] + 1];
    }
    for (int32_t j = 0; j < n; ++j)
    {
        out[j] = value * (out[j] + (highs[j] - out[j]) * fractions[j]);
    }
}

void mvfxSizesOf(const mvfxInstance* instance, int32_t emitter, const mvfxParticleRun* run,
                 const float ages[], int32_t axes, float out[][MVFX_APPEARANCE_RUN])
{
    Look look = LookOf(instance, emitter, mvfx_attributeSizeX, 3);
    const mvfxCompiledOverLife* over = look.over;
    int32_t n = run->count;
    float t[MVFX_APPEARANCE_RUN];
    float scales[MVFX_APPEARANCE_RUN];
    if (over->size)
    {
        InputsOf(&look, run, ages, over->sizeInput, over->sizeRange, t);
    }
    for (int32_t k = 0; k < axes; ++k)
    {
        if (look.stored[k] != nullptr)
        {
            mvfxGatherFloats(look.stored[k], run, out[k]);
        }
        for (int32_t j = 0; look.stored[k] == nullptr && j < n; ++j)
        {
            out[k][j] = 1.0f;
        }
        if (!over->size)
        {
            continue;
        }
        // One curve's sample serves all three axes unless they have their
        // own.
        if (k == 0 || over->perAxis)
        {
            LivesAt(&over->sizes[k], t, n, scales);
        }
        for (int32_t j = 0; j < n; ++j)
        {
            out[k][j] *= scales[j];
        }
    }
}

void mvfxColorOf(const mvfxInstance* instance, int32_t emitter, int32_t i, float out[4])
{
    Look look = LookOf(instance, emitter, mvfx_attributeColorR, 4);
    ColorAt(&look, i, nullptr, out);
}

void mvfxSizeOf(const mvfxInstance* instance, int32_t emitter, int32_t i, float out[3])
{
    Look look = LookOf(instance, emitter, mvfx_attributeSizeX, 3);
    SizeAt(&look, i, nullptr, out);
}

// A binary32 above or at 0 as an integer times a power of 2.
static void PartsOf(float x, uint32_t* mantissa, int32_t* exponent)
{
    uint32_t bits = 0;
    memcpy(&bits, &x, sizeof bits);
    uint32_t biased = (bits >> 23u) & 0xFFu;
    *mantissa = biased != 0 ? (bits & 0x007FFFFFu) | 0x00800000u : bits & 0x007FFFFFu;
    *exponent = biased != 0 ? (int32_t)biased - 150 : -149;
}

// The floor of a b over 2^shift, exactly, for a below 2^56, shift above
// or at 30 and a result below 2^64: the product's two halves.
static uint64_t FloorProduct(uint64_t a, uint32_t b, int32_t shift)
{
    uint64_t high = (a >> 32u) * b;
    uint64_t low = (a & 0xFFFFFFFFu) * b;
    if (shift < 32)
    {
        return (high << (uint32_t)(32 - shift)) + (low >> (uint32_t)shift);
    }
    int32_t rest = shift - 32;
    return rest < 64 ? (high + (low >> 32u)) >> (uint32_t)rest : 0;
}

uint32_t mvfxFrameOf(const mvfxInstance* instance, int32_t emitter, int32_t i)
{
    const mvfxCompiledEmitter* compiled = &instance->effect->emitters[emitter];
    uint32_t start = 0;
    if (Has(compiled, mvfx_attributeFrame))
    {
        start = ((const uint32_t*)mvfxAttributeArray((mvfxInstance*)instance, emitter,
                                                     mvfx_attributeFrame))[i];
    }
    const mvfxFrameOverLife* frame = &compiled->overLife.frame;
    if (frame->animation != mvfx_frameOverLife && frame->animation != mvfx_frameAtRate)
    {
        return start;
    }
    // The frames moved, the floor of an exact product, so a simulation
    // elsewhere finds the same: the normalized age times the cycles and the
    // frames (below 2^48 times 2^16, over at least 2^37), or the age's
    // ticks times the rate over 2^20 (below 2^41 times 2^24, over at least
    // 2^30). At most 1,000 cycles of 65,536 frames or 10,000 a second of a
    // life of at most MVFX_MAX_LIFETIME seconds: within 2^40.
    uint32_t mantissa = 0;
    int32_t exponent = 0;
    uint64_t moved = 0;
    if (frame->animation == mvfx_frameOverLife)
    {
        uint32_t cycles = 0;
        int32_t cyclesExponent = 0;
        PartsOf(mvfxNormalizedAge(instance, emitter, i), &mantissa, &exponent);
        PartsOf(frame->cycles, &cycles, &cyclesExponent);
        moved = FloorProduct((uint64_t)mantissa * cycles, (uint32_t)frame->frameCount,
                             -(exponent + cyclesExponent));
    }
    else
    {
        PartsOf(frame->frameRate, &mantissa, &exponent);
        moved = FloorProduct(TicksOf(instance, emitter, i), mantissa, 20 - exponent);
    }
    uint64_t count = (uint64_t)frame->frameCount;
    uint64_t at = start + moved;
    return (uint32_t)(frame->loop ? at % count : (at < count ? at : count - 1));
}

void mvfxCustomOf(const mvfxInstance* instance, int32_t emitter, int32_t i, int32_t c, float out[4])
{
    const mvfxCompiledEmitter* compiled = &instance->effect->emitters[emitter];
    int32_t n = compiled->custom[c].components;
    float scale = 1.0f;
    if (compiled->overLife.customScaled[c])
    {
        scale = mvfxLifeAt(&compiled->overLife.custom[c], mvfxNormalizedAge(instance, emitter, i));
    }
    for (int32_t k = 0; k < 4; ++k)
    {
        out[k] = k < n ? scale * Floats(instance, emitter,
                                        (mvfxAttribute)(mvfx_attributeCustom + 4 * c + k))[i]
                       : 0.0f;
    }
}
