// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Records written in runs against the same records written one at a time,
// byte for byte: drawn emitters (spaces, transforms, stored and constant
// sizes, colours and angles, values over age and over speed) in drawn
// layouts of every format, in the pool's order, its reverse and a shuffled
// one; ribbon points between drawn particles; and places that are not
// finite, which only the library's own arrays can be given.

#include "context.h"
#include "instance.h"
#include "instance_api.h"
#include "layout_api.h"
#include "output.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

#define CASES    400
#define CAPACITY 200
#define STRIDE   (4 * 16)

static uint32_t s_state = 20261231;

// A number drawn below n.
static uint32_t Draw(uint32_t n)
{
    s_state = s_state * 1664525u + 1013904223u;
    return (uint32_t)(((uint64_t)s_state * n) >> 32u);
}

static bool Coin(void)
{
    return Draw(2) == 1;
}

static float Between(float low, float high)
{
    return low + (high - low) * (float)Draw(4096) * 0x1p-12f;
}

static const mvfxCurveKey s_falling[2] = {{.time = 0.0f, .value = 1.0f},
                                          {.time = 1.0f, .value = 0.2f}};
static const mvfxColorKey s_colors[2] = {{0.0f, 1.0f, 0.9f, 0.6f}, {1.0f, 0.8f, 0.2f, 1.7f}};
static const mvfxAlphaKey s_alphas[2] = {{0.0f, 1.0f}, {1.0f, 0.0f}};

static void DrawOverLife(mvfxEmitterDef* emitter)
{
    mvfxColorOverLife* color = &emitter->overLife.color;
    color->enable = Draw(3) > 0;
    color->input = Coin() ? mvfx_overSpeed : mvfx_overAge;
    color->speedRange[0] = 1.0f;
    color->speedRange[1] = 4.0f;
    color->scaleAlpha = Coin();
    color->alpha = (mvfxLifeCurve){.value = 1.5f, .curve = {.keys = s_falling, .keyCount = 2}};
    if (!color->scaleAlpha || Coin())
    {
        color->gradient = (mvfxGradient){
            .colorKeys = s_colors, .colorKeyCount = 2, .alphaKeys = s_alphas, .alphaKeyCount = 2};
    }
    mvfxSizeOverLife* size = &emitter->overLife.size;
    size->enable = Draw(3) > 0;
    size->input = Coin() ? mvfx_overSpeed : mvfx_overAge;
    size->speedRange[0] = 1.0f;
    size->speedRange[1] = 4.0f;
    size->perAxis = Coin();
    size->size[0] = (mvfxLifeCurve){.value = 2.0f, .curve = {.keys = s_falling, .keyCount = 2}};
    size->size[1] = (mvfxLifeCurve){.value = 0.5f};
    size->size[2] = (mvfxLifeCurve){.value = 3.0f, .curve = {.keys = s_falling, .keyCount = 2}};
}

static mvfxEmitterDef DrawEmitter(void)
{
    mvfxEmitterDef emitter = mvfxDefaultEmitterDef();
    emitter.capacity = CAPACITY;
    emitter.rate = Between(60.0f, 400.0f);
    emitter.lifetime = mvfxMakeRangeSource(0.3f, 1.0f);
    emitter.shape = (mvfxShape){.kind = mvfx_shapeSphere, .rotation = {0, 0, 0, 1}, .radius = 0.5f};
    emitter.velocity =
        (mvfxVelocity){.mode = mvfx_directionShapeNormal, .speed = mvfxMakeRangeSource(0.5f, 5.0f)};
    emitter.space = Coin() ? mvfx_spaceWorld : mvfx_spaceLocal;
    if (Coin())
    {
        emitter.size = (mvfxVectorSource){
            .kind = mvfx_sourceRange, .min = {-0.1f, 0.1f, 0.1f}, .max = {2, 2, 2}};
    }
    if (Coin())
    {
        emitter.color =
            (mvfxVectorSource){.kind = mvfx_sourceRange, .min = {-0.5f, 0, 0}, .max = {3, 1, 0.6f}};
    }
    if (Coin())
    {
        emitter.angle = mvfxMakeRangeSource(-3.0f, 3.0f);
    }
    if (Coin())
    {
        emitter.orientationMode = mvfx_orientationRandom;
    }
    DrawOverLife(&emitter);
    return emitter;
}

// A field at a slot of 16 bytes, with a valid format for it.
static mvfxLayoutField DrawField(uint32_t slot)
{
    static const struct
    {
        mvfxRecordField field;
        uint8_t components;
    } fields[] = {{mvfx_recordPosition, 3}, {mvfx_recordSize, 3},        {mvfx_recordColor, 4},
                  {mvfx_recordAngle, 1},    {mvfx_recordOrientation, 4}, {mvfx_recordVelocity, 3},
                  {mvfx_recordAge, 1},      {mvfx_recordWidth, 1},       {mvfx_recordSerial, 1}};
    // The three that every sprite writes come up most.
    uint32_t pick = Coin() ? Draw(3) : Draw((uint32_t)(sizeof fields / sizeof fields[0]));
    mvfxLayoutField f = {.field = fields[pick].field,
                         .format = (mvfxFormat)Draw(mvfx_formatUint32),
                         .components = fields[pick].components,
                         .offset = 16u * slot};
    if (f.field == mvfx_recordPosition || f.field == mvfx_recordSize)
    {
        f.components = (uint8_t)(1 + Draw(3));
    }
    if (f.field == mvfx_recordSerial)
    {
        f.format = mvfx_formatUint32;
    }
    f.srgb = f.field == mvfx_recordColor && f.format == mvfx_formatUnorm8 && Coin();
    return f;
}

typedef struct Drawn
{
    mvfxContext* context;
    mvfxInstance* instance;
    const mvfxOutputLayout* layout;
    double origin[3];
    int32_t count;
} Drawn;

static Drawn DrawScene(void)
{
    Drawn d = {0};
    mvfxContextDef contextDef = mvfxDefaultContextDef();
    CHECK(mvfxCreateContext(&contextDef, &d.context) == mvfx_success, "context");
    mvfxEmitterDef emitter = DrawEmitter();
    mvfxEffectDef effectDef = mvfxDefaultEffectDef();
    effectDef.emitters = &emitter;
    effectDef.emitterCount = 1;
    mvfxInstanceDef def = mvfxDefaultInstanceDef();
    def.seed = Draw(1u << 20u);
    CHECK(mvfxCreateEffect(d.context, &effectDef, &def.effect, NULL) == mvfx_success, "effect");
    // Half are neither moved, turned nor scaled; a place of -0 is one too.
    if (Coin())
    {
        def.origin[0] = Draw(4) > 0 ? (double)Between(-5.0f, 5.0f) : -0.0;
    }
    if (Coin())
    {
        def.rotation[1] = 0.6f;
        def.rotation[3] = 0.8f;
    }
    def.scale = Coin() ? Between(0.5f, 2.0f) : 1.0f;
    d.origin[1] = Coin() ? (double)Between(-3.0f, 3.0f) : 0.0;
    mvfxInstanceId id = {0};
    CHECK(mvfxCreateInstance(d.context, &def, &id) == mvfx_success, "instance");
    for (uint32_t steps = 20 + Draw(40); steps > 0; --steps)
    {
        CHECK(mvfxContext_StepTicks(d.context, MVFX_TICKS_PER_SECOND / 60) == mvfx_success, "step");
    }
    mvfxLayoutField fields[4];
    mvfxLayoutDef layoutDef = mvfxDefaultLayoutDef();
    layoutDef.fields = fields;
    layoutDef.fieldCount = 4;
    layoutDef.stride = STRIDE;
    for (uint32_t f = 0; f < 4; ++f)
    {
        fields[f] = DrawField(f);
    }
    mvfxLayoutId layout = {0};
    CHECK(mvfxCreateLayout(d.context, &layoutDef, &layout) == mvfx_success, "layout");
    d.instance = mvfxContextInstance(d.context, id);
    d.layout = mvfxContextLayout(d.context, layout);
    d.count = d.instance->emitters[0].count;
    return d;
}

static _Alignas(16) unsigned char s_runs[CAPACITY * STRIDE];
static _Alignas(16) unsigned char s_ones[CAPACITY * STRIDE];

// Whether an order's records come out the same written in runs and one at a
// time.
static bool SameRecords(const Drawn* d, const mvfxRecordOrder* order)
{
    memset(s_runs, 0xAB, sizeof s_runs);
    memset(s_ones, 0xAB, sizeof s_ones);
    mvfxWriteRecords(d->instance, 0, d->layout, d->origin, order, s_runs, d->count);
    mvfxRecordSource source = mvfxOpenRecordSource(d->instance, 0, d->origin);
    for (int32_t r = 0; r < d->count; ++r)
    {
        mvfxWriteRecord(&source, d->layout, mvfxOrderAt(order, r), NULL,
                        s_ones + (size_t)r * STRIDE);
    }
    return memcmp(s_runs, s_ones, sizeof s_runs) == 0;
}

// The same for ribbon points, each between a drawn particle and the next.
static bool SamePoints(const Drawn* d)
{
    memset(s_runs, 0xAB, sizeof s_runs);
    memset(s_ones, 0xAB, sizeof s_ones);
    mvfxRecordSource source = mvfxOpenRecordSource(d->instance, 0, d->origin);
    static mvfxRibbonRun run;
    mvfxOpenRibbonRun(&run, &source, d->layout, s_runs);
    int32_t first = 0;
    for (int32_t r = 0; r < CAPACITY; ++r)
    {
        first = Coin() ? first : (int32_t)Draw((uint32_t)d->count - 1u);
        int32_t second = Draw(4) > 0 ? first + 1 : first;
        float fraction = Draw(4) > 0 ? Between(0.0f, 1.0f) : 0.0f;
        const double place[3] = {(double)Between(-2.0f, 2.0f), 0.5, -0.0};
        mvfxRibbonPoint point = {.width = Between(0.0f, 2.0f), .along = 0.25f};
        for (int32_t c = 0; c < 4; ++c)
        {
            point.color[c] = Between(-0.5f, 1.5f);
        }
        mvfxAddRibbonPoint(&run, first, second, fraction, place, &point);
        mvfxWriteRibbonRecord(&source, d->layout, first, second, fraction, place, &point,
                              s_ones + (size_t)r * STRIDE);
    }
    mvfxWriteRibbonRun(&run);
    return memcmp(s_runs, s_ones, sizeof s_runs) == 0;
}

static void TestDrawn(void)
{
    int32_t apart[4] = {0};
    int32_t past = 0;
    for (int32_t n = 0; n < CASES; ++n)
    {
        Drawn d = DrawScene();
        past += d.count > MVFX_APPEARANCE_RUN ? 1 : 0;
        uint32_t shuffled[CAPACITY] = {0};
        for (int32_t i = 0; i < d.count; ++i)
        {
            uint32_t j = Draw((uint32_t)i + 1u);
            shuffled[i] = shuffled[j];
            shuffled[j] = (uint32_t)i;
        }
        const mvfxRecordOrder orders[3] = {{.live = d.count},
                                           {.live = d.count, .reverse = true},
                                           {.live = d.count, .indices = shuffled}};
        for (int32_t o = 0; o < 3; ++o)
        {
            apart[o] += SameRecords(&d, &orders[o]) ? 0 : 1;
        }
        apart[3] += d.count > 1 && SamePoints(&d) ? 0 : 1;
        mvfxDestroyContext(d.context);
    }
    printf("cases apart: %d in the pool's order, %d reversed, %d shuffled, %d of ribbon points; "
           "%d of %d past one run\n",
           apart[0], apart[1], apart[2], apart[3], past, CASES);
    CHECK(apart[0] == 0, "the pool's order");
    CHECK(apart[1] == 0, "its reverse");
    CHECK(apart[2] == 0, "a shuffled order");
    CHECK(apart[3] == 0, "ribbon points");
    CHECK(past > CASES / 4, "enough of them past one run");
}

// Two places' values: the same bits, or both not a number.
static bool SameValue(const unsigned char* a, const unsigned char* b)
{
    float x = 0.0f;
    float y = 0.0f;
    memcpy(&x, a, sizeof x);
    memcpy(&y, b, sizeof y);
    return memcmp(a, b, sizeof x) == 0 || (isnan(x) && isnan(y));
}

static void TestNotFinite(void)
{
    static const float odd[3] = {INFINITY, -INFINITY, NAN};
    static const mvfxLayoutField position = {
        .field = mvfx_recordPosition, .format = mvfx_formatFloat32, .components = 3};
    int32_t differ = 0;
    int32_t lost = 0;
    for (int32_t n = 0; n < 8; ++n)
    {
        Drawn d = DrawScene();
        mvfxOutputLayout layout = {.fieldCount = 1, .stride = STRIDE, .fields = {position}};
        d.layout = &layout;
        for (int32_t k = 0; k < 9 && k < d.count; ++k)
        {
            float* axis =
                mvfxAttributeArray(d.instance, 0, (mvfxAttribute)(mvfx_attributePositionX + k % 3));
            axis[k] = odd[k / 3];
        }
        const mvfxRecordOrder order = {.live = d.count};
        (void)SameRecords(&d, &order);
        for (int32_t i = 0; i < d.count * 3; ++i)
        {
            size_t at = (size_t)(i / 3) * STRIDE + 4 * (size_t)(i % 3);
            differ += SameValue(s_runs + at, s_ones + at) ? 0 : 1;
            float x = 0.0f;
            memcpy(&x, s_runs + at, sizeof x);
            lost += isfinite(x) ? 0 : 1;
        }
        mvfxDestroyContext(d.context);
    }
    CHECK(differ == 0, "a place not finite is the same either way");
    CHECK(lost > 0, "and it is not finite in its record");
}

int main(void)
{
    TestDrawn();
    TestNotFinite();
    return s_failures == 0 ? 0 : 1;
}
