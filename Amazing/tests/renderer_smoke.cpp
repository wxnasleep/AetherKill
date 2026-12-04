// Offscreen D3D9 check. It uses a projection stub, not a running GTA process.
#include "Renderer.h"
#include <RenderWare.h>
#include <CSprite.h>
#include <CDraw.h>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <cstring>

using Microsoft::WRL::ComPtr;
static IDirect3DDevice9* testDevice;
static bool pendingAmbient=false;
static float nearClip=.1f,farClip=100.f;
float& CDraw::ms_fNearClipZ=nearClip;
float& CDraw::ms_fFarClipZ=farClip;
void* RwD3D9GetCurrentD3DDevice() {return testDevice;}
void ak::FlushGameRenderState() {if(pendingAmbient){testDevice->SetRenderState(D3DRS_AMBIENT,0xFF335577);pendingAmbient=false;}}
bool CSprite::CalcScreenCoors(const RwV3d& p,RwV3d* out,float* w,float* h,bool,bool) {
    const float z=6.f+p.y;if(z<=nearClip)return false;
    *out={320.f+p.x*140.f/z,240.f-p.z*140.f/z,z};*w=*h=140.f/z;return true;
}
static void Check(bool ok,const char* name) {if(!ok){std::cerr<<"FAIL: "<<name<<'\n';std::exit(1);}}
static void ShadowFrame(IDirect3DDevice9* device,ak::Renderer& renderer,bool hidden) {
    Check(SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0x7F102030,hidden?.2f:1.f,0x5A)),"Seed game depth and stencil shadow mask");
    Check(SUCCEEDED(device->BeginScene()),"Shadow preservation scene");
    device->SetRenderState(D3DRS_LIGHTING,TRUE);device->SetRenderState(D3DRS_AMBIENT,0xFF112233);
    D3DMATERIAL9 material{};material.Ambient={.2f,.3f,.4f,1};material.Diffuse={.5f,.6f,.7f,1};device->SetMaterial(&material);
    const float constants[]={.17f,.29f,.41f,.53f};device->SetPixelShaderConstantF(0,constants,1);
    pendingAmbient=true;
    renderer.Begin();renderer.Billboard({0,0,0},1.f,{1,.5f,.2f},.7f);
    renderer.Surface({ak::Vec3{-4,0,4},ak::Vec3{4,0,4},ak::Vec3{0,0,-4}},{.2f,.4f,.8f},.6f);
    ak::Config config;renderer.Render(config);
    DWORD state=0;device->GetRenderState(D3DRS_LIGHTING,&state);Check(state==1u,"Ambient lighting remains enabled after effect rendering");
    device->GetRenderState(D3DRS_AMBIENT,&state);Check(!pendingAmbient&&state==0xFF335577,"Deferred RenderWare ambient state is flushed before saving and restored afterwards");
    D3DMATERIAL9 restored{};device->GetMaterial(&restored);Check(std::memcmp(&material,&restored,sizeof(material))==0,"Ambient material restored");
    float restoredConstants[4]{};device->GetPixelShaderConstantF(0,restoredConstants,1);Check(std::memcmp(constants,restoredConstants,sizeof(constants))==0,"Ambient shader constants restored");
    device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);device->SetTexture(0,nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetRenderState(D3DRS_LIGHTING,FALSE);device->SetRenderState(D3DRS_FOGENABLE,FALSE);
    device->SetRenderState(D3DRS_ZENABLE,TRUE);device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);device->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,7);device->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    device->SetRenderState(D3DRS_STENCILENABLE,TRUE);device->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_EQUAL);device->SetRenderState(D3DRS_STENCILREF,0x5A);
    device->SetRenderState(D3DRS_STENCILMASK,0xFF);device->SetRenderState(D3DRS_STENCILWRITEMASK,0);
    device->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_KEEP);device->SetRenderState(D3DRS_STENCILFAIL,D3DSTENCILOP_KEEP);device->SetRenderState(D3DRS_STENCILZFAIL,D3DSTENCILOP_KEEP);
    ak::Vertex probe[]={{-.5f,-.5f,hidden?.1f:.99f,1,0xFFFF0000,0,0},{639.5f,-.5f,hidden?.1f:.99f,1,0xFFFF0000,0,0},{639.5f,479.5f,hidden?.1f:.99f,1,0xFFFF0000,0,0},{-.5f,479.5f,hidden?.1f:.99f,1,0xFFFF0000,0,0}};
    Check(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLEFAN,2,probe,sizeof(ak::Vertex))),"Shadow stencil and depth probe");
    if(hidden){for(auto& vertex:probe){vertex.z=.3f;vertex.color=0xFF00FF00;}device->DrawPrimitiveUP(D3DPT_TRIANGLEFAN,2,probe,sizeof(ak::Vertex));}
    device->EndScene();
    ComPtr<IDirect3DSurface9> target,copy;device->GetRenderTarget(0,target.GetAddressOf());D3DSURFACE_DESC desc{};target->GetDesc(&desc);
    if(desc.MultiSampleType!=D3DMULTISAMPLE_NONE){ComPtr<IDirect3DSurface9> resolved;Check(SUCCEEDED(device->CreateRenderTarget(desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,resolved.GetAddressOf(),nullptr)),"Shadow readback target");Check(SUCCEEDED(device->StretchRect(target.Get(),nullptr,resolved.Get(),nullptr,D3DTEXF_NONE)),"Shadow readback resolve");target=resolved;}
    Check(SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,copy.GetAddressOf(),nullptr)),"Shadow readback surface");
    Check(SUCCEEDED(device->GetRenderTargetData(target.Get(),copy.Get())),"Shadow readback");D3DLOCKED_RECT lock{};copy->LockRect(&lock,nullptr,D3DLOCK_READONLY);
    bool intact=true;for(UINT y=1;y+1<desc.Height;++y)for(UINT x=1;x+1<desc.Width;++x){const auto* p=static_cast<const uint8_t*>(lock.pBits)+y*lock.Pitch+x*4;intact&=p[0]==0&&p[1]==0&&p[2]==255;if(desc.Format==D3DFMT_A8R8G8B8)intact&=p[3]==0x7F;}
    copy->UnlockRect();Check(intact,"Visible and hidden effects leave game depth and stencil shadow contents intact");
}
static uint64_t OcclusionFrame(IDirect3DDevice9* device,ak::Renderer& renderer,bool fullWall,bool bloom) {
    device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xFF000000,1,0);
    Check(SUCCEEDED(device->BeginScene()),"Occlusion scene");
    device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);device->SetTexture(0,nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetRenderState(D3DRS_ZENABLE,TRUE);device->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);device->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    const float right=fullWall?639.5f:319.5f;
    ak::Vertex wall[]={{-.5f,-.5f,.2f,1,0xFF000000,0,0},{right,-.5f,.2f,1,0xFF000000,0,0},{right,479.5f,.2f,1,0xFF000000,0,0},{-.5f,479.5f,.2f,1,0xFF000000,0,0}};
    Check(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLEFAN,2,wall,sizeof(ak::Vertex))),"Opaque foreground wall");
    renderer.Begin();renderer.Billboard({0,0,0},1.5f,{.1f,.2f,.4f},.35f);
    renderer.Triangle({ak::Vec3{-1,0,1},ak::Vec3{1,0,1},ak::Vec3{0,0,-1}},{.1f,.2f,.4f},.2f);
    ak::Config config;config.occlusion=false;config.bloom=bloom;config.bloomStrength=3;config.bloomRadius=4;renderer.Render(config);
    device->EndScene();
    ComPtr<IDirect3DSurface9> target,copy;device->GetRenderTarget(0,target.GetAddressOf());
    D3DSURFACE_DESC desc{};target->GetDesc(&desc);
    if(desc.MultiSampleType!=D3DMULTISAMPLE_NONE) {
        ComPtr<IDirect3DSurface9> resolved;
        Check(SUCCEEDED(device->CreateRenderTarget(desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,resolved.GetAddressOf(),nullptr)),"MSAA readback target");
        Check(SUCCEEDED(device->StretchRect(target.Get(),nullptr,resolved.Get(),nullptr,D3DTEXF_NONE)),"MSAA readback resolve");target=resolved;
    }
    Check(SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,copy.GetAddressOf(),nullptr)),"Occlusion readback surface");
    Check(SUCCEEDED(device->GetRenderTargetData(target.Get(),copy.Get())),"Occlusion readback");
    D3DLOCKED_RECT lock{};Check(SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"Occlusion readback lock");
    uint64_t hidden=0,visible=0;
    for(UINT y=0;y<desc.Height;++y)for(UINT x=0;x<desc.Width;++x) {
        const auto* p=static_cast<const uint8_t*>(lock.pBits)+y*lock.Pitch+x*4;
        if(fullWall||x<320)hidden+=p[0]+p[1]+p[2];else visible+=p[0]+p[1]+p[2];
    }
    copy->UnlockRect();Check(hidden==0,"Opaque wall hides every particle and bloom pixel, including blurred spill at its edge");
    if(!fullWall)Check(visible>1000,"Unoccluded effect remains visible next to the wall");
    return visible;
}
static uint64_t Readback(IDirect3DDevice9* device) {
    ComPtr<IDirect3DSurface9> target,copy;device->GetRenderTarget(0,target.GetAddressOf());D3DSURFACE_DESC desc{};target->GetDesc(&desc);
    Check(SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,copy.GetAddressOf(),nullptr)),"Readback surface");
    Check(SUCCEEDED(device->GetRenderTargetData(target.Get(),copy.Get())),"D3D9 readback");
    D3DLOCKED_RECT lock{};Check(SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"Readback lock");
    uint64_t luminance=0;
    BITMAPFILEHEADER file{};file.bfType=0x4D42;file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);file.bfSize=file.bfOffBits+desc.Width*desc.Height*4;
    BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=desc.Width;info.biHeight=-static_cast<LONG>(desc.Height);info.biPlanes=1;info.biBitCount=32;info.biCompression=BI_RGB;
    std::ofstream bmp("build/gpu/renderer-smoke.bmp",std::ios::binary);bmp.write(reinterpret_cast<const char*>(&file),sizeof(file));bmp.write(reinterpret_cast<const char*>(&info),sizeof(info));
    for(UINT y=0;y<desc.Height;++y) {
        const auto* row=static_cast<const uint8_t*>(lock.pBits)+y*lock.Pitch;
        if(y==220) {
            Check(row[239*4+1]>200&&row[239*4]<30&&row[239*4+2]<30,"Solid surface fills its interior without wire edges");
            Check(row[250*4]+row[250*4+1]+row[250*4+2]<10,"Opaque black surface occludes the filled model");
        }
        for(UINT x=0;x<desc.Width;++x)luminance+=row[x*4]+row[x*4+1]+row[x*4+2];
        bmp.write(reinterpret_cast<const char*>(row),desc.Width*4);
    }
    copy->UnlockRect();Check(luminance>100000,"Shader particles produce visible pixels");
    std::cout<<"Rendered luminance: "<<luminance<<'\n';
    return luminance;
}
int main() {
    WNDCLASSW wc{};wc.lpfnWndProc=&DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"AetherKillOffscreenCheck";
    Check(RegisterClassW(&wc)!=0,"Hidden render window class");
    HWND window=CreateWindowW(wc.lpszClassName,L"AetherKill check",WS_POPUP,0,0,640,480,nullptr,nullptr,wc.hInstance,nullptr);
    Check(window!=nullptr,"Hidden render window");
    ComPtr<IDirect3D9> d3d;d3d.Attach(Direct3DCreate9(D3D_SDK_VERSION));Check(bool(d3d),"Direct3D9 runtime");
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;
    pp.BackBufferWidth=640;pp.BackBufferHeight=480;pp.BackBufferFormat=D3DFMT_UNKNOWN;pp.EnableAutoDepthStencil=TRUE;pp.AutoDepthStencilFormat=D3DFMT_D16;
    pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> device;
    HRESULT created=d3d->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,device.GetAddressOf());
    if(FAILED(created)) {
        std::cout<<"HAL unavailable (HRESULT 0x"<<std::hex<<created<<std::dec<<"); trying the SDK reference rasterizer\n";
        created=d3d->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_REF,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,device.GetAddressOf());
    }
    if(FAILED(created)) {
        std::cout<<"SKIP: no offscreen D3D9 device in this session (HRESULT 0x"<<std::hex<<created<<std::dec<<")\n";
        DestroyWindow(window);UnregisterClassW(wc.lpszClassName,wc.hInstance);return 2;
    }
    testDevice=device.Get();ak::Renderer renderer;Check(renderer.Initialize(device.Get()),"Embedded shaders and state block");
    ComPtr<IDirect3DVertexBuffer9> vb;Check(SUCCEEDED(device->CreateVertexBuffer(256,0,D3DFVF_XYZ|D3DFVF_DIFFUSE,D3DPOOL_DEFAULT,vb.GetAddressOf(),nullptr)),"Saved stream buffer");
    uint64_t baseline=0;
    for(int pass=0;pass<2;++pass) {
        device->SetStreamSource(0,vb.Get(),0,16);device->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);device->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
        device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);device->SetPixelShader(nullptr);
        // A previous graphics pass must not turn particles or bloom quads into outlines.
        const DWORD fill=pass?D3DFILL_WIREFRAME:D3DFILL_SOLID,shade=pass?D3DSHADE_FLAT:D3DSHADE_GOURAUD;
        const DWORD clipping=pass?FALSE:TRUE;
        device->SetRenderState(D3DRS_FILLMODE,fill);device->SetRenderState(D3DRS_SHADEMODE,shade);
        device->SetRenderState(D3DRS_CLIPPING,clipping);
        device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xFF000000,1,0);
        Check(SUCCEEDED(device->BeginScene()),"BeginScene");renderer.Begin();
        ak::Random random{12345};
        for(int i=0;i<900;++i) {
            ak::Vec3 p{random.Signed()*3.f,random.Signed(),random.Signed()*3.f};
            renderer.Billboard(p,.035f,{.15f,.5f,1.f},.8f);
        }
        renderer.Billboard({0,0,0},.8f,{.25f,.5f,1.f},.7f);
        renderer.Billboard({0,0,0},.1f,{.7f,.85f,1.f},.9f,25.f,ak::Pi*.5f);
        renderer.Triangle({ak::Vec3{-1,0,1},ak::Vec3{1,0,1},ak::Vec3{0,0,-1}},{.8f,.15f,.9f},.7f);
        ak::Config config;renderer.Render(config);
        const auto firstGroupVertices=renderer.VertexCount();
        renderer.Begin(true);renderer.Render(config.RenderConfig(1));
        Check(renderer.VertexCount()==firstGroupVertices,"Empty variation preserves earlier submissions");
        renderer.Begin(true);
        renderer.Triangle({ak::Vec3{-2,0,.7f},ak::Vec3{-1.5f,0,.7f},ak::Vec3{-1.75f,0,.2f}},{1.f,.4f,.15f},.5f);
        auto secondGroup=config.RenderConfig(2);secondGroup.bloom=false;renderer.Render(secondGroup);
        Check(renderer.VertexCount()==firstGroupVertices+3,"Independent variation batches share the frame and retain diagnostics");
        renderer.Begin(true);
        renderer.Surface({ak::Vec3{-4,0,2},ak::Vec3{-2,0,2},ak::Vec3{-2,0,0}},{0,1,0});
        renderer.Surface({ak::Vec3{-4,0,2},ak::Vec3{-2,0,0},ak::Vec3{-4,0,0}},{0,1,0});
        renderer.Surface({ak::Vec3{-3.6f,0,.5f},ak::Vec3{-2.4f,0,.5f},ak::Vec3{-3,0,1.5f}},{0,0,0});
        renderer.Render(secondGroup);
        DWORD value=0;device->GetRenderState(D3DRS_ALPHABLENDENABLE,&value);Check(value==FALSE,"Alpha blend state restored");
        device->GetRenderState(D3DRS_ZWRITEENABLE,&value);Check(value==1u,"Depth write state restored");
        device->GetRenderState(D3DRS_SRCBLEND,&value);Check(value==D3DBLEND_SRCALPHA,"Blend factor restored");
        device->GetRenderState(D3DRS_FILLMODE,&value);Check(value==fill,"Fill mode restored");
        device->GetRenderState(D3DRS_SHADEMODE,&value);Check(value==shade,"Shade mode restored");
        device->GetRenderState(D3DRS_CLIPPING,&value);Check(value==clipping,"Clipping state restored");
        device->GetFVF(&value);Check(value==(D3DFVF_XYZ|D3DFVF_DIFFUSE),"FVF restored");
        ComPtr<IDirect3DVertexBuffer9> saved;UINT offset=0,stride=0;
        device->GetStreamSource(0,saved.GetAddressOf(),&offset,&stride);Check(saved.Get()==vb.Get()&&stride==16,"DrawPrimitiveUP stream restored");saved.Reset();
        ComPtr<IDirect3DPixelShader9> ps;device->GetPixelShader(ps.GetAddressOf());Check(!ps,"Pixel shader restored");
        device->EndScene();const auto luminance=Readback(device.Get());
        if(pass==0)baseline=luminance;
        else Check(luminance>=baseline*0.95&&luminance<=baseline*1.05,"Solid particle output survives inherited wireframe state");
        renderer.Lost();device->SetStreamSource(0,nullptr,0,0);vb.Reset();
        if(pass==0) {
            Check(SUCCEEDED(device->Reset(&pp)),"Device reset after releasing default-pool resources");
            Check(SUCCEEDED(device->CreateVertexBuffer(256,0,D3DFVF_XYZ|D3DFVF_DIFFUSE,D3DPOOL_DEFAULT,vb.GetAddressOf(),nullptr)),"Stream buffer after reset");
            Check(renderer.Initialize(device.Get()),"Shaders recreated after reset");
        }
    }
    const auto plain=OcclusionFrame(device.Get(),renderer,false,false);
    const auto glow=OcclusionFrame(device.Get(),renderer,false,true);
    Check(glow>plain*1.05,"Bloom remains active on visible pixels while clipping against the world");
    OcclusionFrame(device.Get(),renderer,true,true);
    D3DCAPS9 caps{};device->GetDeviceCaps(&caps);
    D3DFORMAT targetFormat{};{ComPtr<IDirect3DSurface9> target;device->GetRenderTarget(0,target.GetAddressOf());D3DSURFACE_DESC desc{};target->GetDesc(&desc);targetFormat=desc.Format;}
    if(SUCCEEDED(d3d->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT,caps.DeviceType,targetFormat,TRUE,D3DMULTISAMPLE_2_SAMPLES,nullptr))&&
       SUCCEEDED(d3d->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT,caps.DeviceType,D3DFMT_D16,TRUE,D3DMULTISAMPLE_2_SAMPLES,nullptr))) {
        renderer.Lost();device->SetTexture(0,nullptr);device->SetTexture(1,nullptr);
        pp.MultiSampleType=D3DMULTISAMPLE_2_SAMPLES;
        Check(SUCCEEDED(device->Reset(&pp)),"Switch to MSAA for occlusion regression");
        const auto msaaPlain=OcclusionFrame(device.Get(),renderer,false,false);
        const auto msaaGlow=OcclusionFrame(device.Get(),renderer,false,true);
        Check(msaaGlow>msaaPlain*1.05,"Depth-clipped bloom remains active with MSAA");
        OcclusionFrame(device.Get(),renderer,true,true);
        std::cout<<"PASS: strict world occlusion with and without MSAA\n";
    }
    for(auto samples:{D3DMULTISAMPLE_NONE,D3DMULTISAMPLE_2_SAMPLES}) {
        if(FAILED(d3d->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT,caps.DeviceType,D3DFMT_D24S8,TRUE,samples,nullptr)))continue;
        renderer.Lost();device->SetTexture(0,nullptr);device->SetTexture(1,nullptr);
        pp.MultiSampleType=samples;pp.AutoDepthStencilFormat=D3DFMT_D24S8;pp.Flags=D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL;
        Check(SUCCEEDED(device->Reset(&pp)),"Discardable stencil depth buffer for shadow regression");
        ComPtr<IDirect3DSurface9> original,alphaTarget;device->GetRenderTarget(0,original.GetAddressOf());
        Check(SUCCEEDED(device->CreateRenderTarget(640,480,D3DFMT_A8R8G8B8,samples,0,FALSE,alphaTarget.GetAddressOf(),nullptr)),"Scene alpha target for ambient regression");
        device->SetRenderTarget(0,alphaTarget.Get());
        ShadowFrame(device.Get(),renderer,false);ShadowFrame(device.Get(),renderer,true);
        device->SetRenderTarget(0,original.Get());
    }
    std::cout<<"PASS: ambient state and discardable depth/stencil shadows preserved\n";
    renderer.Lost();device.Reset();testDevice=nullptr;d3d.Reset();DestroyWindow(window);UnregisterClassW(wc.lpszClassName,wc.hInstance);
    std::cout<<"PASS: offscreen D3D9 rendering, state restoration, device reset\n";
}
