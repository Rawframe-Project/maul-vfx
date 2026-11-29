// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Effekseer's side of the GPU differential: its GPU particles (Effekseer
// 1.8) through its Direct3D 11 renderer on the fastest adapter DXGI
// offers, drawing into a target of 1920 by 1080 with no window.

#include "gpu_differential_effekseer.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Effekseer.h>
#include <Effekseer/Effekseer.EffectNode.h>
#include <EffekseerRendererDX11.h>
#include <chrono>
#include <climits>
#include <cstdio>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <vector>
#include <windows.h>

namespace
{

template <typename T> void Release(T*& object)
{
    if (object != nullptr)
    {
        object->Release();
        object = nullptr;
    }
}

struct Device
{
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11Texture2D* color = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    ID3D11Texture2D* depthTexture = nullptr;
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11Query* disjoint = nullptr;
    ID3D11Query* stamps[3] = {};

    ~Device()
    {
        for (ID3D11Query*& stamp : stamps)
        {
            Release(stamp);
        }
        Release(disjoint);
        Release(depth);
        Release(depthTexture);
        Release(target);
        Release(color);
        Release(context);
        Release(device);
    }

    bool Open(char* name, size_t nameBytes)
    {
        IDXGIFactory6* factory = nullptr;
        IDXGIAdapter1* adapter = nullptr;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory6), (void**)&factory)))
        {
            return false;
        }
        HRESULT found = factory->EnumAdapterByGpuPreference(
            0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1), (void**)&adapter);
        Release(factory);
        if (FAILED(found))
        {
            return false;
        }
        DXGI_ADAPTER_DESC1 desc{};
        adapter->GetDesc1(&desc);
        std::snprintf(name, nameBytes, "%ls", desc.Description);
        const D3D_FEATURE_LEVEL levels[1] = {D3D_FEATURE_LEVEL_11_0};
        HRESULT made = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels, 1,
                                         D3D11_SDK_VERSION, &device, nullptr, &context);
        Release(adapter);
        if (FAILED(made))
        {
            return false;
        }
        D3D11_TEXTURE2D_DESC texture{};
        texture.Width = 1920;
        texture.Height = 1080;
        texture.MipLevels = 1;
        texture.ArraySize = 1;
        texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        texture.SampleDesc.Count = 1;
        texture.Usage = D3D11_USAGE_DEFAULT;
        texture.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        D3D11_TEXTURE2D_DESC depthDesc = texture;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        D3D11_QUERY_DESC disjointDesc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        D3D11_QUERY_DESC stampDesc{D3D11_QUERY_TIMESTAMP, 0};
        bool ready = SUCCEEDED(device->CreateTexture2D(&texture, nullptr, &color)) &&
                     SUCCEEDED(device->CreateRenderTargetView(color, nullptr, &target)) &&
                     SUCCEEDED(device->CreateTexture2D(&depthDesc, nullptr, &depthTexture)) &&
                     SUCCEEDED(device->CreateDepthStencilView(depthTexture, nullptr, &depth)) &&
                     SUCCEEDED(device->CreateQuery(&disjointDesc, &disjoint));
        for (ID3D11Query*& stamp : stamps)
        {
            ready = ready && SUCCEEDED(device->CreateQuery(&stampDesc, &stamp));
        }
        if (!ready)
        {
            return false;
        }
        D3D11_VIEWPORT viewport{0.0f, 0.0f, 1920.0f, 1080.0f, 0.0f, 1.0f};
        context->RSSetViewports(1, &viewport);
        return true;
    }

    // Waits for every command so far.
    void Finish()
    {
        D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
        ID3D11Query* event = nullptr;
        if (FAILED(device->CreateQuery(&desc, &event)))
        {
            return;
        }
        context->End(event);
        context->Flush();
        BOOL done = FALSE;
        while (context->GetData(event, &done, sizeof done, 0) != S_OK || !done)
        {
        }
        Release(event);
    }
};

Effekseer::EffectNodeImplemented* FindGpuNode(Effekseer::EffectNode* node)
{
    auto* implemented = static_cast<Effekseer::EffectNodeImplemented*>(node);
    if (implemented->GpuParticlesResource != nullptr)
    {
        return implemented;
    }
    for (int c = 0; c < node->GetChildrenCount(); ++c)
    {
        if (Effekseer::EffectNodeImplemented* found = FindGpuNode(node->GetChild(c)))
        {
            return found;
        }
    }
    return nullptr;
}

// The benchmarks' sprite emitter as Effekseer's GPU particles, in frames of
// 1/60 s: perFrame births a frame, lives of 108 to 132 frames, a sphere of
// radius 0.5, 2 to 4 m/s within 0.4 rad of up, gravity, and its damping (a
// constant deceleration where the library's drag is proportional) at the
// library's drag of 0.5 at 3 m/s; size and colour eased linearly.
Effekseer::GpuParticles::ParamSet Shape(Effekseer::GpuParticles::ParamSet p, int32_t perFrame)
{
    using namespace Effekseer::GpuParticles;
    const float fps = 60.0f;
    p.Basic.EmitCount = -1;
    p.Basic.EmitPerFrame = perFrame;
    p.Basic.EmitOffset = 0.0f;
    p.Basic.LifeTime = {2.2f * fps, 1.8f * fps};
    p.EmitShape.Type = EmitShapeT::Sphere;
    p.EmitShape.RotationApplied = false;
    p.EmitShape.Sphere.Radius = 0.5f;
    p.Velocity.Direction = float3(0.0f, 1.0f, 0.0f);
    p.Velocity.Spread = 0.4f * 180.0f / 3.14159265f;
    p.Velocity.InitialSpeed = {4.0f / fps, 2.0f / fps};
    // The shader takes a hundredth of it as units a frame lost a frame.
    const float lost = 0.5f * (3.0f / fps) / fps;
    p.Velocity.Damping = {100.0f * lost, 100.0f * lost};
    p.Force.Gravity = float3(0.0f, -9.8f / (fps * fps), 0.0f);
    p.Force.VortexRotation = 0.0f;
    p.Force.VortexAttraction = 0.0f;
    p.Force.TurbulencePower = 0.0f;
    p.Scale.Type = ScaleType::Easing;
    p.Scale.Easing.Start = {float4(0.5f, 0.5f, 0.5f, 0.5f), float4(0.5f, 0.5f, 0.5f, 0.5f)};
    p.Scale.Easing.End = {float4(1.5f, 1.5f, 1.5f, 1.5f), float4(1.5f, 1.5f, 1.5f, 1.5f)};
    p.Scale.Easing.Speed = float3(0.0f, 0.0f, 1.0f);
    p.RenderShape.Type = RenderShapeT::Sprite;
    p.RenderColor.ColorAllType = ColorParamType::Easing;
    p.RenderColor.ColorSpace = ColorSpaceType::RGBA;
    const Effekseer::Color start(255, 230, 153, 255);
    const Effekseer::Color end(204, 51, 26, 0);
    p.RenderColor.ColorAll.Easing.Start = {start, start};
    p.RenderColor.ColorAll.Easing.End = {end, end};
    p.RenderColor.ColorAll.Easing.Speed = float3(0.0f, 0.0f, 1.0f);
    return p;
}

double Seconds(ID3D11DeviceContext* context, ID3D11Query* disjoint, ID3D11Query* from,
               ID3D11Query* to)
{
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
    UINT64 a = 0;
    UINT64 b = 0;
    while (context->GetData(disjoint, &clock, sizeof clock, 0) != S_OK)
    {
    }
    while (context->GetData(from, &a, sizeof a, 0) != S_OK)
    {
    }
    while (context->GetData(to, &b, sizeof b, 0) != S_OK)
    {
    }
    return clock.Disjoint ? -1.0 : (double)(b - a) / (double)clock.Frequency;
}

} // namespace

bool GpuDiffEffekseer(const char* effectPath, int32_t capacity, int32_t perFrame,
                      GpuDiffEffekseerResult* result)
{
    Device d;
    if (!d.Open(result->adapter, sizeof result->adapter))
    {
        return false;
    }
    Effekseer::Backend::GraphicsDeviceRef graphics =
        EffekseerRendererDX11::CreateGraphicsDevice(d.device, d.context);
    EffekseerRenderer::RendererRef renderer =
        EffekseerRendererDX11::Renderer::Create(graphics, 8000);
    if (renderer == nullptr)
    {
        return false;
    }
    Effekseer::ManagerRef manager = Effekseer::Manager::Create(8000);
    manager->SetSpriteRenderer(renderer->CreateSpriteRenderer());
    manager->SetTextureLoader(renderer->CreateTextureLoader());
    manager->SetModelLoader(renderer->CreateModelLoader());
    manager->SetMaterialLoader(renderer->CreateMaterialLoader());
    manager->SetCurveLoader(Effekseer::MakeRefPtr<Effekseer::CurveLoader>());
    Effekseer::GpuParticleSystem::Settings settings;
    settings.ParticleMaxCount = 2u * (uint32_t)capacity;
    settings.TrailMaxCount = 1024;
    Effekseer::GpuParticleFactoryRef factory = renderer->CreateGpuParticleFactory();
    manager->SetGpuParticleFactory(factory);
    manager->SetGpuParticleSystem(renderer->CreateGpuParticleSystem(settings));

    std::vector<char16_t> path;
    for (const char* c = effectPath; *c != '\0'; ++c)
    {
        path.push_back((char16_t)(unsigned char)*c);
    }
    path.push_back(u'\0');
    Effekseer::EffectRef effect = Effekseer::Effect::Create(manager, path.data());
    if (effect == nullptr)
    {
        return false;
    }
    Effekseer::EffectNodeImplemented* node = FindGpuNode(effect->GetRoot());
    if (node == nullptr)
    {
        return false;
    }
    node->GpuParticlesResource = factory->CreateResource(
        Shape(node->GpuParticlesResource->GetParamSet(), perFrame), effect.Get());
    if (node->GpuParticlesResource == nullptr)
    {
        return false;
    }
    // The example's node lives 200 frames; this one emits through the run.
    node->CommonValues.life.min = node->CommonValues.life.max = INT_MAX / 2;

    Effekseer::Matrix44 projection;
    projection.PerspectiveFovRH(90.0f / 180.0f * 3.14159265f, 1920.0f / 1080.0f, 0.1f, 100.0f);
    Effekseer::Matrix44 camera;
    camera.LookAtRH(Effekseer::Vector3D(0.0f, 1.0f, 8.0f), Effekseer::Vector3D(0.0f, 1.0f, 0.0f),
                    Effekseer::Vector3D(0.0f, 1.0f, 0.0f));
    Effekseer::Handle handle = manager->Play(effect, 0.0f, 0.0f, 0.0f);
    if (handle < 0)
    {
        return false;
    }
    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int32_t frame = 0;
    // A frame; with stamps, the GPU's times of its compute and its drawing
    // into simulation and drawing.
    auto Frame = [&](bool stamped, double* simulation, double* drawing)
    {
        Effekseer::Manager::LayerParameter layer;
        layer.ViewerPosition = Effekseer::Vector3D(0.0f, 1.0f, 8.0f);
        manager->SetLayerParameter(0, layer);
        manager->Update(1.0f);
        renderer->SetTime((float)(frame++) / 60.0f);
        if (stamped)
        {
            d.context->Begin(d.disjoint);
            d.context->End(d.stamps[0]);
        }
        manager->Compute();
        if (stamped)
        {
            d.context->End(d.stamps[1]);
        }
        d.context->OMSetRenderTargets(1, &d.target, d.depth);
        d.context->ClearRenderTargetView(d.target, clear);
        d.context->ClearDepthStencilView(d.depth, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        renderer->SetProjectionMatrix(projection);
        renderer->SetCameraMatrix(camera);
        renderer->BeginRendering();
        manager->Draw();
        renderer->EndRendering();
        if (stamped)
        {
            d.context->End(d.stamps[2]);
            d.context->End(d.disjoint);
            *simulation = Seconds(d.context, d.disjoint, d.stamps[0], d.stamps[1]);
            *drawing = Seconds(d.context, d.disjoint, d.stamps[1], d.stamps[2]);
        }
    };
    double unused = 0.0;
    for (int f = 0; f < 150; ++f)
    {
        Frame(false, &unused, &unused);
    }
    d.Finish();
    double bestFrame = -1.0;
    double bestSimulation = -1.0;
    double bestDrawing = -1.0;
    // Each frame waited for alone, the fastest of 360: another program's
    // work on the same GPU only slows some frames.
    for (int run = 0; run < 3; ++run)
    {
        for (int f = 0; f < 120; ++f)
        {
            auto start = std::chrono::steady_clock::now();
            Frame(false, &unused, &unused);
            d.Finish();
            double seconds =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            bestFrame = bestFrame < 0.0 || seconds < bestFrame ? seconds : bestFrame;
        }
        for (int f = 0; f < 40; ++f)
        {
            double simulation = 0.0;
            double drawing = 0.0;
            Frame(true, &simulation, &drawing);
            if (simulation >= 0.0 && (bestSimulation < 0.0 || simulation < bestSimulation))
            {
                bestSimulation = simulation;
            }
            if (drawing >= 0.0 && (bestDrawing < 0.0 || drawing < bestDrawing))
            {
                bestDrawing = drawing;
            }
        }
    }
    result->frameMs = 1e3 * bestFrame;
    result->simulationMs = 1e3 * bestSimulation;
    result->drawingMs = 1e3 * bestDrawing;
    manager->StopEffect(handle);
    manager.Reset();
    renderer.Reset();
    return bestFrame > 0.0;
}
