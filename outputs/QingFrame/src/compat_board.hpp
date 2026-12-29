#pragma once
#include "compat.hpp"
#include "compat_office.hpp"
#include <objidl.h>
#include <gdiplus.h>

namespace classic {
namespace gp=Gdiplus;
struct Board {
    static constexpr int width=1280,height=720;
    static constexpr uint32_t colors[]={0xff18243c,0xff1e62ed,0xffe14957,0xffffa400};
    struct Stroke {
        uint32_t color{};
        float size{};
        bool clear{},erase{};
        vector<gp::PointF> points;
    };
    struct Page {
        wstring subject;
        std::shared_ptr<Frame> background;
        std::shared_ptr<qf::BoardBook> document;
        int index{};
        vector<Stroke> lines;
        size_t used{};
        bool dirty{};
    };
    vector<Page> pages{1};
    size_t page{};
    int ink{1},weight{1};
    bool erase{},writing{};
    Canvas canvas;
    static gp::RectF fit(float w,float h){
        float k=std::min(width/w,height/h);
        return {(width-w*k)*.5f,(height-h*k)*.5f,w*k,h*k};
    }
    bool dirty()const{
        for(auto& p:pages)if(p.dirty)return true;
        return false;
    }
    static void prepare(Page& p){
        if(!p.document || p.background)return;
        auto image=p.document->render(p.index,{width,height});
        auto frame=std::make_shared<Frame>(width,height,0xffffffff);
        int left=(width-image.w)/2,top=(height-image.h)/2;
        for(int y=0;y<image.h;++y)
            std::memcpy(frame->pixels.data()+(y+top)*width+left,image.bgra.data()+y*image.w*4,image.w*4);
        p.background=std::move(frame);
    }
    void render(){
        auto& p=pages[page];
        prepare(p);
        auto frame=p.background?std::make_shared<Frame>(*p.background):
            std::make_shared<Frame>(width,height,0xffffffff);
        if(p.used){
            // Transparent ink is independent from the imported page. An eraser
            // reveals the original pixels even over a photograph.
            gp::Bitmap inkLayer(width,height,PixelFormat32bppPARGB);
            {
                gp::Graphics g(&inkLayer);
                g.Clear(gp::Color(0,0,0,0));
                g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
                size_t first=p.used;
                while(first>0 && !p.lines[first-1].clear)--first;
                for(size_t i=first;i<p.used;++i){
                    auto& s=p.lines[i];
                    if(s.points.empty())continue;
                    g.SetCompositingMode(s.erase?gp::CompositingModeSourceCopy:gp::CompositingModeSourceOver);
                    gp::Color color(s.erase?0:s.color);
                    if(s.points.size()==1){
                        gp::SolidBrush b(color);
                        auto v=s.points.front();g.FillEllipse(&b,v.X-s.size/2,v.Y-s.size/2,s.size,s.size);
                    }else{
                        gp::Pen pen(color,s.size);
                        pen.SetLineJoin(gp::LineJoinRound);
                        pen.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);
                        g.DrawLines(&pen,s.points.data(),int(s.points.size()));
                    }
                }
            }
            gp::Bitmap pixels(width,height,width*4,PixelFormat32bppRGB,frame->data());
            gp::Graphics g(&pixels);
            g.DrawImage(&inkLayer,0,0,width,height);
        }
        canvas.publish(frame);
    }
    void insert(Stroke s){
        auto& p=pages[page];
        p.lines.resize(p.used);
        p.lines.emplace_back(std::move(s));++p.used;
        p.dirty=true;
    }
    void start(float x,float y){
        float sizes[]{3,6,11};
        Stroke s;
        s.size=erase?32.f:sizes[weight];s.color=colors[ink];s.erase=erase;
        s.points.emplace_back(x,y);
        insert(std::move(s));writing=true;
    }
    void move(float x,float y){
        if(!writing)return;
        auto& pts=pages[page].lines.back().points;
        auto last=pts.back();
        if(std::abs(x-last.X)+std::abs(y-last.Y)>.7f && pts.size()<65536)pts.emplace_back(x,y);
    }
    void history(int delta){
        auto& p=pages[page];writing=false;
        if(delta<0 && p.used>0)--p.used;
        else if(delta>0 && p.used<p.lines.size())++p.used;
        else return;
        p.dirty=true;render();
    }
    void clear(){
        writing=false;Stroke s;s.clear=true;insert(std::move(s));render();
    }
    void select(size_t index){
        index=std::min(index,pages.size()-1);
        prepare(pages[index]);
        if(page!=index && pages[page].document)pages[page].background.reset();
        writing=false;page=index;render();
    }
    wstring subject()const{
        return pages[page].subject.empty()?L"自由书写":pages[page].subject;
    }
    void append(const wstring& path={}){
        bool replace=!path.empty() && pages.size()==1 && !pages[0].background &&
                     !pages[0].document && pages[0].lines.empty();
        auto dot=path.find_last_of(L'.');
        auto start=path.find_last_of(L"/\\")+1;
        auto title=path.substr(start,dot>start?dot-start:wstring::npos);
        if(dot!=wstring::npos && (!_wcsicmp(path.c_str()+dot,L".pptx") || !_wcsicmp(path.c_str()+dot,L".docx"))){
            auto doc=qf::simpleOffice(path,{});
            auto first=replace?size_t{}:pages.size();
            if(!doc || doc->count<=0 || first+doc->count>4096)fail(tr(L"白板页面已达上限"));
            Page front;front.document=doc;front.subject=title;prepare(front);
            pages.reserve(first+doc->count);
            if(replace)pages[0]=std::move(front);
            else pages.emplace_back(std::move(front));
            for(int i=1;i<doc->count;++i){
                auto& next=pages.emplace_back();next.document=doc;next.index=i;next.subject=title;
            }
            select(first);return;
        }
        if(pages.size()>=4096 || (!path.empty() && std::count_if(pages.begin(),pages.end(),
           [](auto& item){return !item.document && item.background;})>=64))fail(tr(L"白板页面已达上限"));
        Page p;
        if(!path.empty()){
            p.subject=title;
            gp::Bitmap src(path.c_str());
            if(src.GetLastStatus()!=gp::Ok || !src.GetWidth() || !src.GetHeight() ||
               uint64_t(src.GetWidth())*src.GetHeight()>64000000)
                fail(tr(L"无法读取图片，请换用 PNG 或 JPEG"));
            p.background=std::make_shared<Frame>(width,height,0xffffffff);
            gp::Bitmap pixels(width,height,width*4,PixelFormat32bppRGB,p.background->data());
            gp::Graphics g(&pixels);
            g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic);
            if(g.DrawImage(&src,fit(float(src.GetWidth()),float(src.GetHeight())))!=gp::Ok)
                fail(tr(L"无法读取图片，请换用 PNG 或 JPEG"));
        }
        if(replace)
            pages[0]=std::move(p);
        else pages.emplace_back(std::move(p));
        select(pages.size()-1);
    }
    void save(const wstring& path){
        constexpr CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        auto f=canvas.read();
        if(!f || GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)ioError();
        gp::Bitmap out(width,height,width*4,PixelFormat32bppRGB,
                       reinterpret_cast<BYTE*>(const_cast<uint32_t*>(f->pixels.data())));
        if(out.Save(path.c_str(),&png,nullptr)!=gp::Ok)fail(tr(L"无法保存白板图片，请检查文件夹。"));
        pages[page].dirty=false;
    }
};
}
