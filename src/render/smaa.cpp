#include "render/smaa.h"

#include <d3dcompiler.h>

#include <cstdio>
#include <stdexcept>
#include <string>

#include "AreaTex.h"
#include "SearchTex.h"
#include "smaa_hlsl.h"  // SMAA.hlsl as bytes, made by CMake

using Microsoft::WRL::ComPtr;

namespace et {
namespace {
void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string("SMAA: ") + what);
}
// What SMAA.hlsl leaves to whoever uses it, with the samplers in fixed places.
constexpr char kBefore[] = R"(
cbuffer Metrics : register(b2) { float4 metrics; };
SamplerState LinearSampler : register(s0);
SamplerState PointSampler : register(s1);
#define SMAA_RT_METRICS metrics
#define SMAA_PRESET_HIGH
#define SMAA_CUSTOM_SL
#define SMAATexture2D(tex) Texture2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)
#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)
#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)
#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#define mad(a, b, c) ((a) * (b) + (c))  // Wine's compiler does not know it
)";
constexpr char kAfter[] = R"(
Texture2D first : register(t0);
Texture2D second : register(t1);
Texture2D third : register(t2);
void corner(uint id, out float4 pos, out float2 uv) {  // one triangle over everything
    uv = float2((id << 1) & 2, id & 2);
    pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
void vsEdges(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0, out float4 o[3] : TEXCOORD1) {
    corner(id, pos, uv);
    SMAAEdgeDetectionVS(uv, o);
}
float4 psEdges(float4 pos : SV_Position, float2 uv : TEXCOORD0, float4 o[3] : TEXCOORD1) : SV_Target {
    return float4(SMAALumaEdgeDetectionPS(uv, o, first), 0, 0);
}
void vsWeights(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0, out float2 pix : TEXCOORD1,
               out float4 o[3] : TEXCOORD2) {
    corner(id, pos, uv);
    SMAABlendingWeightCalculationVS(uv, pix, o);
}
float4 psWeights(float4 pos : SV_Position, float2 uv : TEXCOORD0, float2 pix : TEXCOORD1, float4 o[3] : TEXCOORD2) : SV_Target {
    return SMAABlendingWeightCalculationPS(uv, pix, o, first, second, third, float4(0, 0, 0, 0));
}
void vsBlend(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0, out float4 o : TEXCOORD1) {
    corner(id, pos, uv);
    SMAANeighborhoodBlendingVS(uv, o);
}
float4 psBlend(float4 pos : SV_Position, float2 uv : TEXCOORD0, float4 o : TEXCOORD1) : SV_Target {
    return SMAANeighborhoodBlendingPS(uv, o, first, second);
}
)";
ComPtr<ID3DBlob> compile(const std::string& source, const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), "smaa", nullptr, nullptr, entry, target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(std::string("SMAA: ") + static_cast<const char*>(errors->GetBufferPointer()));
    check(hr, "D3DCompile");
    return code;
}
}  // namespace

void Smaa::create(ID3D11Device* device) {
    device_ = device;
    const std::string source = std::string(kBefore) + std::string(reinterpret_cast<const char*>(kSmaaHlsl), sizeof kSmaaHlsl) + kAfter;
    const char* names[3][2] = {{"vsEdges", "psEdges"}, {"vsWeights", "psWeights"}, {"vsBlend", "psBlend"}};
    for (int i = 0; i < 3; ++i) {
        const auto v = compile(source, names[i][0], "vs_4_1"), p = compile(source, names[i][1], "ps_4_1");
        check(device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs_[i]), "vertex shader");
        check(device->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps_[i]), "pixel shader");
    }
    D3D11_BUFFER_DESC b{};
    b.ByteWidth = 16;
    b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(device->CreateBuffer(&b, nullptr, &metrics_), "buffer");
    D3D11_SAMPLER_DESC s{};
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    s.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    check(device->CreateSamplerState(&s, &linear_), "sampler");
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    check(device->CreateSamplerState(&s, &point_), "sampler");
    const auto table = [&](UINT w, UINT h, DXGI_FORMAT format, const void* bytes, UINT pitch, ComPtr<ID3D11ShaderResourceView>& out) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w;
        d.Height = h;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = format;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const D3D11_SUBRESOURCE_DATA data{bytes, pitch, 0};
        ComPtr<ID3D11Texture2D> t;
        check(device->CreateTexture2D(&d, &data, &t), "table");
        check(device->CreateShaderResourceView(t.Get(), nullptr, &out), "table view");
    };
    table(AREATEX_WIDTH, AREATEX_HEIGHT, DXGI_FORMAT_R8G8_UNORM, areaTexBytes, AREATEX_PITCH, area_);
    table(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, DXGI_FORMAT_R8_UNORM, searchTexBytes, SEARCHTEX_PITCH, search_);
}
Smaa::Target Smaa::target(int width, int height, DXGI_FORMAT format) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = UINT(width);
    d.Height = UINT(height);
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = format;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Target t;
    check(device_->CreateTexture2D(&d, nullptr, &t.texture), "target");
    check(device_->CreateRenderTargetView(t.texture.Get(), nullptr, &t.rtv), "target view");
    check(device_->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv), "source view");
    return t;
}
void Smaa::resize(int width, int height) {
    if (width == width_ && height == height_) return;
    source_ = target(width, height, DXGI_FORMAT_B8G8R8A8_UNORM);
    edges_ = target(width, height, DXGI_FORMAT_R8G8_UNORM);
    weights_ = target(width, height, DXGI_FORMAT_R8G8B8A8_UNORM);
    width_ = width;
    height_ = height;
}
void Smaa::apply(ID3D11DeviceContext* ctx, ID3D11Texture2D* color, ID3D11RenderTargetView* rtv, int width, int height, UINT samples) {
    resize(width, height);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    if (samples > 1) ctx->ResolveSubresource(source_.texture.Get(), 0, color, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    else ctx->CopyResource(source_.texture.Get(), color);
    const float metrics[4] = {1.0f / float(width), 1.0f / float(height), float(width), float(height)}, clear[4] = {};
    ctx->UpdateSubresource(metrics_.Get(), 0, nullptr, metrics, 0, 0);
    ctx->VSSetConstantBuffers(2, 1, metrics_.GetAddressOf());
    ctx->PSSetConstantBuffers(2, 1, metrics_.GetAddressOf());
    ID3D11SamplerState* samplers[] = {linear_.Get(), point_.Get()};
    ctx->PSSetSamplers(0, 2, samplers);
    ctx->IASetInputLayout(nullptr);
    ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    ID3D11ShaderResourceView* none[3] = {};
    const auto pass = [&](int i, ID3D11RenderTargetView* to, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b,
                          ID3D11ShaderResourceView* c) {
        ctx->PSSetShaderResources(0, 3, none);
        ctx->OMSetRenderTargets(1, &to, nullptr);
        ID3D11ShaderResourceView* in[] = {a, b, c};
        ctx->PSSetShaderResources(0, 3, in);
        ctx->VSSetShader(vs_[i].Get(), nullptr, 0);
        ctx->PSSetShader(ps_[i].Get(), nullptr, 0);
        ctx->Draw(3, 0);
    };
    ctx->ClearRenderTargetView(edges_.rtv.Get(), clear);  // the first pass leaves out what has no edge
    ctx->ClearRenderTargetView(weights_.rtv.Get(), clear);
    pass(0, edges_.rtv.Get(), source_.srv.Get(), nullptr, nullptr);
    pass(1, weights_.rtv.Get(), edges_.srv.Get(), area_.Get(), search_.Get());
    pass(2, rtv, source_.srv.Get(), weights_.srv.Get(), nullptr);
    ctx->PSSetShaderResources(0, 3, none);
}
}  // namespace et
