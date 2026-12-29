#pragma once
// Small drawing adapter for the shared passive Open XML document reader.
// No Windows Runtime, Direct2D, Office automation or media libraries.
#include "compat.hpp"
#include <objidl.h>
#include <gdiplus.h>
#include <xmllite.h>
#include <filesystem>
#include <stop_token>

namespace qf {
using classic::tr;
using classic::fail;
using std::wstring;
using std::vector;
namespace fs=std::filesystem;
namespace gp=Gdiplus;
struct Dims{int w{},h{};};
struct Box{float x{},y{},w{},h{};};
enum class Align {Left,Center,Right};
struct Image{int w{},h{};vector<BYTE> bgra;};
struct BoardBook{
    int count{};
    bool simplified{};
    virtual Image render(int,Dims)const=0;
    virtual ~BoardBook()=default;
};
std::shared_ptr<BoardBook> simpleOffice(const fs::path&,std::stop_token);

inline void require(HRESULT hr,const wchar_t* text){if(FAILED(hr))fail(text);}
inline void check_hresult(HRESULT hr){require(hr,tr(L"无法读取此文档，请检查是否加密或另存为 PDF。"));}
template<class F> struct Finally{
    F fn;
    ~Finally(){fn();}
};
template<class T> struct com_ptr{
    T* value{};
    com_ptr()=default;
    com_ptr(const com_ptr&)=delete;
    com_ptr(com_ptr&& p)noexcept:value(p.value){p.value=nullptr;}
    ~com_ptr(){if(value)value->Release();}
    T* operator->()const{return value;}
    T* get()const{return value;}
    T** put(){return &value;}
};
inline auto xmlFactory(){
    static const auto factory=[]()->decltype(&CreateXmlReader){
        wchar_t sys[MAX_PATH]{};
        UINT n=GetSystemDirectoryW(sys,MAX_PATH);
        if(!n || n>=MAX_PATH)return nullptr;
        HMODULE dll=LoadLibraryW((wstring(sys)+L"\\xmllite.dll").c_str());
        return dll?std::bit_cast<decltype(&CreateXmlReader)>(GetProcAddress(dll,"CreateXmlReader")):nullptr;
    }();
    return factory;
}
inline Dims contained(double w,double h,Dims bounds){
    double scale=std::min(bounds.w/w,bounds.h/h);
    return {std::clamp(int(w*scale+.5),1,bounds.w),std::clamp(int(h*scale+.5),1,bounds.h)};
}
inline Image paperPicture(IStream* input,Dims fit){
    gp::Bitmap src(input);
    if(src.GetLastStatus()!=gp::Ok || !src.GetWidth() || !src.GetHeight() ||
       uint64_t(src.GetWidth())*src.GetHeight()>64000000)
        fail(tr(L"无法读取图片，请换用 PNG 或 JPEG"));
    auto [w,h]=contained(src.GetWidth(),src.GetHeight(),fit);
    Image image{w,h,vector<BYTE>(size_t(w)*h*4)};
    gp::Bitmap buffer(w,h,w*4,PixelFormat32bppPARGB,image.bgra.data());
    gp::Graphics g(&buffer);
    g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic);
    if(g.DrawImage(&src,0,0,w,h)!=gp::Ok)fail(tr(L"无法读取图片，请换用 PNG 或 JPEG"));
    return image;
}
struct Canvas{
    gp::Bitmap unit{1,1,PixelFormat32bppRGB};
    std::unique_ptr<gp::Graphics> g;
    static gp::RectF rect(Box b){return {b.x,b.y,b.w,b.h};}
    static const wchar_t* face(){
        auto name=winknya::i18n::language().face;
        gp::FontFamily family(name);
        return family.IsAvailable()?name:L"Segoe UI";
    }
    void begin(HDC dc,int,int,float dpi){
        g=std::make_unique<gp::Graphics>(dc);
        g->SetPageUnit(gp::UnitPixel);
        g->ScaleTransform(dpi/96.f,dpi/96.f);
        g->SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g->SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);
    }
    void end(){g.reset();}
    float measure(const wstring& text,float size,int weight=400){
        if(!g)g=std::make_unique<gp::Graphics>(&unit);
        gp::Font font(face(),size,weight>500?gp::FontStyleBold:gp::FontStyleRegular,gp::UnitPixel);
        gp::RectF r;
        g->MeasureString(text.c_str(),int(text.size()),&font,gp::PointF(0,0),&r);
        return r.Width;
    }
    void box(Box b,float radius,uint32_t rgb){
        gp::SolidBrush fill(gp::Color(0xff000000|rgb));
        if(radius>0)g->FillEllipse(&fill,rect(b));else g->FillRectangle(&fill,rect(b));
    }
    void stroke(Box b,float radius,uint32_t rgb){
        gp::Pen pen(gp::Color(0xff000000|rgb),1.f);
        if(radius>0)g->DrawEllipse(&pen,rect(b));else g->DrawRectangle(&pen,rect(b));
    }
    void alphaImage(Image& image,Box b){
        gp::Bitmap block(image.w,image.h,image.w*4,PixelFormat32bppPARGB,image.bgra.data());
        g->DrawImage(&block,rect(b));
    }
    void text(const wstring& value,Box b,float size,uint32_t rgb,int weight,Align align,bool){
        gp::StringFormat flags;
        flags.SetAlignment(align==Align::Right?gp::StringAlignmentFar:
            align==Align::Center?gp::StringAlignmentCenter:gp::StringAlignmentNear);
        flags.SetLineAlignment(gp::StringAlignmentCenter);
        flags.SetTrimming(gp::StringTrimmingEllipsisCharacter);
        gp::SolidBrush brush(gp::Color(0xff000000|rgb));
        gp::Font font(face(),size,weight>500?gp::FontStyleBold:gp::FontStyleRegular,gp::UnitPixel);
        g->DrawString(value.c_str(),int(value.size()),&font,rect(b),&flags,&brush);
    }
};
}
