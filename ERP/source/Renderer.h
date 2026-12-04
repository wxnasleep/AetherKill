#pragma once
#include "FxMath.h"
#include "Config.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <array>
#include <string>
#include <vector>

namespace ak {
struct Vertex { float x,y,z,rhw; DWORD color; float u,v; };
class Renderer {
public:
    bool Initialize(IDirect3DDevice9* device);
    void Lost();
    void Reset();
    void Begin(bool keepStats=false);
    void Billboard(Vec3 position,float size,Color color,float alpha,float aspect=1.f,float rotation=0.f);
    void Triangle(const std::array<Vec3,3>& points,Color color,float alpha);
    void Surface(const std::array<Vec3,3>& points,Color color,float alpha=1.f);
    void Render(const Config& config);
    const std::string& Status() const {return status_;}
    size_t VertexCount() const {return vertexCount_;}
private:
    template<class T> using Com=Microsoft::WRL::ComPtr<T>;
    IDirect3DDevice9* device_{};
    Com<IDirect3DStateBlock9> state_;
    Com<IDirect3DPixelShader9> soft_,shard_,solid_,blur_,composite_,mask_;
    Com<IDirect3DTexture9> visibility_;
    Com<IDirect3DSurface9> visibilityMsaa_;
    D3DSURFACE_DESC visibilityDepth_{};
    std::array<Com<IDirect3DTexture9>,2> bloom_;
    std::array<Com<IDirect3DSurface9>,2> bloomMsaa_;
    D3DSURFACE_DESC bloomDepth_{};
    std::vector<std::pair<float,uint32_t>> sortKeys_;
    std::vector<Vertex> sortScratch_;
    std::vector<Vertex> softVertices_,shardVertices_,surfaceVertices_,scaled_;
    UINT width_{},height_{},bloomWidth_{},bloomHeight_{};
    bool targetsFailed_=false;
    size_t vertexCount_{};
    std::string status_="Рендер ещё не инициализирован";
    bool Targets(UINT width,UINT height,const D3DSURFACE_DESC& depth);
    bool ResolveBloom(size_t index,IDirect3DSurface9* destination);
    bool Visibility(IDirect3DSurface9* depth,const D3DVIEWPORT9& viewport);
    void States();
    void Draw(const std::vector<Vertex>& vertices,IDirect3DPixelShader9* shader,float scale=1.f);
    void Quad(IDirect3DTexture9* texture,IDirect3DPixelShader9* shader,UINT width,UINT height);
};
IDirect3DDevice9* GameDevice();
void FlushGameRenderState();
}
