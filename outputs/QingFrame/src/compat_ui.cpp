#include "compat_board.hpp"
#include "compat_player.hpp"
#include "storage_paths.hpp"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cwchar>
#include <functional>
#include <utility>

namespace classic {
namespace {
using Box=gp::RectF;
using Point=gp::PointF;
using Color=gp::Color;
using std::to_wstring;
constexpr int width=940,height=680;
constexpr uint32_t ink=0xff162038,sub=0xff51617b,blue=0xff235fe6,white=0xffffffff,
    wash=0xffedf3ff,ground=0xfff5f8fd,line=0xffdfe7f3,red=0xffd43849;
constexpr wchar_t windowClass[]=L"WinkNya.Compatibility.13";
constexpr UINT restore=WM_APP+14;
constexpr int paintTimer=1,tickTimer=2;
enum Action {
    None,Home,Language,Feedback,Folder,ChooseFolder,Open,Recent,Monitor,Full,Area,BoardMode,
    Sound,Mic,Cursor,Size,Fps,Start,Pause,Key,Pen,Erase,Weight,Undo,Redo,Clear,Import,
    Blank,Save,Prior,Next,Sheet,Editor,Play,Rewind,SetStart,SetEnd,Reset,Timeline,Target,
    Mute,Zoom,Codec,Export,Cancel,Layout,Shade=100
};
struct Hit {int id;Box box;};
struct MonitorInfo {RECT rect;bool primary;};
struct ImageResource {
    IStream* stream{};
    std::unique_ptr<gp::Bitmap> image;
    void load(HINSTANCE instance,HRSRC resource){
        if(!resource)return;
        auto p=LockResource(LoadResource(instance,resource));
        auto bytes=SizeofResource(instance,resource);
        if(!p || !bytes)return;
        auto memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
        if(!memory)return;
        auto dst=GlobalLock(memory);
        if(!dst){GlobalFree(memory);return;}
        std::memcpy(dst,p,bytes);GlobalUnlock(memory);
        if(FAILED(CreateStreamOnHGlobal(memory,TRUE,&stream))){GlobalFree(memory);return;}
        image.reset(gp::Bitmap::FromStream(stream));
        if(image && image->GetLastStatus()!=gp::Ok)image.reset();
    }
    void loadIcon(HINSTANCE instance){
        // Use the same PNG layer as the installer, including its alpha channel.
        auto group=FindResourceW(instance,MAKEINTRESOURCEW(101),RT_GROUP_ICON);
        if(!group)return;
        auto bytes=static_cast<BYTE*>(LockResource(LoadResource(instance,group)));
        if(!bytes)return;
        int id=LookupIconIdFromDirectoryEx(bytes,TRUE,64,64,LR_DEFAULTCOLOR);
        if(id)load(instance,FindResourceW(instance,MAKEINTRESOURCEW(id),RT_ICON));
    }
    ~ImageResource(){image.reset();if(stream)stream->Release();}
};
struct Draw {
    gp::Graphics& g;
    const wchar_t* face{};
    Draw(gp::Graphics& graphics):g(graphics){
        face=lang::language().face;
        gp::FontFamily family(face);
        if(!family.IsAvailable())face=L"Segoe UI";
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetInterpolationMode(gp::InterpolationModeHighQualityBilinear);
        g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);
    }
    static void path(gp::GraphicsPath& p,Box b,float radius){
        float d=std::min({b.Width,b.Height,radius*2});
        if(d<1){p.AddRectangle(b);return;}
        p.AddArc(b.X,b.Y,d,d,180,90);
        p.AddArc(b.GetRight()-d,b.Y,d,d,270,90);
        p.AddArc(b.GetRight()-d,b.GetBottom()-d,d,d,0,90);
        p.AddArc(b.X,b.GetBottom()-d,d,d,90,90);p.CloseFigure();
    }
    void rect(Box b,uint32_t fill,float radius=12,uint32_t edge=0,float stroke=1){
        gp::GraphicsPath p;path(p,b,radius);
        if(fill){gp::SolidBrush brush{Color(fill)};g.FillPath(&brush,&p);}
        if(edge){gp::Pen pen{Color(edge),stroke};g.DrawPath(&pen,&p);}
    }
    void dot(float x,float y,float r,uint32_t c){
        gp::SolidBrush b{Color(c)};g.FillEllipse(&b,x-r,y-r,r*2,r*2);
    }
    void bar(float a,float b,float c,float d,uint32_t color,float thick=2){
        gp::Pen p{Color(color),thick};p.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);
        g.DrawLine(&p,a,b,c,d);
    }
    void text(const wstring& s,Box b,float size=16,uint32_t c=ink,bool bold=false,int align=0){
        if(s.empty())return;
        gp::StringFormat fmt;
        fmt.SetFormatFlags(gp::StringFormatFlagsNoWrap);
        fmt.SetTrimming(gp::StringTrimmingEllipsisCharacter);
        fmt.SetLineAlignment(gp::StringAlignmentCenter);
        fmt.SetAlignment(align==0?gp::StringAlignmentNear:align==1?gp::StringAlignmentCenter:gp::StringAlignmentFar);
        int style=bold?gp::FontStyleBold:gp::FontStyleRegular;
        gp::SolidBrush brush{Color(c)};
        gp::Font font(face,size,style,gp::UnitPixel);
        gp::RectF measure;
        g.MeasureString(s.c_str(),-1,&font,Point(0,0),&measure);
        if(measure.Width>b.Width && size>12){
            gp::Font smaller(face,std::max(11.5f,size*(b.Width-1)/measure.Width),style,gp::UnitPixel);
            g.DrawString(s.c_str(),-1,&smaller,b,&fmt,&brush);
        }else g.DrawString(s.c_str(),-1,&font,b,&fmt,&brush);
    }
    void picture(const Frame& f,Box b,float zoom=1){
        gp::Bitmap pixels(f.w,f.h,f.w*4,PixelFormat32bppRGB,
                          reinterpret_cast<BYTE*>(const_cast<uint32_t*>(f.pixels.data())));
        float sw=f.w/zoom,sh=f.h/zoom;
        g.DrawImage(&pixels,b,(f.w-sw)/2,(f.h-sh)/2,sw,sh,gp::UnitPixel);
    }
    void mark(float x,float y){
        rect({x,y,36,36},blue,11);
        bar(x+8,y+12,x+12,y+24,white,3);bar(x+12,y+24,x+18,y+16,white,3);
        bar(x+18,y+16,x+24,y+24,white,3);bar(x+24,y+24,x+28,y+12,white,3);
        dot(x+18,y+10,2,0xffbcdafe);
    }
};
wstring duration(Tick t,bool detailed=true){
    wchar_t value[48]{};
    if(detailed)swprintf_s(value,L"%02lld:%02lld.%02lld",t/second/60,t/second%60,t/(second/100)%100);
    else swprintf_s(value,L"%02lld:%02lld",t/second/60,t/second%60);
    return value;
}
wstring basename(const wstring& p){return p.substr(p.find_last_of(L"/\\")+1);}
wstring directory(int kind){
    wchar_t path[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,kind,nullptr,SHGFP_TYPE_CURRENT,path)))ioError();
    return path;
}
void ensure(const wstring& folder){
    int result=SHCreateDirectoryExW(nullptr,folder.c_str(),nullptr);
    if(result!=ERROR_SUCCESS && result!=ERROR_ALREADY_EXISTS && result!=ERROR_FILE_EXISTS)ioError();
}
namespace paths=winknya::filing;

struct Preferences {
    wstring file,section,root,topic;
    int storage{};
    UINT key{'R'},mods{MOD_CONTROL|MOD_ALT},pauseKey{'P'},pauseMods{MOD_CONTROL|MOD_ALT};
    int language{},fps{30},height{720},codec{};
    bool systemSound{},cursor{true};
    wstring config;
    void load(){
        auto local=directory(CSIDL_LOCAL_APPDATA);
        file=local+L"\\WinkNya\\compat.ini";
        for(auto product:{L"WinkNya",L"Frayvu",L"QingFrame"}){
            auto name=local+L"\\"+product+L"\\prefs.ini";
            if(GetFileAttributesW(name.c_str())!=INVALID_FILE_ATTRIBUTES){
                section=product;config=name;break;
            }
        }
        auto pref=[&](const wchar_t* k,int fallback){
            return config.empty()?fallback:int(GetPrivateProfileIntW(section.c_str(),k,fallback,config.c_str()));
        };
        language=lang::valid(int(GetPrivateProfileIntW(L"Mode",L"language",pref(L"language",0),file.c_str())));
        lang::use(language);
        // A stored per-app allow/exclude rule cannot be fulfilled by classic
        // loopback. Never silently substitute the whole desktop's sound.
        auto read=[&](const wchar_t* k,int def){
            return int(GetPrivateProfileIntW(L"Mode",k,def,file.c_str()));
        };
        systemSound=pref(L"soundMode",0)==0 && read(L"system",pref(L"system",1))!=0;
        storage=std::clamp(read(L"storage",pref(L"storage",0)),0,2);
        if(!config.empty()){
            wchar_t name[256]{};
            GetPrivateProfileStringW(section.c_str(),L"topic",L"",name,256,config.c_str());
            topic=paths::safeSubject(name);
        }
        cursor=read(L"cursor",pref(L"cursor",1))!=0;
        codec=std::clamp(read(L"codec",0),0,2);
        for(auto value:{15,20,24,25,30,48,50,60})if(value==read(L"fps",30))fps=value;
        for(auto value:{360,480,540,720,900,1080,1440,2160})if(value==read(L"height",720))height=value;
        wchar_t path[4096]{};
        GetPrivateProfileStringW(L"Mode",L"folder",L"",path,4096,file.c_str());
        if(!*path && !config.empty())GetPrivateProfileStringW(section.c_str(),L"folder",L"",path,4096,config.c_str());
        root=path;
        if(root.empty())root=directory(CSIDL_MYVIDEO)+L"\\WinkNya";
        key=GetPrivateProfileIntW(L"Mode",L"key",pref(L"key0",'R'),file.c_str());
        mods=GetPrivateProfileIntW(L"Mode",L"mods",pref(L"mods0",MOD_CONTROL|MOD_ALT),file.c_str());
        if(!valid(key,mods)){key='R';mods=MOD_CONTROL|MOD_ALT;}
        pauseKey=pref(L"key1",'P');pauseMods=pref(L"mods1",MOD_CONTROL|MOD_ALT);
    }
    static bool valid(UINT vk,UINT mod){
        if(mod & ~(MOD_CONTROL|MOD_ALT|MOD_SHIFT))return false;
        if(vk>=VK_F1 && vk<=VK_F24)return vk!=VK_F12 && !(vk==VK_F4 && (mod&MOD_ALT));
        return (mod&(MOD_CONTROL|MOD_ALT)) && ((vk>='A' && vk<='Z') || (vk>='0' && vk<='9'));
    }
    wstring label()const{
        wstring name;
        if(mods&MOD_CONTROL)name+=L"Ctrl + ";
        if(mods&MOD_ALT)name+=L"Alt + ";
        if(mods&MOD_SHIFT)name+=L"Shift + ";
        return name+(key>=VK_F1?L"F"+to_wstring(key-VK_F1+1):wstring(1,wchar_t(key)));
    }
    void set(const wchar_t* k,const wstring& value){
        ensure(file.substr(0,file.find_last_of(L'\\')));
        if(GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES){
            auto f=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(f!=INVALID_HANDLE_VALUE){
                WORD bom=0xfeff;DWORD n{};
                WriteFile(f,&bom,2,&n,nullptr);CloseHandle(f);
            }
        }
        if(!WritePrivateProfileStringW(L"Mode",k,value.c_str(),file.c_str()))
            fail(tr(L"无法保存偏好设置"));
    }
};
struct Region {
    HWND win{};
    RECT bounds{},selected{};
    POINT origin{},current{};
    bool drag{},confirmed{},closed{};
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
        auto p=reinterpret_cast<Region*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            p=static_cast<Region*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));p->win=hwnd;
        }
        if(!p)return DefWindowProcW(hwnd,msg,wp,lp);
        POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        switch(msg){
        case WM_KEYDOWN:if(wp==VK_ESCAPE)DestroyWindow(hwnd);return 0;
        case WM_RBUTTONDOWN:DestroyWindow(hwnd);return 0;
        case WM_LBUTTONDOWN:p->origin=p->current=pt;p->drag=true;SetCapture(hwnd);return 0;
        case WM_MOUSEMOVE:if(p->drag){p->current=pt;InvalidateRect(hwnd,nullptr,FALSE);}return 0;
        case WM_LBUTTONUP:
            if(p->drag){
                p->drag=false;ReleaseCapture();
                auto& a=p->origin;
                auto& b=p->bounds;
                pt.x=std::clamp<LONG>(pt.x,0,b.right-b.left);pt.y=std::clamp<LONG>(pt.y,0,b.bottom-b.top);
                if(std::abs(pt.x-a.x)>=32 && std::abs(pt.y-a.y)>=32){
                    p->selected={b.left+std::min(pt.x,a.x),b.top+std::min(pt.y,a.y),
                                 b.left+std::max(pt.x,a.x),b.top+std::max(pt.y,a.y)};
                    p->confirmed=true;DestroyWindow(hwnd);
                }else InvalidateRect(hwnd,nullptr,FALSE);
            }
            return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
            RECT r{};GetClientRect(hwnd,&r);
            FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));
            if(p->drag){
                auto a=p->origin,z=p->current;
                RECT mark{std::min(a.x,z.x),std::min(a.y,z.y),std::max(a.x,z.x),std::max(a.y,z.y)};
                FillRect(dc,&mark,(HBRUSH)GetStockObject(WHITE_BRUSH));
                FrameRect(dc,&mark,(HBRUSH)GetStockObject(WHITE_BRUSH));
            }
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
            r.top+=24;DrawTextW(dc,tr(L"按住鼠标拖选录制区域"),-1,&r,DT_CENTER|DT_TOP|DT_SINGLELINE);
            EndPaint(hwnd,&ps);return 0;
        }
        case WM_DESTROY:p->closed=true;return 0;
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    bool choose(HWND owner,RECT& rect){
        int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
        int w=GetSystemMetrics(SM_CXVIRTUALSCREEN),h=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        bounds={x,y,x+w,y+h};
        WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"WinkNya.Area.13";
        wc.hCursor=LoadCursorW(nullptr,IDC_CROSS);wc.lpfnWndProc=proc;
        RegisterClassW(&wc);
        ShowWindow(owner,SW_HIDE);
        auto hwnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED,wc.lpszClassName,L"WinkNya",
                                   WS_POPUP,x,y,w,h,nullptr,nullptr,wc.hInstance,this);
        if(hwnd){
            SetLayeredWindowAttributes(hwnd,0,104,LWA_ALPHA);ShowWindow(hwnd,SW_SHOW);SetForegroundWindow(hwnd);
            MSG msg{};
            while(!closed){
                auto ok=GetMessageW(&msg,nullptr,0,0);
                if(ok<=0){if(!ok)PostQuitMessage(int(msg.wParam));break;}
                TranslateMessage(&msg);DispatchMessageW(&msg);
            }
            if(!closed)DestroyWindow(hwnd);
        }
        ShowWindow(owner,SW_RESTORE);SetForegroundWindow(owner);
        if(!hwnd)fail(tr(L"无法打开区域选择器。"));
        if(confirmed)rect=selected;
        return confirmed;
    }
};

static const Box paper{48,98,844,474.75f};
static const Box track{42,488,856,32};
enum class Page { Start,Write,Review };
struct App {
    HINSTANCE instance{};
    HWND win{};
    ImageResource art,logo;
    Preferences pref;
    vector<MonitorInfo> monitors;
    vector<Hit> hits;
    Page page{Page::Start};
    int monitor{},hover{},focus{},down{},drag{},fps{30},resolution{720},keyId{13},codec{};
    bool sound{},mic{},cursor{true},area{},registered{},listening{},choosing{},exporting{},closing{};
    bool strokePending{};
    static constexpr const wchar_t* codecName[]={L"H.264",L"HEVC",L"AV1"};
    float scale=1,ox{},oy{};
    RECT rect{};
    Board board;
    Preview preview;
    Edit edit;
    Tick head{};
    std::unique_ptr<Task> task;
    wstring recent,status;
    Tick showUntil{};
    void notice(const wstring& msg){
        status=msg;showUntil=now()+4*second;
        InvalidateRect(win,nullptr,FALSE);
    }
    void refresh(){InvalidateRect(win,nullptr,FALSE);}
    void monitorsChanged(){
        monitors.clear();
        EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR id,HDC,LPRECT,LPARAM v)->BOOL{
            MONITORINFO m{sizeof m};
            if(GetMonitorInfoW(id,&m))reinterpret_cast<App*>(v)->monitors.push_back({m.rcMonitor,(m.dwFlags&MONITORINFOF_PRIMARY)!=0});
            return TRUE;
        },reinterpret_cast<LPARAM>(this));
        std::stable_sort(monitors.begin(),monitors.end(),[](auto a,auto b){return a.primary && !b.primary;});
        monitor=0;area=false;rect=monitors.empty()?RECT{}:monitors[0].rect;
    }
    Point logical(LPARAM lp)const{return {(GET_X_LPARAM(lp)-ox)/scale,(GET_Y_LPARAM(lp)-oy)/scale};}
    int find(Point p)const{
        for(auto i=hits.rbegin();i!=hits.rend();++i)if(i->box.Contains(p))return i->id;
        return 0;
    }
    void hit(int id,Box b){hits.push_back({id,b});}
    void button(Draw& d,int id,Box b,const wstring& label,int style=0,float size=15){
        bool hot=id==hover || id==down;
        bool primary=style==1 || style==3;
        auto fill=style==3?(hot?0xffb9263c:red):style==1?(hot?0xff124dc9:blue):
                  style==2?(hot?0xffd8e6ff:wash):hot?wash:white;
        d.rect(b,fill,11,id==focus?ink:style==2?0xffadcbff:primary?0:line,id==focus?2.f:1.f);
        d.text(label,{b.X+5,b.Y,b.Width-10,b.Height},size,primary?white:style==2?blue:ink,primary || style==2,1);
        hit(id,b);
    }
    void toggle(Draw& d,int id,Box b,const wstring& name,bool on){
        d.rect(b,hover==id?wash:white,11,focus==id?ink:line);
        d.text(name,{b.X+12,b.Y,b.Width-70,b.Height},15,ink,true);
        float y=b.Y+b.Height/2,x=b.GetRight()-52;
        d.rect({x,y-11,39,22},on?blue:0xffb6c2d5,11);
        d.dot(x+(on?28:11),y,8,white);hit(id,b);
    }

    void header(Draw& d){
        if(logo.image)d.g.DrawImage(logo.image.get(),Box{32,20,36,36});
        else d.mark(32,20);
        d.text(L"WinkNya",{78,10,137,53},25,ink,true);
        d.rect({222,22,153,31},wash,15);
        d.text(tr(L"兼容模式"),{226,22,145,31},14,blue,true,1);
        d.text(L"1.13.2",{386,22,90,31},13,sub);
        button(d,Feedback,{615,20,109,36},tr(L"反馈"));
        button(d,Language,{736,20,171,36},wstring(lang::shortName())+L"  ▾");
    }
    void hero(Draw& d){
        Box b{32,78,876,149};
        d.rect(b,white,20);
        if(art.image){
            auto& g=d.g;auto state=g.Save();gp::GraphicsPath p;
            Draw::path(p,b,20);g.SetClip(&p);
            float iw=float(art.image->GetWidth()),ih=float(art.image->GetHeight());
            Box photo{492,78,416,149};
            gp::ImageAttributes edge;
            edge.SetWrapMode(gp::WrapModeTileFlipXY);
            g.DrawImage(art.image.get(),photo,0.f,ih*.18f,iw,iw*photo.Height/photo.Width,gp::UnitPixel,&edge);
            gp::LinearGradientBrush fade(Point(492,0),Point(693,0),Color(0xffffffff),Color(0x00ffffff));
            fade.SetWrapMode(gp::WrapModeTileFlipX);
            g.FillRectangle(&fade,490.f,77.f,204.f,152.f);g.Restore(state);
        }
        d.text(tr(L"屏幕与白板录制"),{58,96,447,48},29,ink,true);
        wstring target=area?tr(L"区域"):monitor?tr(L"扩展屏幕"):tr(L"主屏幕");
        target+=L"   ·   "+to_wstring(rect.right-rect.left)+L" × "+to_wstring(rect.bottom-rect.top);
        d.text(target,{60,146,478,29},17,sub);
        d.text(wstring(L"MP4   /   ")+codecName[codec]+L"    ·    "+to_wstring(resolution)+L"p    ·    "+to_wstring(fps)+L" fps",{60,180,400,24},14,blue,true);
    }
    void tile(Draw& d,int id,float x,const wstring& label,bool on){
        Box b{x,243,282,66};
        d.rect(b,on?wash:hover==id?0xfff1f5ff:white,14,focus==id?ink:on?blue:line,on?1.7f:1.f);
        float cx=x+34,cy=276;auto color=on?blue:ink;
        if(id==Full){
            d.rect({cx-13,cy-10,26,18},0,3,color,2);
            d.bar(cx-6,cy+12,cx+6,cy+12,color);d.bar(cx,cy+9,cx,cy+12,color);
        }else if(id==Area){
            for(int a:{-1,1})for(int c:{-1,1}){
                d.bar(cx+12*a,cy+3*c,cx+12*a,cy+10*c,color);
                d.bar(cx+5*a,cy+10*c,cx+12*a,cy+10*c,color);
            }
        }else {
            d.rect({cx-11,cy-10,22,21},0,3,color,2);
            d.bar(cx-3,cy+5,cx+12,cy-10,white,7);
            d.bar(cx-3,cy+5,cx+12,cy-10,blue,3);
        }
        d.text(label,{x+60,243,178,66},18,color,true);
        if(on){d.dot(x+254,276,8,blue);d.dot(x+254,276,3,white);}
        else if(id==BoardMode)d.text(L"›",{x+240,239,24,68},26,blue,true,1);
        hit(id,b);
    }
    void home(Draw& d){
        header(d);hero(d);
        if(task){
            d.rect({32,246,876,328},white,18,line);
            auto label=task->cancel?tr(L"正在保存"):task->paused?tr(L"已暂停"):
                      task->started?tr(L"录制"):tr(L"准备中");
            d.text(label,{92,269,756,42},22,task->paused?sub:red,true,1);
            d.text(duration(task->elapsed,false),{92,314,756,92},64,ink,true,1);
            d.text(pref.label(),{92,420,756,37},17,sub,false,1);
            if(!task->cancel){
                button(d,Pause,{235,486,220,56},task->paused?tr(L"继续录制"):tr(L"暂停录制"));
                button(d,Start,{473,486,233,56},tr(L"停止并保存"),3,17);
            }
            return;
        }
        tile(d,Full,32,tr(L"全屏"),!area);
        tile(d,Area,329,tr(L"区域"),area);
        tile(d,BoardMode,626,tr(L"白板"),false);
        toggle(d,Sound,{32,327,282,51},tr(L"系统声音"),sound);
        toggle(d,Mic,{329,327,282,51},tr(L"麦克风"),mic);
        toggle(d,Cursor,{626,327,282,51},tr(L"显示鼠标指针"),cursor);
        button(d,Monitor,{32,392,282,46},area?tr(L"重新框选录制区域"):
              wstring(tr(L"选择显示器"))+L"  "+to_wstring(monitor+1)+L"  ▾");
        button(d,Size,{329,392,282,46},wstring(tr(L"输出分辨率"))+L"    "+to_wstring(resolution)+L"p  ▾");
        button(d,Fps,{626,392,282,46},wstring(tr(L"录制帧率"))+L"    "+to_wstring(fps)+L" fps  ▾");
        d.rect({32,458,876,58},white,12,line);
        d.text(pref.root,{48,458,530,58},14,sub);
        button(d,ChooseFolder,{593,468,135,38},tr(L"更改位置"),0,14);
        button(d,Folder,{738,468,157,38},tr(L"打开文件夹"),0,14);
        button(d,Start,{32,536,410,68},tr(L"开始录制"),1,21);
        button(d,Open,{456,536,262,68},tr(L"补帧与编辑导出"),2,17);
        button(d,Recent,{732,536,176,68},tr(L"最近文件"),0,16);
        button(d,Key,{32,622,410,36},listening?tr(L"请按下新快捷键"):
          wstring(registered?tr(L"开始和停止"):tr(L"快捷键已占用"))+L"     "+pref.label(),listening?2:0,14);
        button(d,Codec,{456,622,262,36},wstring(tr(L"视频编码"))+L"   "+codecName[codec]+L"  ▾",0,14);
        const wchar_t* layouts[]={tr(L"按内容分类"),tr(L"隐藏内容名"),tr(L"不分目录")};
        button(d,Layout,{732,622,176,36},wstring(layouts[pref.storage])+L"  ▾",0,14);
    }
    void whiteboard(Draw& d){
        if(!task)button(d,Home,{23,18,102,45},tr(L"返回"));
        else d.text(duration(task->elapsed,false),{15,18,113,45},19,task->paused?sub:red,true,1);
        button(d,Pen,{134,18,89,45},tr(L"画笔"),board.erase?0:2);
        button(d,Erase,{229,18,89,45},tr(L"橡皮"),board.erase?2:0);
        const wchar_t* weights[]={tr(L"细"),tr(L"中"),tr(L"粗")};
        button(d,Weight,{325,18,79,45},wstring(weights[board.weight])+L" ▾");
        for(int i=0;i<4;++i){
            float x=433.f+i*38;
            if((board.ink==i && !board.erase) || focus==Shade+i)
                d.rect({x-16,24,32,32},white,16,Board::colors[i],1.7f);
            d.dot(x,40,11,Board::colors[i]);hit(Shade+i,{x-16,20,32,40});
        }
        button(d,Undo,{578,18,102,45},tr(L"撤销"));
        button(d,Redo,{687,18,102,45},tr(L"重做"));
        button(d,Clear,{796,18,118,45},tr(L"清空"));
        d.rect({39,89,862,493},white,10,line);
        if(auto f=board.canvas.read())d.picture(*f,paper);
        hit(Sheet,paper);
        // Paging must not cover ink or take a pen-down event from the canvas.
        if(board.page>0)button(d,Prior,{4,310,31,52},L"‹",0,23);
        if(board.page+1<board.pages.size())button(d,Next,{905,310,31,52},L"›",0,23);
        d.text(to_wstring(board.page+1)+L" / "+to_wstring(board.pages.size()),{381,584,184,25},13,sub,false,1);
        button(d,Import,{25,612,145,47},tr(L"导入文件"));
        button(d,Blank,{178,612,132,47},L"+ "+wstring(tr(L"空白页")));
        button(d,Save,{318,612,147,47},tr(L"保存图片"));
        if(task){
            if(!task->cancel)button(d,Pause,{479,612,154,47},task->paused?tr(L"继续录制"):tr(L"暂停录制"));
            button(d,Start,{645,612,269,47},task->cancel?tr(L"正在保存"):tr(L"停止并保存"),3,17);
        }else{
            if(!recent.empty())button(d,Recent,{479,612,154,47},tr(L"剪辑"));
            else d.text(tr(L"仅录白板"),{479,612,154,47},14,sub,false,1);
            button(d,Start,{645,612,269,47},tr(L"录制白板"),1,17);
        }
    }

    void review(Draw& d){
        auto& clip=*preview.video;
        auto total=clip.info.duration;
        if(!task){
            button(d,Home,{32,19,102,42},tr(L"返回"));
            d.text(basename(edit.file),{156,15,553,48},18,ink,true);
            button(d,Folder,{725,19,181,42},tr(L"打开文件夹"));
        }else d.text(task->paused?tr(L"导出已暂停"):tr(L"正在导出"),{32,15,680,48},20,ink,true);
        d.rect({32,82,594,349},0xff122033,14);
        float k=std::min(574.f/clip.info.width,329.f/clip.info.height);
        float pw=clip.info.width*k,ph=clip.info.height*k;
        d.picture(clip.image,{329-pw/2,256.5f-ph/2,pw,ph},edit.zoom);
        if(!task)hit(Play,{32,82,594,349});
        d.rect({643,82,264,349},white,15,line);
        d.text(tr(L"目标帧率"),{660,95,224,29},14,sub);
        if(!task){
            button(d,Target,{658,127,234,44},(edit.fps?to_wstring(edit.fps)+L" fps":wstring(tr(L"跟随原片")))+L"  ▾",2,16);
            d.text(tr(L"放大倍数"),{660,184,224,29},14,sub);
            button(d,Zoom,{658,214,234,42},(edit.zoom==1.f?wstring(L"1×"):edit.zoom==1.25f?L"1.25×":edit.zoom==1.5f?L"1.5×":L"2×")+L"  ▾");
            d.text(tr(L"导出编码"),{660,268,224,29},14,sub);
            button(d,Codec,{658,298,234,42},wstring(codecName[edit.codec])+L"  ▾");
            if(clip.info.audio)toggle(d,Mute,{658,358,234,52},tr(L"静音导出"),edit.mute);
            else d.text(L"MP4   /   "+wstring(tr(L"视频")),{658,358,234,52},14,sub,false,1);
        }else{
            d.text(to_wstring(edit.fps?edit.fps:int(clip.info.fps+.5))+L" fps",{658,128,234,40},20,blue,true);
            d.text(to_wstring(task->progress)+L"%",{659,196,234,98},49,ink,true,1);
            d.text(duration(task->elapsed)+L" / "+duration(edit.until-edit.from),{652,329,247,45},16,sub,false,1);
        }
        d.text(duration(head)+L"  /  "+duration(total),{40,444,380,31},15,ink,true);
        d.text(to_wstring(clip.info.width)+L" × "+to_wstring(clip.info.height)+L"    ·    "+
               to_wstring(int(clip.info.fps+.5))+L" fps",{513,444,389,31},14,sub,false,2);
        auto pos=[&](Tick t){return track.X+track.Width*float(t)/float(total);};
        float left=pos(edit.from),right=pos(edit.until);
        d.rect({track.X,497,track.Width,14},0xffdbe4f1,7);
        d.rect({left,497,std::max(1.f,right-left),14},0xff95baff,6);
        d.rect({left-4,488,8,32},blue,4);d.rect({right-4,488,8,32},blue,4);
        d.dot(pos(head),504,9,ink);d.dot(pos(head),504,5,white);
        if(!task){
            hit(Timeline,{track.X-6,482,track.Width+12,45});
            button(d,Play,{32,537,155,46},preview.playing?tr(L"暂停"):tr(L"播放视频"),2,15);
            button(d,SetStart,{198,537,240,46},wstring(tr(L"开始"))+L"   "+duration(edit.from));
            button(d,SetEnd,{450,537,240,46},wstring(tr(L"结束"))+L"   "+duration(edit.until));
            button(d,Reset,{702,537,205,46},tr(L"重置"));
            d.text(preview.silent?tr(L"音频预览不可用"):tr(L"拖动两端调整导出范围"),{33,599,444,55},15,sub);
            button(d,Export,{500,599,407,55},edit.fps>clip.info.fps?tr(L"补帧并导出"):tr(L"另存剪辑副本"),1,18);
        }else{
            d.rect({36,544,867,10},line,5);
            d.rect({36,544,std::max(1.f,8.67f*task->progress),10},blue,5);
            button(d,Cancel,{32,599,406,55},tr(L"取消导出"));
            button(d,Pause,{450,599,457,55},task->paused?tr(L"继续导出"):tr(L"暂停导出"),2,16);
        }
    }
    void paint(HDC dc){
        RECT r{};GetClientRect(win,&r);
        if(!r.right || !r.bottom)return;
        // Draw in logical client coordinates. A single transform keeps the
        // click targets, video timeline and pen aligned at any desktop DPI.
        scale=std::min(float(r.right)/width,float(r.bottom)/height);
        ox=(r.right-width*scale)*.5f;oy=(r.bottom-height*scale)*.5f;
        gp::Bitmap buffer(r.right,r.bottom,PixelFormat32bppPARGB);
        hits.clear();
        {
            gp::Graphics g(&buffer);
            g.Clear(Color(ground));g.TranslateTransform(ox,oy);g.ScaleTransform(scale,scale);
            Draw d(g);
            if(page==Page::Start)home(d);
            else if(page==Page::Write)whiteboard(d);
            else review(d);
            if(!status.empty() && showUntil>now()){
                float y=page==Page::Start?446.f:page==Page::Write?522.f:440.f;
                d.rect({135,y,670,47},ink,12);
                d.text(status,{148,y,644,47},15,white,false,1);
            }
        }
        gp::Graphics target(dc);target.DrawImage(&buffer,0,0,r.right,r.bottom);
    }
    int menu(const vector<wstring>& entries,int selected,int id){
        auto original=CreatePopupMenu();
        if(!original)return -1;
        for(int i=0;i<int(entries.size());++i)
            AppendMenuW(original,MF_STRING|(i==selected?MF_CHECKED:0),i+1,entries[i].c_str());
        POINT p{};GetCursorPos(&p);
        for(auto& slot:hits)if(slot.id==id){
            p={LONG(ox+slot.box.X*scale),LONG(oy+slot.box.GetBottom()*scale)};
            ClientToScreen(win,&p);break;
        }
        int result=TrackPopupMenu(original,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,win,nullptr);
        DestroyMenu(original);return result-1;
    }
    int chooseValue(std::initializer_list<int> values,int value,const wchar_t* suffix,int id){
        vector<wstring> labels;int current=-1;
        for(auto n:values){
            if(n==value)current=int(labels.size());
            labels.emplace_back(n?to_wstring(n)+suffix:tr(L"跟随原片"));
        }
        int selected=menu(labels,current,id);
        return selected<0?value:values.begin()[selected];
    }
    wstring openFile(bool image){
        wchar_t file[32768]{};
        OPENFILENAMEW f{sizeof f};
        f.hwndOwner=win;f.lpstrFile=file;f.nMaxFile=DWORD(std::size(file));
        f.lpstrFilter=image?L"PPTX / DOCX / PNG / JPEG / BMP\0*.pptx;*.docx;*.png;*.jpg;*.jpeg;*.bmp\0\0":L"MP4\0*.mp4\0\0";
        f.Flags=OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST|OFN_EXPLORER|OFN_NOCHANGEDIR;
        if(!image)f.lpstrInitialDir=pref.root.c_str();
        return GetOpenFileNameW(&f)?wstring(file):wstring();
    }
    void openVideo(const wstring& name){
        if(name.empty())return;
        preview.open(name);
        edit={};edit.file=name;edit.until=preview.video->info.duration;
        head=0;focus=hover=0;page=Page::Review;status.clear();
    }
    void seek(Tick t){
        preview.stop();
        head=std::clamp<Tick>(t,0,preview.video->info.duration);
        preview.video->seek(std::min(head,preview.video->info.duration-1));
        refresh();
    }
    Tick where(Point p){
        return Tick(std::clamp((p.X-track.X)/track.Width,0.f,1.f)*double(preview.video->info.duration));
    }
    void adjust(Point p,bool final){
        auto t=where(p);
        Tick gap=std::min<Tick>(second/20,preview.video->info.duration);
        if(drag==SetStart)edit.from=std::min(t,edit.until-gap);
        if(drag==SetEnd)edit.until=std::max(t,edit.from+gap);
        head=drag==SetStart?edit.from:drag==SetEnd?edit.until:t;
        if(final)seek(head);
        refresh();
    }
    void chooseFolder(){
        BROWSEINFOW info{};info.hwndOwner=win;
        info.lpszTitle=tr(L"选择视频和截图的保存文件夹");
        info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
        auto item=SHBrowseForFolderW(&info);
        if(item){
            wchar_t selected[MAX_PATH]{};
            bool ok=SHGetPathFromIDListW(item,selected)!=FALSE;CoTaskMemFree(item);
            if(ok){pref.set(L"folder",selected);pref.root=selected;}
        }
    }

    void showFolder(){
        wstring path=page==Page::Review?edit.file:recent;
        if(path.empty()){ensure(pref.root);path=pref.root;}
        else path=path.substr(0,path.find_last_of(L'\\'));
        if(INT_PTR(ShellExecuteW(win,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
            fail(tr(L"无法打开文件或文件夹，请检查默认应用。"));
    }
    void start(){
        Capture s;
        s.rect=rect;s.desktopAudio=sound;s.mic=mic;s.fps=fps;s.cursor=cursor;s.height=resolution;s.codec=codec;
        if(page==Page::Write)s.board=&board.canvas;
        const auto mode=s.board?L"白板录制":area?L"区域录制":L"全屏录制";
        if(!s.board && IsRectEmpty(&s.rect))fail(tr(L"没有可用的显示器。"));
        wstring subject=s.board?board.subject():area?
            to_wstring(rect.right-rect.left)+L"x"+to_wstring(rect.bottom-rect.top):L"Display "+to_wstring(monitor+1);
        auto path=paths::recording(pref.root,pref.storage,mode,pref.topic,subject).wstring();
        status.clear();focus=hover=0;listening=false;exporting=false;
        auto job=std::make_unique<Task>();
        job->launch([s,path](Task& t){
            if(!s.board)Sleep(300);
            if(!t.cancel)record(s,path,t);
        });
        task=std::move(job);
        if(!s.board)ShowWindow(win,SW_MINIMIZE);
        SetWindowTextW(win,(L"WinkNya   ·   "+wstring(tr(L"停止录制"))+L"   "+pref.label()).c_str());
        refresh();
    }
    void stop(){if(task){task->cancel=true;refresh();}}
    void beginExport(){
        preview.stop();
        auto copy=edit;
        if(copy.until-copy.from<second/100)fail(tr(L"片段太短，无法裁剪"));
        wstring suffix=edit.fps?L"_"+to_wstring(edit.fps)+L"帧":L"_剪辑";
        auto path=paths::derived(pref.root,pref.storage,copy.file,suffix,L".mp4").wstring();
        auto job=std::make_unique<Task>();
        job->launch([copy,path](Task& t){exportClip(copy,path,t);});
        task=std::move(job);status.clear();exporting=true;focus=hover=0;
    }
    void finish(){
        task->join();
        bool wasExport=exporting;
        auto failure=task->failure,path=task->result;
        bool lost=task->lostAudio;
        task.reset();exporting=false;focus=hover=0;
        SetWindowTextW(win,L"WinkNya");
        if(IsIconic(win))ShowWindow(win,SW_RESTORE);
        if(!path.empty()){
            recent=path;
            if(!closing && page!=Page::Write)openVideo(path);
            notice(lost?tr(L"音频设备断开，已保留视频。"):wasExport?
                      tr(L"剪辑副本已保存"):tr(L"视频已保存"));
        }
        if(!failure.empty()){
            closing=false;
            MessageBoxW(win,failure.c_str(),L"WinkNya",MB_ICONWARNING);
        }
        refresh();
        if(closing){closing=false;PostMessageW(win,WM_CLOSE,0,0);}
    }
    void hotkey(UINT key,UINT mods){
        if(!Preferences::valid(key,mods))return;
        listening=false;
        if(key==pref.key && mods==pref.mods && registered)return;
        int next=keyId==13?14:13;
        if(!RegisterHotKey(win,next,mods|MOD_NOREPEAT,key)){notice(tr(L"快捷键被占用，已保留原设置"));return;}
        if(registered)UnregisterHotKey(win,keyId);
        keyId=next;registered=true;
        pref.key=key;pref.mods=mods;
        pref.set(L"key",to_wstring(key));pref.set(L"mods",to_wstring(mods));
    }
    void action(int id){
        if(choosing || !id)return;
        choosing=true;
        struct End {bool& flag;~End(){flag=false;}} guard{choosing};
        if(task && (task->cancel || (id!=Pause && id!=Cancel &&
           (exporting || (id!=Start && page!=Page::Write)))))return;
        if(listening && id!=Key)listening=false;
        if(id>=Shade && id<Shade+4){board.ink=id-Shade;board.erase=false;}
        switch(id){
        case Home:
            preview.stop();preview.video.reset();page=Page::Start;focus=hover=0;status.clear();break;
        case Language:{
            vector<wstring> options;
            for(int i=0;i<=lang::count;++i)options.push_back(lang::label(i));
            auto i=menu(options,pref.language,Language);
            if(i>=0){pref.language=i;lang::use(i);pref.set(L"language",to_wstring(i));}
            break;
        }
        case Feedback:
            if(INT_PTR(ShellExecuteW(win,L"open",L"https://github.com/fulingmiao/WinkNya/issues/new?template=feedback.yml&build=WinkNya%201.13.2%20compat&title=%5BWinkNya%5D%20",nullptr,nullptr,SW_SHOWNORMAL))<=32)
                throw wstring(tr(L"无法打开默认浏览器。请在浏览器中打开下方反馈网址。"))+L"\nhttps://github.com/fulingmiao/WinkNya/issues";
            break;
        case Layout:{
            int i=menu({tr(L"按内容分类"),tr(L"隐藏内容名"),tr(L"不分目录")},pref.storage,Layout);
            if(i>=0){pref.storage=i;pref.set(L"storage",to_wstring(i));}
            break;
        }
        case Folder:showFolder();break;
        case ChooseFolder:chooseFolder();break;
        case Open:openVideo(openFile(false));break;
        case Recent:openVideo(recent.empty()?openFile(false):recent);break;
        case Monitor:
            if(!area){
                vector<wstring> names;
                for(auto& m:monitors){
                    names.push_back(to_wstring(names.size()+1)+L"    "+to_wstring(m.rect.right-m.rect.left)+
                         L" × "+to_wstring(m.rect.bottom-m.rect.top)+(m.primary?L"    "+wstring(tr(L"主屏幕")):L""));
                }
                auto n=menu(names,monitor,Monitor);
                if(n>=0 && n<int(monitors.size())){monitor=n;rect=monitors[n].rect;}
                break;
            }
            [[fallthrough]];
        case Area:{
            Region picker;
            if(picker.choose(win,rect))area=true;
            break;
        }
        case Full:area=false;if(!monitors.empty())rect=monitors[monitor].rect;break;
        case BoardMode:if(!board.canvas.read())board.render();page=Page::Write;hover=focus=0;break;
        case Sound:sound=!sound;pref.set(L"system",to_wstring(sound));break;
        case Mic:mic=!mic;break;
        case Cursor:cursor=!cursor;pref.set(L"cursor",to_wstring(cursor));break;
        case Fps:fps=chooseValue({15,20,24,25,30,48,50,60},fps,L" fps",Fps);pref.set(L"fps",to_wstring(fps));break;
        case Size:resolution=chooseValue({360,480,540,720,900,1080,1440,2160},resolution,L"p",Size);pref.set(L"height",to_wstring(resolution));break;
        case Key:listening=!listening;break;
        case Start:if(task)stop();else if(page!=Page::Review)start();break;
        case Pause:if(task)task->paused=!task->paused;break;
        case Pen:board.erase=false;break;
        case Erase:board.erase=true;break;
        case Weight:{
            auto n=menu({tr(L"细"),tr(L"中"),tr(L"粗")},board.weight,Weight);
            if(n>=0)board.weight=n;break;
        }
        case Undo:board.history(-1);break;
        case Redo:board.history(1);break;
        case Clear:board.clear();break;
        case Import:{auto file=openFile(true);if(!file.empty())board.append(file);break;}
        case Save:board.save(paths::recording(pref.root,pref.storage,L"白板截图",pref.topic,board.subject(),L".png").wstring());notice(tr(L"已保存白板图片"));break;
        case Blank:board.append();break;
        case Prior:if(board.page>0)board.select(board.page-1);break;
        case Next:if(board.page+1<board.pages.size())board.select(board.page+1);break;
        case Play:
            if(preview.playing)preview.stop();
            else{
                if(head<edit.from || head>=edit.until-second/100)head=edit.from;
                preview.play(edit.file,head,edit.until,edit.mute);
            }
            break;
        case SetStart:preview.stop();if(head<edit.until-second/100)edit.from=head;else notice(tr(L"片段太短，无法裁剪"));break;
        case SetEnd:preview.stop();if(head>edit.from+second/100)edit.until=head;else notice(tr(L"片段太短，无法裁剪"));break;
        case Reset:edit.from=0;edit.until=preview.video->info.duration;edit.zoom=1;edit.fps=0;edit.mute=false;seek(0);break;
        case Target:
            preview.stop();edit.fps=chooseValue({0,24,25,30,48,50,60,72,90,120,144,165,180,240},edit.fps,L" fps",Target);break;
        case Mute:preview.stop();edit.mute=!edit.mute;break;
        case Zoom:{
            constexpr float zooms[]{1.f,1.25f,1.5f,2.f};int current=0;
            for(int i=0;i<4;i++)if(edit.zoom==zooms[i])current=i;
            int i=menu({L"1×",L"1.25×",L"1.5×",L"2×"},current,Zoom);
            if(i>=0)edit.zoom=zooms[i];break;
        }
        case Codec:{
            int n=menu({L"H.264",L"HEVC",L"AV1"},page==Page::Review?edit.codec:codec,Codec);
            if(n>=0){
                if(page==Page::Review)edit.codec=n;
                else{codec=n;pref.set(L"codec",to_wstring(n));}
            }
            break;
        }
        case Export:beginExport();break;
        case Cancel:stop();break;
        }
        refresh();
    }

    void keyDown(UINT key){
        if(choosing)return;
        bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
        bool shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
        bool alt=(GetKeyState(VK_MENU)&0x8000)!=0;
        if(listening){
            if(key==VK_ESCAPE)listening=false;
            else hotkey(key,(ctrl?MOD_CONTROL:0)|(alt?MOD_ALT:0)|(shift?MOD_SHIFT:0));
            refresh();return;
        }
        if(key==VK_ESCAPE){
            if(task){if(exporting)action(Cancel);else action(Start);}
            else if(page!=Page::Start)action(Home);
            return;
        }
        if(key==VK_TAB && !hits.empty()){
            auto i=std::find_if(hits.begin(),hits.end(),[&](auto& h){return h.id==focus;});
            int n=int(hits.size());
            int item=i==hits.end()?(shift?n-1:0):(int(i-hits.begin())+(shift?n-1:1))%n;
            focus=hits[item].id;refresh();return;
        }
        if(key==VK_RETURN && focus){
            auto i=std::find_if(hits.begin(),hits.end(),[&](auto& h){return h.id==focus;});
            if(i!=hits.end())action(focus);
            return;
        }
        if(task && key==VK_SPACE){action(Pause);return;}
        if(page==Page::Review && !task){
            if(key==VK_SPACE)action(Play);
            if(key==VK_LEFT || key==VK_RIGHT){
                auto fps0=std::clamp(preview.video->info.fps,1.,240.);
                auto step=shift?second:Tick(double(second)/fps0+.5);
                seek(head+(key==VK_LEFT?-step:step));
            }else if(key=='I')action(SetStart);
            else if(key=='O' && !ctrl)action(SetEnd);
            else if(ctrl && key=='O')action(Open);
        }
        if(page==Page::Write){
            if(ctrl && key=='O')action(Import);
            else if(ctrl && key=='Z')action(Undo);
            else if(ctrl && key=='Y')action(Redo);
            else if(ctrl && key=='S')action(Save);
            else if(key==VK_PRIOR)action(Prior);
            else if(key==VK_NEXT)action(Next);
            else if(key=='E')action(Erase);
            else if(key=='B')action(Pen);
        }else if(page==Page::Start && !task && ctrl && key=='O')action(Open);
    }
    void stroke(Point p,bool first){
        auto x=Board::width*std::clamp((p.X-paper.X)/paper.Width,0.f,1.f);
        auto y=Board::height*std::clamp((p.Y-paper.Y)/paper.Height,0.f,1.f);
        if(first)board.start(x,y);else board.move(x,y);
        strokePending=true;
    }
    void endDrag(){
        down=drag=0;
        if(board.writing){
            board.writing=false;board.render();strokePending=false;
        }
        if(GetCapture()==win)ReleaseCapture();
        refresh();
    }
    void timer(){
        if(choosing)return;
        if(task && task->done){finish();return;}
        if(strokePending){board.render();strokePending=false;refresh();}
        if(preview.playing){
            try{head=preview.update();}
            catch(...){preview.stop();throw;}
            refresh();
        }
        if(!status.empty() && now()>=showUntil){status.clear();refresh();}
        if(task && !IsIconic(win) && now()>=nextTick){nextTick=now()+second/8;refresh();}
    }
    Tick nextTick{};
    LRESULT handle(UINT msg,WPARAM wp,LPARAM lp){
        switch(msg){
        case WM_CREATE:
            monitorsChanged();
            registered=RegisterHotKey(win,keyId,pref.mods|MOD_NOREPEAT,pref.key)!=FALSE;
            if(Preferences::valid(pref.pauseKey,pref.pauseMods))
                RegisterHotKey(win,15,pref.pauseMods|MOD_NOREPEAT,pref.pauseKey);
            SetTimer(win,tickTimer,16,nullptr);
            DragAcceptFiles(win,TRUE);
            return 0;
        case WM_TIMER:if(wp==tickTimer)timer();return 0;
        case WM_SIZE:if(wp!=SIZE_MINIMIZED)refresh();return 0;
        case WM_DISPLAYCHANGE:
            if(task && page==Page::Start){stop();notice(tr(L"屏幕分辨率已经变化，请重新选择范围。"));}
            monitorsChanged();refresh();return 0;
        case WM_GETMINMAXINFO:{
            auto info=reinterpret_cast<MINMAXINFO*>(lp);
            info->ptMinTrackSize={650,505};return 0;
        }
        case WM_ERASEBKGND:return 1;
        case WM_PRINTCLIENT:paint(reinterpret_cast<HDC>(wp));return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps{};auto dc=BeginPaint(win,&ps);
            try{if(!IsIconic(win))paint(dc);}
            catch(...){EndPaint(win,&ps);throw;}
            EndPaint(win,&ps);return 0;
        }
        case WM_SETCURSOR:
            if(LOWORD(lp)==HTCLIENT){
                SetCursor(LoadCursorW(nullptr,hover==Sheet?IDC_CROSS:hover==Timeline?IDC_SIZEWE:hover?IDC_HAND:IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE:{
            auto p=logical(lp);
            if(drag==Sheet)stroke(p,false);
            else if(drag)adjust(p,false);
            else{
                int id=find(p);
                if(id!=hover){
                    hover=id;refresh();
                    TRACKMOUSEEVENT ev{sizeof ev,TME_LEAVE,win,0};TrackMouseEvent(&ev);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:hover=0;refresh();return 0;
        case WM_LBUTTONDOWN:{
            if(choosing)return 0;
            auto p=logical(lp);
            int target=find(p);
            if(!target)return 0;
            focus=0;down=target;SetCapture(win);
            if(target==Sheet && page==Page::Write){drag=Sheet;stroke(p,true);}
            if(target==Timeline && !task && page==Page::Review){
                preview.stop();
                Tick t=where(p),radius=std::max<Tick>(1,preview.video->info.duration/70);
                Tick left=std::abs(t-edit.from),right=std::abs(t-edit.until);
                drag=std::min(left,right)<radius?(left<=right?SetStart:SetEnd):Timeline;
                adjust(p,false);
            }
            refresh();return 0;
        }
        case WM_LBUTTONUP:{
            auto p=logical(lp);
            auto click=down && !drag && down==find(p)?down:0;
            if(drag==Sheet)stroke(p,false);
            else if(drag && !task && page==Page::Review)adjust(p,true);
            endDrag();
            if(click)action(click);
            return 0;
        }
        case WM_CAPTURECHANGED:if(down || drag)endDrag();return 0;
        case WM_SYSKEYDOWN:if(!listening)break;[[fallthrough]];
        case WM_KEYDOWN:keyDown(UINT(wp));return 0;
        case WM_HOTKEY:
            if(choosing || listening || exporting || drag)return 0;
            if(wp==15 && task)action(Pause);
            else if(wp==UINT_PTR(keyId) && page!=Page::Review)action(Start);
            return 0;
        case WM_DROPFILES:{
            auto files=reinterpret_cast<HDROP>(wp);
            wchar_t path[32768]{};
            auto len=DragQueryFileW(files,0,path,DWORD(std::size(path)));DragFinish(files);
            if(choosing || task || !len || len>=std::size(path))return 0;
            wstring name(path);
            auto dot=name.find_last_of(L'.');
            if(dot!=wstring::npos && !_wcsicmp(name.c_str()+dot,L".mp4"))openVideo(name);
            else if(page==Page::Write)board.append(name);
            else notice(tr(L"请选择 MP4 视频。"));
            refresh();return 0;
        }
        case restore:ShowWindow(win,SW_RESTORE);SetForegroundWindow(win);return 0;
        case WM_CLOSE:
            if(choosing)return 0;
            if(task){closing=true;stop();return 0;}
            if(board.dirty() && MessageBoxW(win,tr(L"关闭后将丢失未保存的板书，仍要关闭吗？"),
                L"WinkNya",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return 0;
            DestroyWindow(win);return 0;
        case WM_DESTROY:
            KillTimer(win,tickTimer);
            if(registered)UnregisterHotKey(win,keyId);
            UnregisterHotKey(win,15);PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(win,msg,wp,lp);
    }
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
        auto p=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            p=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            p->win=hwnd;SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        if(!p)return DefWindowProcW(hwnd,msg,wp,lp);
        try{return p->handle(msg,wp,lp);}
        catch(...){
            auto text=error();
            p->choosing=true;p->preview.stop();p->drag=p->down=0;
            p->strokePending=p->board.writing=false;
            if(GetCapture()==hwnd)ReleaseCapture();
            if(IsIconic(hwnd))ShowWindow(hwnd,SW_RESTORE);
            MessageBoxW(hwnd,text.c_str(),L"WinkNya",MB_ICONWARNING);
            p->choosing=false;return 0;
        }
    }
    int show(int command,const wstring& path){
        pref.load();
        sound=pref.systemSound && audioAvailable(false);
        cursor=pref.cursor;fps=pref.fps;resolution=pref.height;codec=pref.codec;
        art.load(instance,FindResourceW(instance,MAKEINTRESOURCEW(102),RT_RCDATA));
        logo.loadIcon(instance);
        WNDCLASSEXW wc{sizeof wc};
        wc.hInstance=instance;wc.lpszClassName=windowClass;wc.lpfnWndProc=proc;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
        wc.hIconSm=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
        if(!RegisterClassExW(&wc))fail(tr(L"无法创建主窗口。"));
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        auto dc=GetDC(nullptr);float dpi=GetDeviceCaps(dc,LOGPIXELSX)/96.f;ReleaseDC(nullptr,dc);
        float k=std::min({dpi,(work.right-work.left-48)/float(width),(work.bottom-work.top-70)/float(height)});
        RECT size{0,0,LONG(width*k),LONG(height*k)};
        AdjustWindowRect(&size,WS_OVERLAPPEDWINDOW,FALSE);
        int w=size.right-size.left,h=size.bottom-size.top;
        if(!CreateWindowExW(WS_EX_APPWINDOW,windowClass,L"WinkNya",WS_OVERLAPPEDWINDOW,
                (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,this))
            fail(tr(L"无法创建主窗口。"));
        if(!path.empty()){
            try{
                auto dot=path.find_last_of(L'.');
                if(dot==wstring::npos || _wcsicmp(path.c_str()+dot,L".mp4"))fail(tr(L"请选择 MP4 视频。"));
                openVideo(path);
            }catch(...){notice(error());}
        }
        ShowWindow(win,command);UpdateWindow(win);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0){
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        return int(msg.wParam);
    }
};
} // namespace

int run(HINSTANCE instance,int show,const wstring& path){
    auto existing=FindWindowW(windowClass,nullptr);
    if(existing){PostMessageW(existing,restore,0,0);return 0;}
    struct Runtime{
        HRESULT hr=OleInitialize(nullptr);
        ULONG_PTR token{};
        ~Runtime(){if(token)gp::GdiplusShutdown(token);if(SUCCEEDED(hr))OleUninitialize();}
    } resources;
    gp::GdiplusStartupInput opts;
    if(gp::GdiplusStartup(&resources.token,&opts,nullptr)!=gp::Ok)fail(tr(L"无法创建主窗口。"));
    App app;app.instance=instance;
    return app.show(show,path);
}
} // namespace classic
