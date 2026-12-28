#pragma once
#include <d3d11.h>
#include <wrl/client.h>

namespace et {
// Subpixel morphological antialiasing (third_party/smaa) over the finished picture of the world.
class Smaa {
public:
    void create(ID3D11Device* device);  // throws
    // Smooths what `rtv` holds (`color`, with `samples` per pixel) into `rtv` itself. Leaves the
    // targets, shaders, input layout, samplers 0-1 and resources 0-2 for the caller to set again.
    void apply(ID3D11DeviceContext* ctx, ID3D11Texture2D* color, ID3D11RenderTargetView* rtv, int width, int height, UINT samples);

private:
    struct Target {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    };
    void resize(int width, int height);
    Target target(int width, int height, DXGI_FORMAT format);
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_[3];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_[3];
    Microsoft::WRL::ComPtr<ID3D11Buffer> metrics_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_, point_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> area_, search_;
    Target source_, edges_, weights_;
    int width_ = 0, height_ = 0;
};
}  // namespace et
