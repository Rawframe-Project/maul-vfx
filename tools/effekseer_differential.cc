// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The CPU path's speed against Effekseer's runtime and against a plain
// loop, on the same effect and the same work: the benchmarks' typical
// sprite emitter (bench/bench_sprite.h), spawning 50,000 particles a
// second from a sphere of radius 0.5 upward at 2 to 4 m/s within 0.4 rad,
// under gravity and a drag of 0.5, its colour and size eased over a life
// of 1.8 to 2.2 s, so about 100,000 particles live; and the same with a
// ground at y = -0.5 they bounce off at restitution 0.5. Each step every
// side also writes the records a renderer draws from, one a particle of
// 24 bytes: position, size, colour in 8 bits a channel, angle.
//
// Effekseer's side loads a one-sprite effect of its own examples
// (square_r.efkefc at the pinned commit) and sets its sprite's parameters
// in place to the same emitter: frames of 1/60 s, a spawn interval of
// 60/50,000 frames, lives of 108 to 132 frames, positions on spheres of
// radius 0 to 0.5, velocities from a box of the cone's spread (Effekseer
// has no cone), its acceleration for gravity, a local drag field, linear
// easings of colour and size, and its ground collision. Its records come
// from its Draw, which hands each sprite's matrix and colour to a sprite
// renderer of this program's own that writes them; its own renderers
// would go on to expand each sprite into four vertices, which the
// library leaves to a vertex shader. The plain side is a loop a host might
// write itself: arrays of floats, the same spawn, Euler steps, an age test
// that swaps the dead out, then a loop writing the records.
//
// Each side is checked from its records before it is timed: about
// 100,000 alive, none above the highest a launch reaches and, with the
// ground, none below it. Then each prints the best of five runs of 60
// steps after 150, per particle: nanoseconds, and the user instructions
// Linux's hardware counter gives ("n/a" where it cannot be opened), which
// a loaded machine does not change as it does the time; for the update
// alone, and for the update and the records.
//
//   effekseer_differential [side]
//
// with a side (0 the library, 1 Effekseer, 2 the plain loop) runs that
// side alone.

#include "effekseer_differential.h"

#include <Effekseer.h>
#include <Effekseer/Effekseer.EffectNode.h>
#include <Effekseer/Effekseer.EffectNodeSprite.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <vector>

#if defined(__linux__)
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{

constexpr int RUNS = 5;
constexpr int STEPS = 60;
constexpr int WARM = 150;
constexpr int CAPACITY = 110000;
constexpr float RATE = 50000.0f;
constexpr float FPS = 60.0f;
constexpr float GROUND = -0.5f;
// Above the sphere's top, 4 m/s straight up reaches 4^2 / (2 * 9.8) m.
constexpr float HIGHEST = 0.5f + 16.0f / 19.6f + 1e-3f;
// The particles a run holds: the rate times a mean life of 2 s, within 2%.
constexpr double EXPECTED = 100000.0;

// A particle's record, as the benchmarks write it.
using Record = DiffRecord;
static_assert(sizeof(Record) == 24, "a record of 24 bytes");

uint8_t Byte(float value)
{
    return (uint8_t)std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f);
}

double Now()
{
    timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + 1e-9 * (double)now.tv_nsec;
}

int s_counter = -1;

void OpenCounter()
{
#if defined(__linux__)
    perf_event_attr attr{};
    attr.type = PERF_TYPE_HARDWARE;
    attr.size = sizeof attr;
    attr.config = PERF_COUNT_HW_INSTRUCTIONS;
    attr.exclude_kernel = 1;
    attr.exclude_hv = 1;
    s_counter = (int)syscall(SYS_perf_event_open, &attr, 0, -1, -1, 0);
#endif
}

double Instructions()
{
#if defined(__linux__)
    long long count = 0;
    if (s_counter >= 0 && read(s_counter, &count, sizeof count) == (ssize_t)sizeof count)
    {
        return (double)count;
    }
#endif
    return -1.0;
}

// A step's time and instructions a particle, and the particles alive.
struct Measure
{
    double seconds = -1.0;
    double instructions = -1.0;
    int live = 0;
};

// What a side's records show: how many, and their lowest and highest.
struct Seen
{
    int live = 0;
    float lowest = INFINITY;
    float highest = -INFINITY;
};

Seen Look(const std::vector<Record>& records, int count)
{
    Seen seen;
    seen.live = count;
    for (int i = 0; i < count; ++i)
    {
        seen.lowest = std::min(seen.lowest, records[(size_t)i].position[1]);
        seen.highest = std::max(seen.highest, records[(size_t)i].position[1]);
    }
    return seen;
}

bool Plausible(const Seen& seen, bool ground)
{
    return std::fabs(seen.live - EXPECTED) <= 0.02 * EXPECTED && seen.highest <= HIGHEST &&
           (!ground || seen.lowest >= GROUND - 1e-3f);
}

// Checks a side from its records after the warm steps, then times it:
// with records, each step writes them.
template <typename Side> bool Run(const char* name, bool ground, bool records, Measure* best)
{
    Side check;
    if (!check.Open(ground))
    {
        return false;
    }
    for (int s = 0; s < WARM; ++s)
    {
        check.Step(true);
    }
    Seen seen = Look(check.records, check.count);
    check.Close();
    if (!Plausible(seen, ground))
    {
        std::printf("%s is not the emitter: %d alive, heights %g to %g\n", name, seen.live,
                    (double)seen.lowest, (double)seen.highest);
        return false;
    }
    *best = Measure{};
    for (int r = 0; r < RUNS; ++r)
    {
        Side side;
        if (!side.Open(ground))
        {
            return false;
        }
        for (int s = 0; s < WARM; ++s)
        {
            side.Step(records);
        }
        double t0 = Now();
        double i0 = Instructions();
        for (int s = 0; s < STEPS; ++s)
        {
            side.Step(records);
        }
        double t1 = Now();
        double i1 = Instructions();
        int live = side.Alive();
        side.Close();
        double seconds = (t1 - t0) / STEPS / live;
        if (best->seconds < 0.0 || seconds < best->seconds)
        {
            best->seconds = seconds;
            best->instructions = i0 < 0.0 ? -1.0 : (i1 - i0) / STEPS / live;
            best->live = live;
        }
    }
    return true;
}

void Report(const char* side, const char* scene, const Measure& m)
{
    char instructions[32] = "n/a";
    if (m.instructions >= 0.0)
    {
        std::snprintf(instructions, sizeof instructions, "%.1f", m.instructions);
    }
    std::printf("%-11s %-30s %7d alive %9.2f ns %9s instructions a particle\n", side, scene, m.live,
                1e9 * m.seconds, instructions);
}

// ---- The library -----------------------------------------------------

struct Library
{
    DiffLibrary* library = nullptr;
    std::vector<Record> records;
    int count = 0;

    bool Open(bool ground)
    {
        records.assign(CAPACITY, Record{});
        library = DiffLibraryOpen(CAPACITY, RATE, ground, GROUND, records.data());
        return library != nullptr;
    }

    void Step(bool write)
    {
        int32_t written = DiffLibraryStep(library, write);
        if (written < 0)
        {
            std::abort();
        }
        if (write)
        {
            count = written;
        }
    }

    int Alive()
    {
        return DiffLibraryAlive(library);
    }

    void Close()
    {
        DiffLibraryClose(library);
        library = nullptr;
    }
};

// ---- Effekseer -------------------------------------------------------

// A sprite renderer that writes each sprite Draw hands it as a record.
class Writer : public Effekseer::SpriteRenderer
{
  public:
    Record* out = nullptr;
    int count = 0;

    void BeginRendering(const NodeParameter&, int32_t, void*) override
    {
    }

    void Rendering(const NodeParameter&, const InstanceParameter& instance, void*) override
    {
        if (count >= CAPACITY)
        {
            return;
        }
        const Effekseer::SIMD::Mat43f& m = instance.SRTMatrix43;
        Record& r = out[count++];
        r.position[0] = m.X.GetW();
        r.position[1] = m.Y.GetW();
        r.position[2] = m.Z.GetW();
        float x = m.X.GetX();
        float y = m.Y.GetX();
        float z = m.Z.GetX();
        r.size = std::sqrt(x * x + y * y + z * z);
        r.color[0] = instance.AllColor.R;
        r.color[1] = instance.AllColor.G;
        r.color[2] = instance.AllColor.B;
        r.color[3] = instance.AllColor.A;
        r.angle = 0.0f;
    }

    void EndRendering(const NodeParameter&, void*) override
    {
    }
};

Effekseer::EffectNodeSprite* FindSprite(Effekseer::EffectNode* node)
{
    if (node->GetType() == Effekseer::EffectNodeType::Sprite)
    {
        return static_cast<Effekseer::EffectNodeSprite*>(node);
    }
    for (int c = 0; c < node->GetChildrenCount(); ++c)
    {
        if (Effekseer::EffectNodeSprite* sprite = FindSprite(node->GetChild(c)))
        {
            return sprite;
        }
    }
    return nullptr;
}

// The sprite set in place to the benchmarks' emitter, Effekseer's units
// being frames of 1/60 s.
void Shape(Effekseer::EffectNodeSprite* s, bool ground)
{
    using namespace Effekseer;
    ParameterCommonValues& common = s->CommonValues;
    common.MaxGeneration = INT_MAX;
    common.RefEqMaxGeneration = -1;
    common.life.min = (int32_t)std::lround(1.8f * FPS);
    common.life.max = (int32_t)std::lround(2.2f * FPS);
    common.RefEqLife = {-1, -1};
    common.TranslationBindType = TranslationParentBindType::NotBind;
    common.RotationBindType = BindType::NotBind;
    common.ScalingBindType = BindType::NotBind;
    common.Generation.Type = GenerationTiming::Continuous;
    common.Generation.Interval.min = common.Generation.Interval.max = FPS / RATE;
    common.Generation.Offset.min = common.Generation.Offset.max = 0.0f;
    common.Generation.RefEqInterval = {-1, -1};
    common.Generation.RefEqOffset = {-1, -1};
    common.Removal.Flags = RemovalTiming::WhenLifeIsExtinct;

    TranslationParameter& t = s->TranslationParam;
    t.TranslationType = ParameterTranslationType_PVA;
    t.TranslationPVA.RefEqP = t.TranslationPVA.RefEqV = t.TranslationPVA.RefEqA = {-1, -1};
    t.TranslationPVA.location.min = {0, 0, 0};
    t.TranslationPVA.location.max = {0, 0, 0};
    const float spread = std::sin(0.4f) * 4.0f / FPS;
    t.TranslationPVA.velocity.min = {-spread, 2.0f / FPS, -spread};
    t.TranslationPVA.velocity.max = {spread, 4.0f / FPS, spread};
    t.TranslationPVA.acceleration.min = {0, -9.8f / (FPS * FPS), 0};
    t.TranslationPVA.acceleration.max = t.TranslationPVA.acceleration.min;

    ParameterGenerationLocation& at = s->GenerationLocation;
    at.EffectsRotation = 0;
    at.type = ParameterGenerationLocation::TYPE_SPHERE;
    at.sphere.radius.min = 0.0f;
    at.sphere.radius.max = 0.5f;
    at.sphere.rotation_x.min = at.sphere.rotation_y.min = -3.14159265f;
    at.sphere.rotation_x.max = at.sphere.rotation_y.max = 3.14159265f;

    LocalForceFieldParameter& fields = s->LocalForceField;
    for (LocalForceFieldElementParameter& field : fields.LocalForceFields)
    {
        field = LocalForceFieldElementParameter();
    }
    fields.HasValue = true;
    fields.IsGlobalEnabled = false;
    fields.LocalForceFields[0].HasValue = true;
    fields.LocalForceFields[0].Drag = std::make_unique<ForceFieldDragParameter>();
    fields.LocalForceFields[0].Drag->Power = 0.5f / FPS;

    ScalingParameter& scaling = s->ScalingParam;
    scaling.ScalingType = ParameterScalingType::ParameterScalingType_SingleEasing;
    ParameterEasingFloat& size = scaling.ScalingSingleEasing;
    size.start.min = size.start.max = 0.5f;
    size.end.min = size.end.max = 1.5f;
    size.type_ = Easing3Type::Linear;
    size.isMiddleEnabled = false;
    size.isIndividualEnabled = false;
    size.RefEqS = size.RefEqE = size.RefEqM = {-1, -1};

    AllTypeColorParameter& colour = s->SpriteAllColor;
    colour.type = AllTypeColorParameter::Easing;
    colour.easing.all.start.mode = COLOR_MODE_RGBA;
    colour.easing.all.start.min = colour.easing.all.start.max = Color(255, 230, 153, 255);
    colour.easing.all.end.mode = COLOR_MODE_RGBA;
    colour.easing.all.end.min = colour.easing.all.end.max = Color(204, 51, 26, 0);
    colour.easing.all.easingA = 0.0f;
    colour.easing.all.easingB = 0.0f;
    colour.easing.all.easingC = 1.0f;

    CollisionsParameter& collisions = s->Collisions;
    collisions.IsGroundCollisionEnabled = ground;
    collisions.IsSceneCollisionWithExternal = false;
    collisions.Height = GROUND;
    collisions.Bounce = {0.5f, 0.5f};
    collisions.Friction = {0.0f, 0.0f};
    collisions.WorldCoordinateSyatem = WorldCoordinateSyatemType::Global;
    collisions.LifetimeReductionPerCollision = {0.0f, 0.0f};
}

std::vector<uint8_t> s_effectFile;

struct Rival
{
    Effekseer::ManagerRef manager;
    Effekseer::EffectRef effect;
    Effekseer::Handle handle = -1;
    Effekseer::RefPtr<Writer> writer;
    std::vector<Record> records;
    int count = 0;

    bool Open(bool ground)
    {
        records.assign(CAPACITY, Record{});
        manager = Effekseer::Manager::Create(CAPACITY + 1000);
        effect =
            Effekseer::Effect::Create(manager, s_effectFile.data(), (int32_t)s_effectFile.size());
        if (effect == nullptr)
        {
            return false;
        }
        Effekseer::EffectNodeSprite* sprite = FindSprite(effect->GetRoot());
        if (sprite == nullptr)
        {
            return false;
        }
        Shape(sprite, ground);
        writer = Effekseer::MakeRefPtr<Writer>();
        writer->out = records.data();
        manager->SetSpriteRenderer(writer);
        handle = manager->Play(effect, 0.0f, 0.0f, 0.0f);
        return handle >= 0;
    }

    void Step(bool write)
    {
        manager->Update(1.0f);
        if (write)
        {
            writer->count = 0;
            manager->Draw();
            count = writer->count;
        }
    }

    int Alive()
    {
        return manager->GetInstanceCount(handle);
    }

    void Close()
    {
        effect.Reset();
        manager.Reset();
        writer.Reset();
    }
};

// ---- A plain loop ----------------------------------------------------

struct Plain
{
    bool ground = false;
    std::vector<float> x, y, z, vx, vy, vz, age, life, size, r, g, b, a;
    std::vector<Record> records;
    int count = 0;
    int live = 0;
    double owed = 0.0;
    uint64_t state = 0x853c49e6748fea9bull;

    float Random()
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return (float)(uint32_t)(state >> 40) * 0x1p-24f;
    }

    bool Open(bool withGround)
    {
        ground = withGround;
        for (std::vector<float>* v :
             {&x, &y, &z, &vx, &vy, &vz, &age, &life, &size, &r, &g, &b, &a})
        {
            v->assign(CAPACITY, 0.0f);
        }
        records.assign(CAPACITY, Record{});
        return true;
    }

    void Spawn()
    {
        int i = live++;
        float px, py, pz;
        do
        {
            px = 2.0f * Random() - 1.0f;
            py = 2.0f * Random() - 1.0f;
            pz = 2.0f * Random() - 1.0f;
        } while (px * px + py * py + pz * pz > 1.0f);
        x[i] = 0.5f * px;
        y[i] = 0.5f * py;
        z[i] = 0.5f * pz;
        float c = 1.0f - Random() * (1.0f - std::cos(0.4f));
        float s = std::sqrt(1.0f - c * c);
        float turn = 6.2831853f * Random();
        float speed = 2.0f + 2.0f * Random();
        vx[i] = speed * s * std::cos(turn);
        vy[i] = speed * c;
        vz[i] = speed * s * std::sin(turn);
        age[i] = 0.0f;
        life[i] = 1.8f + 0.4f * Random();
    }

    void Step(bool write)
    {
        const float dt = 1.0f / FPS;
        owed += (double)(RATE * dt);
        while (owed >= 1.0 && live < CAPACITY)
        {
            Spawn();
            owed -= 1.0;
        }
        const float keep = 1.0f - 0.5f * dt;
        for (int i = 0; i < live;)
        {
            age[i] += dt;
            if (age[i] >= life[i])
            {
                int last = --live;
                for (std::vector<float>* v :
                     {&x, &y, &z, &vx, &vy, &vz, &age, &life, &size, &r, &g, &b, &a})
                {
                    (*v)[i] = (*v)[last];
                }
                continue;
            }
            vy[i] -= 9.8f * dt;
            vx[i] *= keep;
            vy[i] *= keep;
            vz[i] *= keep;
            x[i] += vx[i] * dt;
            y[i] += vy[i] * dt;
            z[i] += vz[i] * dt;
            if (ground && y[i] < GROUND)
            {
                y[i] = GROUND;
                vy[i] = -0.5f * vy[i];
            }
            float t = age[i] / life[i];
            size[i] = 0.5f + t;
            r[i] = 1.0f - 0.2f * t;
            g[i] = 0.9f - 0.7f * t;
            b[i] = 0.6f - 0.5f * t;
            a[i] = 1.0f - t;
            ++i;
        }
        if (write)
        {
            for (int i = 0; i < live; ++i)
            {
                Record& rec = records[(size_t)i];
                rec.position[0] = x[i];
                rec.position[1] = y[i];
                rec.position[2] = z[i];
                rec.size = size[i];
                rec.color[0] = Byte(r[i]);
                rec.color[1] = Byte(g[i]);
                rec.color[2] = Byte(b[i]);
                rec.color[3] = Byte(a[i]);
                rec.angle = 0.0f;
            }
            count = live;
        }
    }

    int Alive()
    {
        return live;
    }

    void Close()
    {
    }
};

// ---- The sides -------------------------------------------------------

template <typename Side> bool Scenes(const char* name)
{
    struct Scene
    {
        const char* title;
        bool ground;
        bool records;
    };
    static const Scene scenes[3] = {{"sprite, update", false, false},
                                    {"sprite, update and records", false, true},
                                    {"ground, update and records", true, true}};
    for (const Scene& scene : scenes)
    {
        Measure measure;
        if (!Run<Side>(name, scene.ground, scene.records, &measure))
        {
            return false;
        }
        Report(name, scene.title, measure);
    }
    return true;
}

bool ReadEffect(const char* path)
{
    FILE* file = std::fopen(path, "rb");
    if (file == nullptr)
    {
        return false;
    }
    s_effectFile.resize(1 << 20);
    size_t read = std::fread(s_effectFile.data(), 1, s_effectFile.size(), file);
    std::fclose(file);
    s_effectFile.resize(read);
    return read > 0 && read < (1u << 20);
}

} // namespace

int main(int argc, char** argv)
{
    int only = argc > 1 ? std::atoi(argv[1]) : -1;
    OpenCounter();
    if (!ReadEffect(MVFX_EFFEKSEER_EFFECT))
    {
        std::printf("cannot read %s\n", MVFX_EFFEKSEER_EFFECT);
        return 1;
    }
    bool ok = true;
    ok = ok && (only >= 0 && only != 0 ? true : Scenes<Library>("maul-vfx"));
    ok = ok && (only >= 0 && only != 1 ? true : Scenes<Rival>("Effekseer"));
    ok = ok && (only >= 0 && only != 2 ? true : Scenes<Plain>("plain loop"));
    if (!ok)
    {
        std::printf("a side failed\n");
    }
    return ok ? 0 : 1;
}
