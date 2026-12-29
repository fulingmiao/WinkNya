#pragma once
#include "widgets.hpp"
#include <d3d11.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include "stamp.h"
#include "stampGreen.h"

namespace qf {
// Called immediately after the normal composition pass with the same
// fullscreen triangle and sampler. Only the small output rectangles blend.
class WidgetLayer {
    using Bitmap=com_ptr<ID3D11Texture2D>;
    using Resource=com_ptr<ID3D11ShaderResourceView>;
    using Item=winrt::Windows::Graphics::Capture::GraphicsCaptureItem;
    using Pool=winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
    using Session=winrt::Windows::Graphics::Capture::GraphicsCaptureSession;
    using Bridge=winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
    static constexpr auto format=winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized;
    struct Texture {
        Bitmap pixel;
        Resource view;
        Dims size{};
        std::shared_ptr<const Image> displayed;
        void resize(ID3D11Device* device,Dims next){
            if(pixel && size.w==next.w && size.h==next.h)return;
            D3D11_TEXTURE2D_DESC d{};
            d.Width=next.w;d.Height=next.h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            Bitmap fresh;Resource srv;
            check_hresult(device->CreateTexture2D(&d,nullptr,fresh.put()));
            check_hresult(device->CreateShaderResourceView(fresh.get(),nullptr,srv.put()));
            pixel=std::move(fresh);view=std::move(srv);size=next;
        }
    };
    struct PetCapture {
        Item item{nullptr};
        Session session{nullptr};
        Pool pool{nullptr};
        winrt::Windows::Graphics::SizeInt32 size{};
        winrt::event_token token{};
        std::shared_ptr<std::atomic<bool>> closed=std::make_shared<std::atomic<bool>>(false);
        Tick started=clockNow();
        Texture frame;
        ~PetCapture(){
            try{if(item && token.value)item.Closed(token);}catch(...){}
            try{if(session)session.Close();}catch(...){}
            try{if(pool)pool.Close();}catch(...){}
        }
        bool update(const Decorations& d,const Bridge& bridge,ID3D11Device* dev,ID3D11DeviceContext* dc){
            DWORD owner{};
            GetWindowThreadProcessId(d.petWindow,&owner);
            if(*closed || owner!=d.petPid || !IsWindowVisible(d.petWindow) || IsIconic(d.petWindow))return false;
            auto supported=[](auto s){return s.Width>=8 && s.Height>=8 && s.Width<=4096 && s.Height<=4096 &&
                int64_t(s.Width)*s.Height<=8'500'000;};
            if(!session){
                if(!validPet(d.petWindow,d.petPid))return false;
                auto factory=winrt::get_activation_factory<Item,IGraphicsCaptureItemInterop>();
                check_hresult(factory->CreateForWindow(d.petWindow,winrt::guid_of<Item>(),winrt::put_abi(item)));
                token=item.Closed([signal=closed](auto&&,auto&&){*signal=true;});
                size=item.Size();
                if(!supported(size))return false;
                pool=Pool::CreateFreeThreaded(bridge,format,2,size);
                session=pool.CreateCaptureSession(item);
                if(auto cursor=session.try_as<winrt::Windows::Graphics::Capture::IGraphicsCaptureSession2>())
                    cursor.IsCursorCaptureEnabled(false);
                session.StartCapture();
            }
            auto fresh=pool.TryGetNextFrame();
            if(!fresh)return bool(frame.view) || clockNow()-started<2500*ms;
            auto sz=fresh.ContentSize();
            if(!supported(sz))return false;
            if(sz.Width!=size.Width || sz.Height!=size.Height){
                fresh.Close();pool.Recreate(bridge,format,2,sz);size=sz;return true;
            }
            auto surface=fresh.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            Bitmap texture;
            check_hresult(surface->GetInterface(__uuidof(ID3D11Texture2D),texture.put_void()));
            frame.resize(dev,{sz.Width,sz.Height});
            D3D11_BOX box{0,0,0,UINT(sz.Width),UINT(sz.Height),1};
            dc->CopySubresourceRegion(frame.pixel.get(),0,0,0,0,texture.get(),0,&box);
            fresh.Close();
            return true;
        }
    };
    std::unique_ptr<PetCapture> pet;
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    ID3D11RenderTargetView* target;
    Dims out;
    com_ptr<ID3D11PixelShader> normal,keyed;
    com_ptr<ID3D11BlendState> blend;
    Texture cache[2];
    SongArt art;
    void draw(Texture& tex,Box b,bool key=false){
        if(!tex.view || b.w<1 || b.h<1)return;
        auto* view=tex.view.get();
        D3D11_VIEWPORT viewport{b.x,b.y,b.w,b.h,0,1};
        context->RSSetViewports(1,&viewport);
        context->OMSetBlendState(blend.get(),nullptr,0xffffffff);
        context->PSSetShader(key?keyed.get():normal.get(),nullptr,0);
        context->OMSetRenderTargets(1,&target,nullptr);
        context->PSSetShaderResources(0,1,&view);
        context->Draw(3,0);
        view=nullptr;
        context->PSSetShaderResources(0,1,&view);
        context->OMSetRenderTargets(0,nullptr,nullptr);
        context->OMSetBlendState(nullptr,nullptr,0xffffffff);
    }
    void drawTile(const WidgetFrame& tile,int index){
        if(!tile.pixels)return;
        auto& cached=cache[index];
        if(cached.displayed!=tile.pixels){
            auto& image=*tile.pixels;
            cached.resize(device,{image.w,image.h});
            context->UpdateSubresource(cached.pixel.get(),0,nullptr,image.bgra.data(),image.w*4,0);
            cached.displayed=tile.pixels;
        }
        draw(cached,widgetBox(out,tile));
    }
public:
    WidgetLayer(ID3D11Device* dev,ID3D11DeviceContext* dc,ID3D11RenderTargetView* rt,Dims size)
        :device(dev),context(dc),target(rt),out(size){
        check_hresult(dev->CreatePixelShader(qf_stamp,sizeof qf_stamp,nullptr,normal.put()));
        check_hresult(dev->CreatePixelShader(qf_stampGreen,sizeof qf_stampGreen,nullptr,keyed.put()));
        D3D11_BLEND_DESC desc{};
        auto& color=desc.RenderTarget[0];
        color.BlendEnable=TRUE;color.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        color.SrcBlend=color.SrcBlendAlpha=D3D11_BLEND_ONE;
        color.DestBlend=color.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
        color.BlendOp=color.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        check_hresult(dev->CreateBlendState(&desc,blend.put()));
    }
    void record(WidgetFeed& feed,const Options& opt,const Bridge& bridge){
        if(!feed.live)return;
        auto& d=opt.extras;
        std::array<WidgetFrame,2> tiles;
        {std::lock_guard lock(feed.guard);tiles=feed.tiles;}
        if(!d.onCanvas)drawTile(tiles[0],0);
        drawTile(tiles[1],1);
        if(d.cat && d.petWindow && !feed.fallback){
            try{
                if(!pet)pet=std::make_unique<PetCapture>();
                if(!pet->update(d,bridge,device,context))feed.fallback=true;
                else if(pet->frame.view){
                    auto gap=cameraClearance(opt,d.padCorner);
                    if(tiles[1].pixels)gap+=int(widgetBox({1000,1000},tiles[1]).h)+8;
                    draw(pet->frame,widgetBox(out,pet->frame.size,d.padCorner,d.size,gap),d.greenScreen);
                }
            }catch(...){feed.fallback=true;}
            if(feed.fallback)pet.reset();
        }
    }
    void compose(const FocusFrame& f){
        drawTile(art.tile(f.song,f.songCorner,f.songSize,f.songOffset),0);
    }
};
} // namespace qf
