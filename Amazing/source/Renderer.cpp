#include "Renderer.h"
#include <RenderWare.h>
#include <CSprite.h>
#include <CDraw.h>
#include "generated/SoftParticle.h"
#include "generated/Shard.h"
#include "generated/Solid.h"
#include "generated/Mask.h"
#include "generated/Blur.h"
#include "generated/Composite.h"
#include <cstring>

namespace ak {
IDirect3DDevice9* GameDevice() {return static_cast<IDirect3DDevice9*>(RwD3D9GetCurrentD3DDevice());}
static DWORD Packed(Color c,float alpha) {
    return D3DCOLOR_ARGB(static_cast<unsigned>(Saturate(alpha)*255.f),static_cast<unsigned>(Saturate(c.r)*255.f),static_cast<unsigned>(Saturate(c.g)*255.f),static_cast<unsigned>(Saturate(c.b)*255.f));
}
static bool Project(Vec3 p,Vertex& out,float* scaleX=nullptr,float* scaleY=nullptr) {
    if(!Finite(p)) return false;
    RwV3d projected{};float x=0,y=0;
    if(!CSprite::CalcScreenCoors({p.x,p.y,p.z},&projected,&x,&y,true,false)) return false;
    const float nearZ=std::max(0.01f,CDraw::ms_fNearClipZ),farZ=std::max(nearZ+1.f,CDraw::ms_fFarClipZ);
    if(projected.z<=nearZ+0.01f || !std::isfinite(projected.x)||!std::isfinite(projected.y)) return false;
    out.x=projected.x;out.y=projected.y;out.rhw=1.f/projected.z;
    out.z=Saturate(farZ/(farZ-nearZ)-farZ*nearZ/(farZ-nearZ)*out.rhw);
    if(scaleX) *scaleX=x;if(scaleY) *scaleY=y;return true;
}
bool Renderer::Initialize(IDirect3DDevice9* device) {
    if(!device) return false;
    if(device_!=device) {Lost();device_=device;}
    if(soft_&&state_) return true;
    D3DCAPS9 caps{};device->GetDeviceCaps(&caps);
    if(caps.PixelShaderVersion<D3DPS_VERSION(3,0)) {status_="Требуется Shader Model 3.0";return false;}
    if(FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_SoftParticle),soft_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_Shard),shard_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_Solid),solid_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_Mask),mask_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_Blur),blur_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(AK_Composite),composite_.ReleaseAndGetAddressOf()))
        ||FAILED(device->CreateStateBlock(D3DSBT_ALL,state_.ReleaseAndGetAddressOf()))) {
        Lost();status_="Не удалось создать шейдеры или сохранить состояние D3D9";return false;
    }
    status_="D3D9: светящиеся частицы и размытие свечения";return true;
}
void Renderer::Lost() {
    for(auto& t:bloom_)t.Reset();for(auto& s:bloomMsaa_)s.Reset();bloomDepth_={};visibility_.Reset();visibilityMsaa_.Reset();visibilityDepth_={};state_.Reset();soft_.Reset();shard_.Reset();solid_.Reset();blur_.Reset();composite_.Reset();mask_.Reset();
    width_=height_=0;targetsFailed_=false;
}
void Renderer::Reset() {Lost();}
void Renderer::Begin(bool keepStats) {softVertices_.clear();shardVertices_.clear();surfaceVertices_.clear();if(!keepStats)vertexCount_=0;}
void Renderer::Billboard(Vec3 position,float size,Color color,float alpha,float aspect,float rotation) {
    if(alpha<=0.002f||size<=0) return;
    Vertex center{};float sx=0,sy=0;if(!Project(position,center,&sx,&sy)) return;
    const float w=std::min(sx*size,400.f),h=std::min(sy*size*aspect,1400.f);
    if(w<0.15f || h<0.15f) return;
    const float cs=std::cos(rotation),sn=std::sin(rotation);
    Vertex v[4];const float uv[4][2]={{0,0},{1,0},{1,1},{0,1}};
    const auto tint=Packed(color,alpha);
    for(int i=0;i<4;++i) {
        const float x=(uv[i][0]*2-1)*w,y=(uv[i][1]*2-1)*h;
        v[i]={center.x+x*cs-y*sn,center.y+x*sn+y*cs,center.z,center.rhw,tint,uv[i][0],uv[i][1]};
    }
    for(int i:{0,1,2,0,2,3})softVertices_.push_back(v[i]);
}
void Renderer::Triangle(const std::array<Vec3,3>& points,Color color,float alpha) {
    Vertex v[3]{};if(alpha<=0.002f)return;
    for(int i=0;i<3;++i)if(!Project(points[i],v[i]))return;
    const auto tint=Packed(color,alpha);
    for(int i=0;i<3;++i) {v[i].color=tint;v[i].u=i==0?1.f:0.f;v[i].v=i==1?1.f:0.f;shardVertices_.push_back(v[i]);}
}
void Renderer::Surface(const std::array<Vec3,3>& points,Color color,float alpha) {
    Vertex v[3]{};if(alpha<=0.002f)return;
    for(int i=0;i<3;++i)if(!Project(points[i],v[i]))return;
    for(auto& vertex:v){vertex.color=Packed(color,alpha);surfaceVertices_.push_back(vertex);}
}
bool Renderer::Targets(UINT w,UINT h,const D3DSURFACE_DESC& depth) {
    if(width_!=w||height_!=h||bloomDepth_.Format!=depth.Format||bloomDepth_.MultiSampleType!=depth.MultiSampleType||bloomDepth_.MultiSampleQuality!=depth.MultiSampleQuality) {
        for(auto& t:bloom_)t.Reset();for(auto& s:bloomMsaa_)s.Reset();targetsFailed_=false;
    }
    bloomDepth_=depth;
    width_=w;height_=h;
    const float scale=std::min({.5f,960.f/std::max(1u,w),540.f/std::max(1u,h)});
    bloomWidth_=std::max(1u,static_cast<UINT>(w*scale));bloomHeight_=std::max(1u,static_cast<UINT>(h*scale));
    if(bloom_[0]&&bloom_[1])return true;if(targetsFailed_)return false;
    Com<IDirect3D9> d3d;device_->GetDirect3D(d3d.GetAddressOf());
    D3DDEVICE_CREATION_PARAMETERS creation{};device_->GetCreationParameters(&creation);
    D3DDISPLAYMODE display{};if(!d3d||FAILED(d3d->GetAdapterDisplayMode(creation.AdapterOrdinal,&display)))return false;
    for(auto format:{D3DFMT_A16B16G16R16F,D3DFMT_A8R8G8B8}) {
        if(FAILED(d3d->CheckDepthStencilMatch(creation.AdapterOrdinal,creation.DeviceType,display.Format,format,depth.Format)))continue;
        bool success=true;
        for(size_t i=0;i<bloom_.size();++i) {
            bloom_[i].Reset();bloomMsaa_[i].Reset();
            if(FAILED(device_->CreateTexture(bloomWidth_,bloomHeight_,1,D3DUSAGE_RENDERTARGET,format,D3DPOOL_DEFAULT,bloom_[i].GetAddressOf(),nullptr)))success=false;
            if(depth.MultiSampleType!=D3DMULTISAMPLE_NONE&&FAILED(device_->CreateRenderTarget(bloomWidth_,bloomHeight_,format,depth.MultiSampleType,depth.MultiSampleQuality,FALSE,bloomMsaa_[i].GetAddressOf(),nullptr)))success=false;
        }
        if(success) {status_="D3D9: светящиеся частицы и размытие свечения";return true;}
    }
    for(auto& t:bloom_)t.Reset();for(auto& s:bloomMsaa_)s.Reset();targetsFailed_=true;status_="Частицы работают; не удалось создать буфер свечения";
    Log("Bloom target allocation failed at %ux%u",w,h);return false;
}
bool Renderer::ResolveBloom(size_t index,IDirect3DSurface9* destination) {
    return !bloomMsaa_[index]||SUCCEEDED(device_->StretchRect(bloomMsaa_[index].Get(),nullptr,destination,nullptr,D3DTEXF_NONE));
}
void Renderer::States() {
    device_->SetVertexShader(nullptr);device_->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    device_->SetTexture(0,nullptr);
    device_->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);device_->SetRenderState(D3DRS_SHADEMODE,D3DSHADE_GOURAUD);
    device_->SetRenderState(D3DRS_CLIPPING,TRUE);
    device_->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);device_->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    device_->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);device_->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device_->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);device_->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);
    device_->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);device_->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    device_->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);device_->SetRenderState(D3DRS_LIGHTING,FALSE);
    device_->SetRenderState(D3DRS_COLORVERTEX,TRUE);device_->SetRenderState(D3DRS_FOGENABLE,FALSE);
    device_->SetRenderState(D3DRS_STENCILENABLE,FALSE);device_->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    device_->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);device_->SetRenderState(D3DRS_COLORWRITEENABLE,0xF);
    device_->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);device_->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    device_->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);device_->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    device_->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);device_->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
    device_->SetStreamSourceFreq(0,1);
}
void Renderer::Draw(const std::vector<Vertex>& vertices,IDirect3DPixelShader9* shader,float scale) {
    if(vertices.empty())return;
    device_->SetPixelShader(shader);const Vertex* data=vertices.data();
    if(scale!=1.f) {scaled_=vertices;for(auto& v:scaled_){v.x=(v.x+0.5f)*scale-0.5f;v.y=(v.y+0.5f)*scale-0.5f;}data=scaled_.data();}
    // Stay below older D3D9 driver's per-draw primitive limits.
    for(size_t i=0;i<vertices.size();) {
        const UINT count=static_cast<UINT>(std::min<size_t>(18000,vertices.size()-i));
        device_->DrawPrimitiveUP(D3DPT_TRIANGLELIST,count/3,data+i,sizeof(Vertex));i+=count;
    }
}
void Renderer::Quad(IDirect3DTexture9* texture,IDirect3DPixelShader9* shader,UINT w,UINT h) {
    const float x=static_cast<float>(w)-0.5f,y=static_cast<float>(h)-0.5f;
    Vertex v[]={{-0.5f,-0.5f,0,1,0xFFFFFFFF,0,0},{x,-0.5f,0,1,0xFFFFFFFF,1,0},{x,y,0,1,0xFFFFFFFF,1,1},{-0.5f,y,0,1,0xFFFFFFFF,0,1}};
    device_->SetTexture(0,texture);device_->SetPixelShader(shader);device_->DrawPrimitiveUP(D3DPT_TRIANGLEFAN,2,v,sizeof(Vertex));
}
bool Renderer::Visibility(IDirect3DSurface9* depth,const D3DVIEWPORT9& viewport) {
    D3DSURFACE_DESC desc{};if(!depth||FAILED(depth->GetDesc(&desc))||viewport.X||viewport.Y)return false;
    if(visibilityDepth_.Width!=viewport.Width||visibilityDepth_.Height!=viewport.Height||
        visibilityDepth_.MultiSampleType!=desc.MultiSampleType||visibilityDepth_.MultiSampleQuality!=desc.MultiSampleQuality) {
        visibility_.Reset();visibilityMsaa_.Reset();visibilityDepth_=desc;
        visibilityDepth_.Width=viewport.Width;visibilityDepth_.Height=viewport.Height;
        if(FAILED(device_->CreateTexture(viewport.Width,viewport.Height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,visibility_.GetAddressOf(),nullptr)))return false;
        if(desc.MultiSampleType!=D3DMULTISAMPLE_NONE&&FAILED(device_->CreateRenderTarget(viewport.Width,viewport.Height,D3DFMT_A8R8G8B8,desc.MultiSampleType,desc.MultiSampleQuality,FALSE,visibilityMsaa_.GetAddressOf(),nullptr)))return false;
    }
    if(!visibility_||(desc.MultiSampleType!=D3DMULTISAMPLE_NONE&&!visibilityMsaa_))return false;
    Com<IDirect3DSurface9> surface;visibility_->GetSurfaceLevel(0,surface.GetAddressOf());if(!surface)return false;
    device_->SetTexture(1,nullptr);
    if(FAILED(device_->SetRenderTarget(0,visibilityMsaa_?visibilityMsaa_.Get():surface.Get())))return false;
    device_->SetViewport(&viewport);device_->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0);
    device_->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);device_->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    device_->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    Draw(surfaceVertices_,mask_.Get());Draw(shardVertices_,mask_.Get());Draw(softVertices_,mask_.Get());
    if(visibilityMsaa_)return SUCCEEDED(device_->StretchRect(visibilityMsaa_.Get(),nullptr,surface.Get(),nullptr,D3DTEXF_NONE));
    return true;
}
void Renderer::Render(const Config& config) {
    const auto count=softVertices_.size()+shardVertices_.size()+surfaceVertices_.size();vertexCount_+=count;
    if(!count||!Initialize(GameDevice()))return;
    // Flush deferred RW state before capturing the hardware state we restore.
    FlushGameRenderState();
    if(FAILED(state_->Capture()))return;
    std::array<Com<IDirect3DSurface9>,4> targets;
    Com<IDirect3DSurface9> depth;D3DVIEWPORT9 viewport{};D3DCAPS9 caps{};
    device_->GetDeviceCaps(&caps);const UINT targetCount=std::min<UINT>(4u,caps.NumSimultaneousRTs);
    for(UINT i=0;i<targetCount;++i)device_->GetRenderTarget(i,targets[i].GetAddressOf());
    device_->GetDepthStencilSurface(depth.GetAddressOf());device_->GetViewport(&viewport);
    // Without scene depth there is no reliable way to hide effects behind the world.
    if(!targets[0]||!depth) {state_->Apply();return;}
    D3DSURFACE_DESC depthDesc{};if(FAILED(depth->GetDesc(&depthDesc))){state_->Apply();return;}
    // Painter order gives the filled model self-occlusion without writing into
    // the game's shared depth/stencil data used by ambient and shadow passes.
    {
        // Far to near by the sum of 1/w. Keys are sorted instead of whole triangles, ties keep their order.
        const size_t triangles=surfaceVertices_.size()/3;
        sortKeys_.resize(triangles);
        for(size_t i=0;i<triangles;++i)sortKeys_[i]={surfaceVertices_[i*3].rhw+surfaceVertices_[i*3+1].rhw+surfaceVertices_[i*3+2].rhw,static_cast<uint32_t>(i)};
        std::sort(sortKeys_.begin(),sortKeys_.end());
        sortScratch_.resize(surfaceVertices_.size());
        for(size_t k=0;k<triangles;++k)std::copy_n(surfaceVertices_.data()+static_cast<size_t>(sortKeys_[k].second)*3,3,sortScratch_.data()+k*3);
        surfaceVertices_.swap(sortScratch_);
    }
    for(UINT i=1;i<targetCount;++i)device_->SetRenderTarget(i,nullptr);
    States();
    // The blurred glow switches render targets and breaks the game's ambient occlusion and shadows,
    // so it is disabled in every build. The soft particles and filled surfaces are unaffected.
    const bool bloomVisible=false;
    device_->SetRenderTarget(0,targets[0].Get());device_->SetViewport(&viewport);
    device_->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);device_->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    device_->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);device_->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    device_->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
    Draw(surfaceVertices_,solid_.Get());
    device_->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);device_->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);device_->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
    Draw(shardVertices_,shard_.Get());Draw(softVertices_,soft_.Get());
    if(bloomVisible&&Targets(viewport.Width,viewport.Height,depthDesc)) {
        std::array<Com<IDirect3DSurface9>,2> surfaces;
        for(size_t i=0;i<2;++i)bloom_[i]->GetSurfaceLevel(0,surfaces[i].GetAddressOf());
        device_->SetTexture(0,nullptr);
        if(SUCCEEDED(device_->SetRenderTarget(0,bloomMsaa_[0]?bloomMsaa_[0].Get():surfaces[0].Get()))) {
            D3DVIEWPORT9 bloomViewport{0,0,bloomWidth_,bloomHeight_,0,1};device_->SetViewport(&bloomViewport);
            device_->SetRenderState(D3DRS_ZENABLE,D3DZB_FALSE);device_->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0);
            const float scale=float(bloomWidth_)/viewport.Width;
            device_->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);Draw(surfaceVertices_,solid_.Get(),scale);device_->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);
            Draw(shardVertices_,shard_.Get(),scale);Draw(softVertices_,soft_.Get(),scale);
            bool resolved=ResolveBloom(0,surfaces[0].Get());
            device_->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
            const float radius=config.bloomRadius*scale*2.f;
            float constants[4]={radius/bloomWidth_,0,0,0};
            device_->SetTexture(0,nullptr);device_->SetRenderTarget(0,bloomMsaa_[1]?bloomMsaa_[1].Get():surfaces[1].Get());
            device_->SetPixelShaderConstantF(0,constants,1);Quad(bloom_[0].Get(),blur_.Get(),bloomWidth_,bloomHeight_);
            resolved=ResolveBloom(1,surfaces[1].Get())&&resolved;
            device_->SetTexture(0,nullptr);device_->SetRenderTarget(0,bloomMsaa_[0]?bloomMsaa_[0].Get():surfaces[0].Get());
            constants[0]=0;constants[1]=radius/bloomHeight_;
            device_->SetPixelShaderConstantF(0,constants,1);Quad(bloom_[1].Get(),blur_.Get(),bloomWidth_,bloomHeight_);
            resolved=ResolveBloom(0,surfaces[0].Get())&&resolved;
            device_->SetTexture(0,nullptr);device_->SetRenderTarget(0,targets[0].Get());device_->SetViewport(&viewport);
            device_->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
            constants[0]=constants[1]=0;constants[2]=config.bloomStrength;
            device_->SetTexture(1,visibility_.Get());
            device_->SetSamplerState(1,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);device_->SetSamplerState(1,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
            device_->SetSamplerState(1,D3DSAMP_MINFILTER,D3DTEXF_POINT);device_->SetSamplerState(1,D3DSAMP_MAGFILTER,D3DTEXF_POINT);
            device_->SetSamplerState(1,D3DSAMP_MIPFILTER,D3DTEXF_NONE);device_->SetSamplerState(1,D3DSAMP_SRGBTEXTURE,FALSE);
            device_->SetPixelShaderConstantF(0,constants,1);if(resolved)Quad(bloom_[0].Get(),composite_.Get(),viewport.Width,viewport.Height);
        }
    }
    device_->SetTexture(0,nullptr);device_->SetTexture(1,nullptr);device_->SetRenderTarget(0,targets[0].Get());
    for(UINT i=1;i<targetCount;++i)device_->SetRenderTarget(i,targets[i].Get());
    device_->SetViewport(&viewport);state_->Apply();
}
}
