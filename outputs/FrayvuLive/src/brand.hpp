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
    ID2D1Brush* color(Ink rgb,float alpha=1)const {
        solid->SetColor(D2D1::ColorF(rgb,alpha));
        return solid;
    }
    void tile(Ink rgb,bool dark)const {
        rt->FillRoundedRectangle({{0,0,100,100},25,25},color(rgb));
        if(dark)rt->DrawRoundedRectangle({{.85f,.85f,99.15f,99.15f},24.15f,24.15f},color(0xffffff,.28f),1.55f);
    }
    void dot(float x,float y,float r,Ink rgb)const {
        rt->FillEllipse({{x,y},r,r},color(rgb));
    }
    void segment(Point a,Point b,float width,Ink rgb)const {
        rt->DrawLine({a.x,a.y},{b.x,b.y},color(rgb),width);
        dot(a.x,a.y,width*.5f,rgb);
        dot(b.x,b.y,width*.5f,rgb);
    }
    void shape(Point start,std::initializer_list<Curve> curves,Ink rgb)const {
        winrt::com_ptr<ID2D1PathGeometry> path;
        winrt::com_ptr<ID2D1GeometrySink> pen;
        winrt::check_hresult(factory->CreatePathGeometry(path.put()));
        winrt::check_hresult(path->Open(pen.put()));
        pen->BeginFigure({start.x,start.y},D2D1_FIGURE_BEGIN_FILLED);
        for(auto& c:curves)pen->AddBezier({{c.x1,c.y1},{c.x2,c.y2},{c.x,c.y}});
        pen->EndFigure(D2D1_FIGURE_END_CLOSED);
        winrt::check_hresult(pen->Close());
        rt->FillGeometry(path.get(),color(rgb));
    }
    void icon(float x,float y,float size,bool live,bool dark,float pixels=0)const {
        D2D1_MATRIX_3X2_F prior;
        rt->GetTransform(&prior);
        using M=D2D1::Matrix3x2F;
        rt->SetTransform(M::Scale(size/100,size/100)*M::Translation(x,y)*prior);
        drawMark(*this,live,dark,pixels>0?pixels:size);
        rt->SetTransform(prior);
    }
};
} // namespace winknya::art
