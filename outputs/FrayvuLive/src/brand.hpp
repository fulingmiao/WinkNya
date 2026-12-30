#pragma once
#include <d2d1.h>
#include <d2d1helper.h>
#include <winrt/base.h>
#include "icon_art.hpp"

namespace winknya::art {
struct Pen {
    ID2D1RenderTarget* rt;
    ID2D1Factory* factory;
    ID2D1SolidColorBrush* solid;
    bool shortcut=false;

    ID2D1Brush* color(Ink rgb,float alpha=1)const {
        solid->SetColor(D2D1::ColorF(rgb,alpha));
        return solid;
    }
    template<class Build>
    winrt::com_ptr<ID2D1PathGeometry> geometry(Build draw)const {
        winrt::com_ptr<ID2D1PathGeometry> path;
        winrt::com_ptr<ID2D1GeometrySink> sink;
        winrt::check_hresult(factory->CreatePathGeometry(path.put()));
        winrt::check_hresult(path->Open(sink.put()));
        draw(sink.get());
        winrt::check_hresult(sink->Close());
        return path;
    }
    void shade(int index,const Palette& palette)const {
        constexpr D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES axes[]{
            {{.10f,.74f},{1,.20f}},{{.15f,.71f},{.88f,.24f}},{{.02f,.89f},{.98f,.20f}}
        };
        const auto& ink=palette.blades[index];
        const D2D1_GRADIENT_STOP stops[]={
            {0,D2D1::ColorF(ink[0])},{.5f,D2D1::ColorF(ink[1])},{1,D2D1::ColorF(ink[2])}
        };
        winrt::com_ptr<ID2D1GradientStopCollection> colors;
        winrt::com_ptr<ID2D1LinearGradientBrush> brush;
        winrt::check_hresult(rt->CreateGradientStopCollection(stops,3,colors.put()));
        winrt::check_hresult(rt->CreateLinearGradientBrush(axes[index],colors.get(),brush.put()));
        // Rotate each gradient with its blade, independent of the ear outline.
        using M=D2D1::Matrix3x2F;
        brush->SetTransform(M::Scale(81.4f,52.35f)*M::Translation(10.163f,43.65f)*
                            M::Rotation(120.f*index,{50,50}));
        auto shape=geometry([index](ID2D1GeometrySink* path){blade(path,index);});
        rt->FillGeometry(shape.get(),brush.get());
    }
    void icon(float x,float y,float size,bool live,bool /*dark*/,float /*pixels*/=0)const {
        D2D1_MATRIX_3X2_F prior;
        rt->GetTransform(&prior);
        struct Restore {
            ID2D1RenderTarget* context;
            D2D1_MATRIX_3X2_F matrix;
            ~Restore(){context->SetTransform(matrix);}
        } restore{rt,prior};
        using M=D2D1::Matrix3x2F;
        // Reserve the lower left for the system arrow only on .lnk files.
        const auto fit=shortcut ? M::Scale(.86f,.86f)*M::Translation(11.3f,7.1f)
                                : M::Scale(.92f,.92f)*M::Translation(4,8.5f);
        rt->SetTransform(fit*M::Scale(size/100,size/100)*M::Translation(x,y)*prior);
        const auto& palette=live?realtime:recorder;
        // Bridge subpixel seams without filling the play cutout.
        rt->DrawEllipse({{50,50},31.8f,31.8f},color(palette.base),27.f);
        for(int i=0;i<3;++i)shade(i,palette);
        auto ears=geometry(earHighlights);
        rt->FillGeometry(ears.get(),color(palette.ear,.88f));
    }
};
} // namespace winknya::art
