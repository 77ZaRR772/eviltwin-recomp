#include "render/renderer.h"
#include "render/smaa.h"

#include <SDL.h>
#include <SDL_syswm.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

using Microsoft::WRL::ComPtr;

namespace et {
namespace {
void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        char b[160];
        std::snprintf(b, sizeof b, "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
        throw std::runtime_error(b);
    }
}
constexpr char kShader[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    float4 eye; float4 fogColor; float4 fogRange; float4 lightDir;  // fogRange: start, end, enabled, brightness
};
cbuffer Object : register(b1) { row_major float4x4 world; float4 tint; float4 params; float4 uvMap; };  // params: unused, shaded, alpha cut, fog to black
Texture2D tex : register(t0);
SamplerState samp : register(s0);
struct VSIn { float3 p : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD0; float4 c : COLOR0; float4 s : COLOR1; };
struct VSOut {
    float4 pos : SV_Position; float3 wp : TEXCOORD1; float3 n : NORMAL; float2 uv : TEXCOORD0;
    float4 c : COLOR0; float3 s : COLOR1;
};
VSOut vsWorld(VSIn i) {
    VSOut o;
    float4 w = mul(float4(i.p, 1), world);
    o.pos = mul(w, viewProj);
    o.wp = w.xyz;
    o.n = mul(float4(i.n, 0), world).xyz;
    o.uv = i.uv * uvMap.xy + uvMap.zw;
    o.c = i.c;
    o.s = i.s.rgb;
    return o;
}
float4 psWorld(VSOut i) : SV_Target {
    float4 c = tex.Sample(samp, i.uv) * i.c * tint;  // D3DTOP_MODULATE, as the original
    clip(c.a - params.z);
    c.rgb += i.s;
    if (params.y > 0) {
        float3 n = normalize(i.n);
        c.rgb *= 0.45 + 0.55 * saturate(dot(n, -lightDir.xyz)) + 0.12 * n.z;
    }
    c.rgb *= fogRange.w;
    float fog = fogRange.z * saturate((distance(i.wp, eye.xyz) - fogRange.x) / max(fogRange.y - fogRange.x, 1e-3));
    return float4(lerp(c.rgb, params.w > 0 ? 0 : fogColor.rgb, fog), c.a);
}
struct HudIn { float2 p : POSITION; float4 c : COLOR; };
struct HudOut { float4 pos : SV_Position; float4 c : COLOR; };
HudOut vsHud(HudIn i) { HudOut o; o.pos = float4(i.p, 0, 1); o.c = i.c; return o; }
float4 psHud(HudOut i) : SV_Target { return i.c; }
)";
struct FrameCB { Mat4 viewProj; float eye[4], fog[4], range[4], light[4]; };
struct ObjectCB { Mat4 world; Color tint; float params[4], uv[4]; };
struct HudVertex { float x, y; Color c; };
constexpr UINT kMaxHud = 6 * 1024;

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(kShader, sizeof kShader - 1, "eviltwin", nullptr, nullptr, entry, target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr) && errors)
        throw std::runtime_error(std::string("shader: ") + static_cast<const char*>(errors->GetBufferPointer()));
    check(hr, "D3DCompile");
    return code;
}
}  // namespace

struct Renderer::Impl {
    FrameCB frame{};
    struct Mesh { ComPtr<ID3D11Buffer> vb, ib; UINT count, vertices; bool dynamic; };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11Texture2D> color, depth;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11VertexShader> vsWorld, vsHud;
    ComPtr<ID3D11PixelShader> psWorld, psHud;
    ComPtr<ID3D11InputLayout> layoutWorld, layoutHud;
    ComPtr<ID3D11Buffer> frameCB, objectCB, hudVB;
    std::array<ComPtr<ID3D11SamplerState>, 9> samplers;  // wrap, mirror, clamp per axis
    ComPtr<ID3D11RasterizerState> raster, rasterFront, rasterHud;
    ComPtr<ID3D11DepthStencilState> depthWorld, depthRead, depthHud;
    bool flat = false;
    std::map<std::pair<int, int>, ComPtr<ID3D11BlendState>> blends;
    int white = -1;
    std::vector<Mesh> meshes;
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures;
    std::vector<HudVertex> hud;
    VideoSettings video;
    UINT samples = 1, swapFlags = 0;
    int width = 0, height = 0;
    bool tearing = false;
    std::string description;
    Smaa smaa;
    bool smaaReady = false;
    bool smoothed = false;  // this frame

    // Over the world, before what lies on top of it.
    void smooth() {
        if (smoothed || !video.smaa || !smaaReady) return;
        smoothed = true;
        smaa.apply(ctx.Get(), color.Get(), rtv.Get(), width, height, samples);
        ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        ctx->RSSetState(raster.Get());
        ctx->VSSetShader(vsWorld.Get(), nullptr, 0);
        ctx->PSSetShader(psWorld.Get(), nullptr, 0);
        ctx->IASetInputLayout(layoutWorld.Get());
    }

    ComPtr<ID3D11Buffer> buffer(UINT size, UINT bind, const void* data, bool dynamic) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = size;
        d.BindFlags = bind;
        d.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
        d.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = data;
        ComPtr<ID3D11Buffer> b;
        check(device->CreateBuffer(&d, data ? &init : nullptr, &b), "CreateBuffer");
        return b;
    }
    void upload(ID3D11Buffer* b, const void* data, std::size_t size) {
        D3D11_MAPPED_SUBRESOURCE m{};
        check(ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m), "Map");
        std::memcpy(m.pData, data, size);
        ctx->Unmap(b, 0);
    }
    void resize(int w, int h) {
        if (w == width && h == height) return;
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        rtv.Reset(); dsv.Reset(); color.Reset(); depth.Reset();
        check(swap->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, swapFlags), "ResizeBuffers");
        D3D11_TEXTURE2D_DESC d{};
        d.Width = UINT(w); d.Height = UINT(h);
        d.MipLevels = d.ArraySize = 1;
        d.SampleDesc.Count = samples;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        check(device->CreateTexture2D(&d, nullptr, &color), "color target");
        check(device->CreateRenderTargetView(color.Get(), nullptr, &rtv), "color view");
        d.Format = DXGI_FORMAT_D32_FLOAT;
        d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        check(device->CreateTexture2D(&d, nullptr, &depth), "depth target");
        check(device->CreateDepthStencilView(depth.Get(), nullptr, &dsv), "depth view");
        width = w;
        height = h;
    }
    void pickSamples(int wanted) {  // highest supported count <= requested
        samples = 1;
        for (UINT n = UINT(std::max(wanted, 1)); n > 1; --n) {
            UINT qc = 0, qd = 0;
            device->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, n, &qc);
            device->CheckMultisampleQualityLevels(DXGI_FORMAT_D32_FLOAT, n, &qd);
            if (qc && qd) { samples = n; break; }
        }
    }
    void makeRaster() {
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        rd.MultisampleEnable = samples > 1;
        raster.Reset();
        rasterFront.Reset();
        check(device->CreateRasterizerState(&rd, &raster), "rasterizer");
        // Faces that turn clockwise are left out. The levels have double faces where both sides show.
        // Orig: fnx_dx7.dll 0x100050EE
        rd.CullMode = D3D11_CULL_BACK;
        rd.FrontCounterClockwise = TRUE;
        check(device->CreateRasterizerState(&rd, &rasterFront), "rasterizer");
    }
    void makeSampler() {
        D3D11_SAMPLER_DESC s{};
        s.Filter = video.anisotropy > 1 ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.MaxAnisotropy = UINT(video.anisotropy);
        s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.ComparisonFunc = D3D11_COMPARISON_NEVER;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        for (int i = 0; i < 9; ++i) {
            s.AddressU = D3D11_TEXTURE_ADDRESS_MODE(1 + i % 3);
            s.AddressV = D3D11_TEXTURE_ADDRESS_MODE(1 + i / 3);
            samplers[std::size_t(i)].Reset();
            check(device->CreateSamplerState(&s, &samplers[std::size_t(i)]), "CreateSamplerState");
        }
    }
    ID3D11BlendState* blendState(int src, int dst) {
        auto& state = blends[{src, dst}];
        if (!state) {
            const auto alpha = [](int b) {  // colour factors are not allowed for the alpha channel
                return D3D11_BLEND(b == 3 ? 5 : b == 4 ? 6 : b == 9 ? 7 : b == 10 ? 8 : b);
            };
            D3D11_BLEND_DESC bd{};
            auto& t = bd.RenderTarget[0];
            t.BlendEnable = TRUE;
            t.SrcBlend = D3D11_BLEND(src);
            t.DestBlend = D3D11_BLEND(dst);
            t.SrcBlendAlpha = alpha(src);
            t.DestBlendAlpha = alpha(dst);
            t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            t.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            check(device->CreateBlendState(&bd, &state), "blend state");
        }
        return state.Get();
    }
};

Renderer::Renderer(SDL_Window* window, const VideoSettings& v) : p_(std::make_unique<Impl>()) {
    auto& p = *p_;
    p.video = v;
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(window, &wm)) throw std::runtime_error(SDL_GetError());

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL level{};
    HRESULT hr = E_FAIL;
    ComPtr<IDXGIFactory6> choose;  // Windows 10 1803 and later: the fastest graphics chip first
    ComPtr<IDXGIAdapter1> fastest;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&choose))) &&
        SUCCEEDED(choose->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&fastest))))
        hr = D3D11CreateDevice(fastest.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
                               D3D11_SDK_VERSION, &p.device, &level, &p.ctx);
    if (FAILED(hr)) for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
                               D3D11_SDK_VERSION, &p.device, &level, &p.ctx);
        if (SUCCEEDED(hr)) break;
    }
    check(hr, "D3D11CreateDevice");

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    check(p.device.As(&dxgi), "IDXGIDevice");
    check(dxgi->GetAdapter(&adapter), "GetAdapter");
    check(adapter->GetParent(IID_PPV_ARGS(&factory)), "IDXGIFactory2");
    DXGI_ADAPTER_DESC ad{};
    adapter->GetDesc(&ad);
    for (const wchar_t* c = ad.Description; *c; ++c) p.description += *c < 128 ? char(*c) : '?';

    ComPtr<IDXGIFactory5> factory5;
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory.As(&factory5)))
        factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing);
    p.tearing = tearing;
    p.swapFlags = tearing ? UINT(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0;

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;  // MSAA happens in our own target, resolved in end()
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Flags = p.swapFlags;
    check(factory->CreateSwapChainForHwnd(p.device.Get(), wm.info.win.window, &sd, nullptr, nullptr, &p.swap),
          "CreateSwapChainForHwnd");
    factory->MakeWindowAssociation(wm.info.win.window, DXGI_MWA_NO_ALT_ENTER);
    ComPtr<IDXGIDevice1> dxgi1;
    if (SUCCEEDED(p.device.As(&dxgi1))) dxgi1->SetMaximumFrameLatency(1);  // less input lag

    p.pickSamples(v.msaa);
    p.description += ", MSAA " + std::to_string(p.samples) + "x, AF " + std::to_string(v.anisotropy) + "x";
    try {  // also when it is off: the menu can switch it on
        p.smaa.create(p.device.Get());
        p.smaaReady = true;
        if (v.smaa) p.description += ", SMAA";
    } catch (const std::exception& e) {  // the game is fine without it
        p.description += std::string(", no ") + e.what();
    }

    const auto vsw = compile("vsWorld", "vs_5_0"), psw = compile("psWorld", "ps_5_0");
    const auto vsh = compile("vsHud", "vs_5_0"), psh = compile("psHud", "ps_5_0");
    check(p.device->CreateVertexShader(vsw->GetBufferPointer(), vsw->GetBufferSize(), nullptr, &p.vsWorld), "VS");
    check(p.device->CreatePixelShader(psw->GetBufferPointer(), psw->GetBufferSize(), nullptr, &p.psWorld), "PS");
    check(p.device->CreateVertexShader(vsh->GetBufferPointer(), vsh->GetBufferSize(), nullptr, &p.vsHud), "VS");
    check(p.device->CreatePixelShader(psh->GetBufferPointer(), psh->GetBufferSize(), nullptr, &p.psHud), "PS");
    const D3D11_INPUT_ELEMENT_DESC world[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    const D3D11_INPUT_ELEMENT_DESC hud[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    check(p.device->CreateInputLayout(world, 5, vsw->GetBufferPointer(), vsw->GetBufferSize(), &p.layoutWorld), "layout");
    check(p.device->CreateInputLayout(hud, 2, vsh->GetBufferPointer(), vsh->GetBufferSize(), &p.layoutHud), "layout");

    p.frameCB = p.buffer(sizeof(FrameCB), D3D11_BIND_CONSTANT_BUFFER, nullptr, true);
    p.objectCB = p.buffer(sizeof(ObjectCB), D3D11_BIND_CONSTANT_BUFFER, nullptr, true);
    p.hudVB = p.buffer(kMaxHud * sizeof(HudVertex), D3D11_BIND_VERTEX_BUFFER, nullptr, true);
    p.makeSampler();

    p.makeRaster();
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;  // reversed Z
    check(p.device->CreateDepthStencilState(&dd, &p.depthWorld), "depth state");
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    check(p.device->CreateDepthStencilState(&dd, &p.depthRead), "depth state");
    dd.DepthEnable = FALSE;
    check(p.device->CreateDepthStencilState(&dd, &p.depthHud), "depth state");
    p.white = createTexture(1, 1, {0xFFFFFFFFu});
}
Renderer::~Renderer() = default;
const std::string& Renderer::description() const { return p_->description; }

std::pair<int, int> Renderer::mark() const { return {int(p_->meshes.size()), int(p_->textures.size())}; }
void Renderer::release(std::pair<int, int> m) {
    p_->meshes.erase(p_->meshes.begin() + m.first, p_->meshes.end());
    p_->textures.erase(p_->textures.begin() + m.second, p_->textures.end());
}

void Renderer::applySettings(const VideoSettings& v) {
    if (v.msaa != p_->video.msaa) {  // other targets at the next frame
        p_->pickSamples(v.msaa);
        p_->makeRaster();
        p_->width = p_->height = 0;
    }
    p_->video = v;
    p_->makeSampler();
}

int Renderer::createMesh(const std::vector<Vertex>& v, const std::vector<std::uint32_t>& i, bool dynamic) {
    p_->meshes.push_back({p_->buffer(UINT(v.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, dynamic ? nullptr : v.data(), dynamic),
                          p_->buffer(UINT(i.size() * 4), D3D11_BIND_INDEX_BUFFER, i.data(), false), UINT(i.size()), UINT(v.size()), dynamic});
    const int id = int(p_->meshes.size()) - 1;
    if (dynamic) updateMesh(id, v);
    return id;
}
void Renderer::updateMesh(int mesh, const std::vector<Vertex>& v) {
    const auto& m = p_->meshes[std::size_t(mesh)];
    if (m.dynamic && v.size() == m.vertices) p_->upload(m.vb.Get(), v.data(), v.size() * sizeof(Vertex));
}
int Renderer::createTexture(const TextureImage& image) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = image.width;
    d.Height = image.height;
    d.MipLevels = UINT(image.levels.size());
    d.ArraySize = 1;
    d.Format = image.format == TextureImage::Format::Bc1   ? DXGI_FORMAT_BC1_UNORM
               : image.format == TextureImage::Format::Bc3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    std::vector<D3D11_SUBRESOURCE_DATA> init;
    for (const auto& l : image.levels) init.push_back({l.data, l.rowPitch, 0});
    ComPtr<ID3D11Texture2D> t;
    check(p_->device->CreateTexture2D(&d, init.data(), &t), "CreateTexture2D");
    ComPtr<ID3D11ShaderResourceView> srv;
    check(p_->device->CreateShaderResourceView(t.Get(), nullptr, &srv), "texture view");
    p_->textures.push_back(srv);
    return int(p_->textures.size()) - 1;
}
int Renderer::createTexture(int w, int h, const std::vector<std::uint32_t>& rgba) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = UINT(w); d.Height = UINT(h);
    d.MipLevels = 0;  // full chain
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> t;
    check(p_->device->CreateTexture2D(&d, nullptr, &t), "CreateTexture2D");
    p_->ctx->UpdateSubresource(t.Get(), 0, nullptr, rgba.data(), UINT(w) * 4, 0);
    ComPtr<ID3D11ShaderResourceView> srv;
    check(p_->device->CreateShaderResourceView(t.Get(), nullptr, &srv), "texture view");
    p_->ctx->GenerateMips(srv.Get());
    p_->textures.push_back(srv);
    return int(p_->textures.size()) - 1;
}

bool Renderer::begin(int width, int height, const FrameView& f) {
    auto& p = *p_;
    if (width <= 0 || height <= 0) return false;
    p.resize(width, height);
    const float clear[] = {f.clear.r * p.video.brightness, f.clear.g * p.video.brightness, f.clear.b * p.video.brightness, 1};
    p.ctx->ClearRenderTargetView(p.rtv.Get(), clear);
    p.ctx->ClearDepthStencilView(p.dsv.Get(), D3D11_CLEAR_DEPTH, 0.0f, 0);  // reversed Z: far = 0
    p.ctx->OMSetRenderTargets(1, p.rtv.GetAddressOf(), p.dsv.Get());
    const D3D11_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
    p.ctx->RSSetViewports(1, &vp);
    p.ctx->RSSetState(p.raster.Get());
    const Vec3 l = normalize({0.4f, 0.55f, -0.8f});
    p.frame = FrameCB{f.view * f.projection,
                     {f.eye.x, f.eye.y, f.eye.z, 1},
                     {f.fog.r, f.fog.g, f.fog.b, 1},
                     {f.fogStart, f.fogEnd, f.fogEnd > f.fogStart ? 1.0f : 0.0f, p.video.brightness},
                     {l.x, l.y, l.z, 0}};
    p.upload(p.frameCB.Get(), &p.frame, sizeof p.frame);
    ID3D11Buffer* cbs[] = {p.frameCB.Get(), p.objectCB.Get()};
    p.ctx->VSSetConstantBuffers(0, 2, cbs);
    p.ctx->PSSetConstantBuffers(0, 2, cbs);
    p.ctx->VSSetShader(p.vsWorld.Get(), nullptr, 0);
    p.ctx->PSSetShader(p.psWorld.Get(), nullptr, 0);
    p.ctx->IASetInputLayout(p.layoutWorld.Get());
    p.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    p.hud.clear();
    p.flat = false;
    p.smoothed = false;
    return true;
}
void Renderer::setFog(Color c, float start, float end) {
    auto& p = *p_;
    const float fog[] = {c.r, c.g, c.b, 1}, range[] = {start, end, end > start ? 1.0f : 0.0f, p.video.brightness};
    std::copy_n(fog, 4, p.frame.fog);
    std::copy_n(range, 4, p.frame.range);
    p.upload(p.frameCB.Get(), &p.frame, sizeof p.frame);
}
void Renderer::draw(int mesh, int texture, const Mat4& world, Color tint, float uvScale) {
    MaterialState s;
    s.texture = texture;
    s.tint = tint;
    s.uvScale[0] = s.uvScale[1] = uvScale;
    s.shaded = true;
    s.mode = MaterialState::Mode::Opaque;
    draw(mesh, 0, p_->meshes[std::size_t(mesh)].count, s, world);
}
// Orig: fnx_dx7.dll 0x100011D0 (opaque / cutout), 0x10001300 (blended)
void Renderer::draw(int mesh, std::uint32_t first, std::uint32_t count, const MaterialState& s, const Mat4& world) {
    auto& p = *p_;
    const bool blended = s.mode == MaterialState::Mode::Blended, cutout = s.mode == MaterialState::Mode::Cutout;
    const ObjectCB cb{world, s.tint, {0, s.shaded ? 1.0f : 0.0f, cutout ? 0.1f : 0.0f, blended && s.dstBlend == 2 ? 1.0f : 0.0f},
                      {s.uvScale[0], s.uvScale[1], s.uvOffset[0], s.uvOffset[1]}};
    p.ctx->OMSetDepthStencilState(p.flat ? p.depthHud.Get() : blended ? p.depthRead.Get() : p.depthWorld.Get(), 0);
    ID3D11BlendState* blend = blended ? p.blendState(s.srcBlend, s.dstBlend) : cutout ? p.blendState(5, 6) : nullptr;
    p.ctx->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
    p.ctx->RSSetState(s.twoSided ? p.raster.Get() : p.rasterFront.Get());
    p.ctx->PSSetSamplers(0, 1, p.samplers[std::size_t(s.addressU - 1 + 3 * (s.addressV - 1))].GetAddressOf());
    p.upload(p.objectCB.Get(), &cb, sizeof cb);
    const auto& m = p.meshes[std::size_t(mesh)];
    const UINT stride = sizeof(Vertex), offset = 0;
    p.ctx->IASetVertexBuffers(0, 1, m.vb.GetAddressOf(), &stride, &offset);
    p.ctx->IASetIndexBuffer(m.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    p.ctx->PSSetShaderResources(0, 1, p.textures[std::size_t(s.texture < 0 ? p.white : s.texture)].GetAddressOf());
    p.ctx->DrawIndexed(count, first, 0);
}
void Renderer::overlay(const Mat4& viewProjection) {
    auto& p = *p_;
    p.ctx->OMSetDepthStencilState(p.depthHud.Get(), 0);
    p.smooth();
    p.flat = true;
    p.frame.viewProj = viewProjection;
    p.frame.range[2] = 0;
    p.frame.range[3] = 1;  // brightness is for the world
    p.upload(p.frameCB.Get(), &p.frame, sizeof p.frame);
}
void Renderer::hudRect(Rect r, Color c) {
    auto& p = *p_;
    if (p.hud.size() + 6 > kMaxHud) return;
    const float x0 = r.x / float(p.width) * 2 - 1, x1 = (r.x + r.w) / float(p.width) * 2 - 1;
    const float y0 = 1 - r.y / float(p.height) * 2, y1 = 1 - (r.y + r.h) / float(p.height) * 2;
    for (const auto& [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}})
        p.hud.push_back({x, y, c});
}
void Renderer::hudTriangle(const std::array<std::array<float, 2>, 3>& corners, Color c) {
    auto& p = *p_;
    if (p.hud.size() + 3 > kMaxHud) return;
    for (const auto& [x, y] : corners) p.hud.push_back({x / float(p.width) * 2 - 1, 1 - y / float(p.height) * 2, c});
}
void Renderer::flushHud() {
    auto& p = *p_;
    if (!p.hud.empty()) {
        p.upload(p.hudVB.Get(), p.hud.data(), p.hud.size() * sizeof(HudVertex));
        const UINT stride = sizeof(HudVertex), offset = 0;
        p.ctx->IASetVertexBuffers(0, 1, p.hudVB.GetAddressOf(), &stride, &offset);
        p.ctx->IASetInputLayout(p.layoutHud.Get());
        p.ctx->VSSetShader(p.vsHud.Get(), nullptr, 0);
        p.ctx->PSSetShader(p.psHud.Get(), nullptr, 0);
        p.ctx->OMSetDepthStencilState(p.depthHud.Get(), 0);
        p.ctx->OMSetBlendState(p.blendState(5, 6), nullptr, 0xFFFFFFFF);
        p.ctx->RSSetState(p.raster.Get());
        p.ctx->Draw(UINT(p.hud.size()), 0);
        p.hud.clear();
        p.ctx->IASetInputLayout(p.layoutWorld.Get());
        p.ctx->VSSetShader(p.vsWorld.Get(), nullptr, 0);
        p.ctx->PSSetShader(p.psWorld.Get(), nullptr, 0);
    }
}
void Renderer::end(bool vsync) {
    auto& p = *p_;
    if (!p.smoothed && p.video.smaa) p.ctx->OMSetDepthStencilState(p.depthHud.Get(), 0), p.smooth();
    flushHud();
    ComPtr<ID3D11Texture2D> back;
    check(p.swap->GetBuffer(0, IID_PPV_ARGS(&back)), "GetBuffer");
    if (p.samples > 1) p.ctx->ResolveSubresource(back.Get(), 0, p.color.Get(), 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    else p.ctx->CopyResource(back.Get(), p.color.Get());
    const HRESULT hr = p.swap->Present(vsync ? 1 : 0, !vsync && p.tearing ? UINT(DXGI_PRESENT_ALLOW_TEARING) : 0);
    check(hr, "Present");
}
std::vector<std::uint32_t> Renderer::screenshot(int& w, int& h) {
    auto& p = *p_;
    D3D11_TEXTURE2D_DESC d{};
    p.color->GetDesc(&d);
    d.SampleDesc.Count = 1;
    d.BindFlags = 0;
    ComPtr<ID3D11Texture2D> resolved, staging;
    check(p.device->CreateTexture2D(&d, nullptr, &resolved), "screenshot");
    if (p.samples > 1) p.ctx->ResolveSubresource(resolved.Get(), 0, p.color.Get(), 0, d.Format);
    else p.ctx->CopyResource(resolved.Get(), p.color.Get());
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(p.device->CreateTexture2D(&d, nullptr, &staging), "screenshot");
    p.ctx->CopyResource(staging.Get(), resolved.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    check(p.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m), "screenshot map");
    w = p.width;
    h = p.height;
    std::vector<std::uint32_t> out(std::size_t(w) * std::size_t(h));
    for (int y = 0; y < h; ++y)
        std::memcpy(&out[std::size_t(y) * std::size_t(w)], static_cast<const char*>(m.pData) + std::size_t(y) * m.RowPitch,
                    std::size_t(w) * 4);
    p.ctx->Unmap(staging.Get(), 0);
    return out;
}
}  // namespace et
