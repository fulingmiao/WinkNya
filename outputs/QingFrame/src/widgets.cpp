#include "widgets.hpp"
#include "title_ai.hpp"
namespace qf {
wstring padName(int k){
    switch(k){
    case 0:return L"—";
    case VK_LBUTTON:return L"M1";case VK_RBUTTON:return L"M2";case VK_MBUTTON:return L"M3";
    case VK_XBUTTON1:return L"M4";case VK_XBUTTON2:return L"M5";
    case VK_CONTROL:return L"Ctrl";case VK_MENU:return L"Alt";case VK_SHIFT:return L"Shift";
    case VK_SPACE:return L"Space";case VK_ESCAPE:return L"Esc";case VK_RETURN:return L"Enter";
    case VK_LEFT:return L"←";case VK_UP:return L"↑";case VK_DOWN:return L"↓";case VK_RIGHT:return L"→";
    case VK_BACK:return L"⌫";case VK_TAB:return L"Tab";case VK_DELETE:return L"Del";
    }
    if((k>='A' && k<='Z') || (k>='0' && k<='9'))return wstring(1,wchar_t(k));
    if(k>=VK_F1 && k<=VK_F24)return L"F"+to_wstring(k-VK_F1+1);
    wchar_t result[32]{};
    auto sc=MapVirtualKeyW(UINT(k),MAPVK_VK_TO_VSC_EX);
    if(sc && GetKeyNameTextW(LONG(((sc&255)<<16)|((sc&0xff00)?0x01000000:0)),result,32))return result;
    return L"#"+to_wstring(k);
}
wstring padLabel(const Decorations& d,int i){
    if(!d.bindings[i] || d.labels[i].empty())return padName(d.bindings[i]);
    return d.labels[i];
}
unsigned KeyPulses::update(unsigned pressed,Tick at,int hold){
    unsigned down=0;
    for(int i=0;i<padKeys;i++){
        if(pressed&(1u<<i))until[i]=at+ms*hold;
        if(at<until[i])down|=1u<<i;
    }
    return down;
}
std::shared_ptr<const Image> WidgetPainter::paint(int w,int h,const std::function<void(Canvas&)>& draw){
    if(!canvas)canvas=std::make_unique<Canvas>(true);
    HDC dc=CreateCompatibleDC(nullptr);
    if(!dc)throw std::bad_alloc();
    Finally release([&]{DeleteDC(dc);});
    BITMAPINFO bi{};auto& head=bi.bmiHeader;
    head.biSize=sizeof head;head.biWidth=2*w;head.biHeight=-2*h;head.biPlanes=1;head.biBitCount=32;
    void* bits{};
    auto bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap)throw std::bad_alloc();
    auto restore=SelectObject(dc,bitmap);
    Finally tidy([&]{SelectObject(dc,restore);DeleteObject(bitmap);});
    canvas->begin(dc,2*w,2*h,192);
    draw(*canvas);
    canvas->end();GdiFlush();
    auto result=std::make_shared<Image>();
    result->w=2*w;result->h=2*h;
    auto begin=static_cast<const BYTE*>(bits);
    result->bgra.assign(begin,begin+size_t(2*w)*2*h*4);
    return result;
}
std::shared_ptr<const Image> WidgetPainter::song(const NowPlaying& now){
    if(!now)return {};
    return paint(312,66,[&](Canvas& c){
        c.box({3,4,306,61},18,0x0a1630,.24f);
        c.box({2,1,308,61},18,0x0b1933,.90f);
        c.stroke({2.5f,1.5f,307,60},17.5f,0xffffff,1,.19f);
        c.gradient({12,10,42,42},13,0x65b6ff,0x345afb,true);
        c.line({28,36},{28,24},0xffffff,2.5f);
        c.line({28,24},{40,21.5f},0xffffff,3.f);
        c.line({40,22},{40,34},0xffffff,2.5f);
        c.dot(25.5f,36.5f,3.9f,0xffffff);
        c.dot(37.5f,34.5f,3.9f,0xffffff);
        bool subtitle=!now.artist.empty();
        c.text(now.title,{66,subtitle?7.f:14.f,229,subtitle?27.f:35.f},16,0xffffff,650);
        if(subtitle)c.text(now.artist,{66,32,229,21},13,0xc8dcff,450);
    });
}
namespace {
// WinkNya's own drawing, rendered directly at two times the logical size.
void drawPet(Canvas& c,unsigned down,bool blink,float left,float right){
    constexpr Color outline=0x1a345d,fur=0xfcfdff,blue=0x397cf1,inner=0xffb8c1;
    bool l=(down&0x0f)!=0,r=(down&0xf0)!=0;
    if(left<0)left=l?1.f:0.f;
    if(right<0)right=r?1.f:0.f;
    auto y=3.f*std::max(left,right);
    c.translate(0,y);
    // A curling, striped tail and a small hood.
    c.line({207,92},{229,92},outline,20);
    Pt tail{239+5*(right-left),68-y*2};
    c.line({229,92},{241,79},outline,20);
    c.line({241,79},tail,outline,20);
    c.line({207,92},{229,92},0x85beff,14);
    c.line({229,92},{241,79},0x85beff,14);
    c.line({241,79},tail,fur,14);
    c.box({91,67,130,54},27,outline);
    c.box({95,71,122,52},25,blue);
    c.box({121,71,70,46},23,fur);
    for(int sign:{-1,1}){
        float s=float(sign);
        c.poly({{156+56*s,55},{156+52*s,9},{156+47*s,7},{156+17*s,33}},outline,true);
        c.poly({{156+52*s,54},{156+48*s,12},{156+23*s,34}},fur,true);
        c.poly({{156+46*s,44},{156+44*s,21},{156+28*s,35}},inner,true);
    }
    c.box({96,22,120,68},33,outline);
    c.box({100,26,112,60},30,fur);
    c.line({152,28},{149,34},0x99c6fd,5);
    c.line({162,28},{159,34},0x99c6fd,5);
    for(int sign:{-1,1}){
        float s=float(sign);
        const float a=156+20*s;
        c.box({156+57*s-9,43,18,32},9,outline);
        c.box({156+57*s-6,46,12,26},6,blue);
        c.box({156+57*s-4,49,8,10},4,0x8bd4ff);
        if(blink || (l && r && s>0))c.line({a-5,57},{a+5,57},outline,3.7f);
        else{
            c.box({a-4,49,8,13},4,outline);
            c.dot(a-1,52,1.5f,fur);
        }
        c.box({a+8*s-7,65,14,5},2.5f,inner);
        c.line({156,62},{156+4*s,66},outline,2.6f);
        c.line({156+4*s,66},{156+8*s,63},outline,2.6f);
    }
    c.translate();
    for(int sign:{-1,1}){
        float s=float(sign);
        bool tap=sign<0?l:r;
        float dip=sign<0?left:right;
        float a=156+(63+7*dip)*s,b=86.f+18*dip;
        c.line({156+44*s,90},{a,b},outline,26);
        c.line({156+44*s,90},{a,b},fur,20);
        c.line({a-3,b+3},{a-3,b+6},0xabc7e6,1.6f);
        c.line({a+3,b+3},{a+3,b+6},0xabc7e6,1.6f);
        if(tap && dip>.75f){
            c.line({a+14*s,91},{a+20*s,83},0xffab4f,3.f);
            c.line({a+19*s,96},{a+28*s,93},0xffc468,3.f);
        }
    }
}
}
std::shared_ptr<const Image> WidgetPainter::pad(const Decorations& d,unsigned down,bool builtin,bool blink,float left,float right){
    if(!builtin && !d.keys)return {};
    const int h=builtin?149:50;
    return paint(312,h,[&](Canvas& c){
        float y=float(h-46);
        if(builtin)drawPet(c,down,blink,left,right);
        c.box({3,y+2,306,43},12,0x0c152c,.3f);
        c.box({2,y,308,42},12,0x132541,.95f);
        c.stroke({2.5f,y+.5f,307,41},11.5f,0xb4d4ff,1,.55f);
        for(int i=0;i<padKeys;i++){
            float x=8+i*37.5f;
            bool tap=(down&(1u<<i))!=0;
            float top=y+(tap?8.f:5.f);
            c.box({x,y+8,33.5f,29},7,tap?0x3578dd:0x8aa6cb);
            c.box({x,top,33.5f,29},7,tap?0x57a0ff:0xf1f7ff);
            if(d.keys){
                auto caption=padLabel(d,i);
                auto size=std::clamp(13.f*29/std::max(1.f,c.measure(caption,13,650)),8.5f,13.f);
                c.text(caption,{x+1,top,31.5f,29},size,tap?0xffffff:0x132846,650,Align::Center);
            }else c.dot(x+16.75f,top+14.5f,2.25f,tap?0xffffff:0x7495be);
        }
    });
}

Box widgetBox(Dims out,Dims pixels,int corner,int size,int offset){
    if(out.w<=0 || out.h<=0 || pixels.w<=0 || pixels.h<=0)return {};
    const float unit=float(std::min(out.w,out.h));
    const float margin=std::max(2.f,std::round(unit*.023f));
    float scale=unit*(.254f+.09f*std::clamp(size,0,2))/pixels.w;
    scale=std::min(scale,unit*.235f/pixels.h);
    float w=std::max(1.f,std::round(pixels.w*scale)),h=std::max(1.f,std::round(pixels.h*scale));
    float inset=std::min(out.h-margin-h,margin+std::round(unit*offset/1000.f));
    return {(corner&1)?out.w-margin-w:margin,(corner&2)?out.h-inset-h:inset,w,h};
}
Box widgetBox(Dims out,const WidgetFrame& tile){
    return tile.pixels?widgetBox(out,{tile.pixels->w,tile.pixels->h},tile.corner,tile.size,tile.offset):Box{};
}
int cameraClearance(const Options& o,int corner){
    return o.camera && o.corner==corner?197+58*o.cameraSize:0;
}
WidgetFrame SongArt::tile(const NowPlaying& song,int corner,int size,int offset){
    if(previous!=song){cached=painter.song(song);previous=song;}
    return {cached,corner,size,offset};
}
RecordingWidgets::RecordingWidgets(const Options& options,State& st):o(options),state(st){
    auto& d=o.extras;
    state.widgets.fallback=d.cat && d.petWindow && !validPet(d.petWindow,d.petPid);
#ifdef QF_TEST
    if(state.songFixture)return;
#endif
    if(d.music && d.player!=ManualMusic)watcher=std::make_unique<SongWatcher>(d.player);
}
RecordingWidgets::~RecordingWidgets(){state.widgets.clear();}
void RecordingWidgets::pause(bool paused){
    if(watcher)watcher->suspend(paused);
    if(!paused)return;
    keys={};pressed=0;previous=~0u;
    state.widgets.live=false;
}
void RecordingWidgets::sample(const Target& t,Tick at){
    auto& d=o.extras;
    if((!d.keys && (!d.cat || (d.petWindow && !state.widgets.fallback))) || at-sampleTime<5*ms)return;
    sampleTime=at;
    unsigned mask=0;
#ifdef QF_TEST
    if(state.padFixture)mask=state.padFixture(at);
    else
#endif
    {
        DWORD pid{};
        auto foreground=GetForegroundWindow();
        GetWindowThreadProcessId(foreground,&pid);
        if(!foreground || pid==GetCurrentProcessId() || (t.mode==Mode::Window && pid!=t.pid)){
            keys={};pressed=0;return;
        }
        // No hook, text reconstruction or keystroke log. Only the high
        // (currently down) bit of the opt-in bindings affects the next image.
        for(int i=0;i<padKeys;i++){
            int vk=d.bindings[i];
            if(vk && (GetAsyncKeyState(vk)&0x8000))mask|=1u<<i;
        }
    }
    pressed=keys.update(mask,at,d.hold);
}
void RecordingWidgets::frame(Tick at,MusicTrack* deferred){
    auto& d=o.extras;
    bool changed=!state.widgets.live;
    bool builtin=d.cat && (!d.petWindow || state.widgets.fallback);
    bool blink=builtin && at%(5*sec)>4850*ms;
    auto& pad=tiles[1];
    // A contact registers on the next frame. Ease the paw back during
    // the end of the hold. Quantize the return to avoid redrawing idle tiles.
    auto dip=[&](int first){
        if(!builtin || !(pressed & (15u<<first)))return 0u;
        auto start=keys.until.begin()+first;
        Tick release=*std::max_element(start,start+4);
        float remaining=std::clamp(float(release-at)/(ms*std::min(100,d.hold/2)),0.f,1.f);
        return unsigned(std::lround(4.f*remaining*remaining*(3-2*remaining)));
    };
    unsigned left=dip(0),right=dip(4);
    unsigned pose=pressed|(left<<8)|(right<<11);
    if((d.cat || d.keys) && (previous!=pose || builtin!=wasBuiltin || blink!=blinked)){
        pad={painter.pad(d,pressed,builtin,blink,left*.25f,right*.25f),d.padCorner,d.size,cameraClearance(o,d.padCorner)};
        previous=pose;wasBuiltin=builtin;blinked=blink;
        changed=true;
    }
    if(d.music){
        NowPlaying next;
#ifdef QF_TEST
        if(state.songFixture)next=state.songFixture(at);
        else
#endif
        if(d.player==ManualMusic)next.title=plainLine(d.manual,96);
        else if(watcher)next=watcher->current();
        if(!d.artist || !next)next.artist.clear();
        if(next!=now){
            now=next;
            if(deferred){
                deferred->corner=d.songCorner;deferred->size=d.size;
                if(!deferred->changes.empty() && deferred->changes.back().time==at)deferred->changes.back().song=now;
                else if(deferred->changes.size()<4096)deferred->changes.push_back({at,now});
            }
            tiles[0]={painter.song(now),d.songCorner,d.size,cameraClearance(o,d.songCorner)};
            changed=true;
        }
        if(changed && d.songCorner==d.padCorner){
            auto& song=tiles[0];
            song.offset=cameraClearance(o,d.songCorner);
            if(d.cat && d.petWindow && !builtin)song.offset+=d.keys?325:250;
            else if(pad.pixels)song.offset+=int(widgetBox({1000,1000},pad).h)+12;
            if(deferred)deferred->offset=song.offset;
        }else if(deferred)deferred->offset=tiles[0].offset;
    }
    if(changed){
        std::lock_guard lock(state.widgets.guard);
        state.widgets.tiles=tiles;
        state.widgets.live=true;
    }
}
namespace {
bool showPixels(HWND h,const Image& img,RECT area){
    const int w=width(area),ht=height(area);
    if(w<1 || ht<1 || w>8192 || ht>8192)return false;
    BITMAPINFO bi{};auto& head=bi.bmiHeader;
    head.biSize=sizeof head;head.biWidth=w;head.biHeight=-ht;head.biPlanes=1;head.biBitCount=32;
    HDC dc=CreateCompatibleDC(nullptr);if(!dc)return false;
    Finally close([&]{DeleteDC(dc);});
    void* bits{};
    HBITMAP b=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!b)return false;
    auto saved=SelectObject(dc,b);
    Finally cleanup([&]{SelectObject(dc,saved);DeleteObject(b);});
    // Resize only the small changed tile, keeping premultiplied alpha.
    auto* dest=static_cast<BYTE*>(bits);
    for(int y=0;y<ht;++y){
        float fy=std::clamp((y+.5f)*img.h/ht-.5f,0.f,img.h-1.f);
        int yy=int(fy),v=int((fy-yy)*256);
        auto* a=img.bgra.data()+yy*img.w*4;
        auto* lower=a+(yy+1<img.h?img.w*4:0);
        for(int x=0;x<w;++x){
            float fx=std::clamp((x+.5f)*img.w/w-.5f,0.f,img.w-1.f);
            int xx=int(fx),u=int((fx-xx)*256);
            int x0=4*xx,x1=4*std::min(xx+1,img.w-1);
            for(int i=0;i<4;++i){
                int top=a[x0+i]*(256-u)+a[x1+i]*u;
                int bottom=lower[x0+i]*(256-u)+lower[x1+i]*u;
                *dest++=BYTE((top*(256-v)+bottom*v+32768)>>16);
            }
        }
    }
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    POINT origin{},target{area.left,area.top};SIZE size{w,ht};
    if(!UpdateLayeredWindow(h,nullptr,&target,&size,dc,&origin,0,&blend,ULW_ALPHA))return false;
    if(!IsWindowVisible(h))ShowWindow(h,SW_SHOWNOACTIVATE);
    return true;
}
}
WidgetMonitor::Layer::~Layer(){if(window)DestroyWindow(window);}
void WidgetMonitor::Layer::hide(){
    if(window && displayed)ShowWindow(window,SW_HIDE);
    displayed.reset();
}
void WidgetMonitor::Layer::show(const WidgetFrame& tile,RECT target){
    if(!tile.pixels){hide();return;}
    if(!window){
        window=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT|WS_EX_TOPMOST,
            L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!window)return;
    }
    auto b=widgetBox(sizeOf(target),tile);
    RECT dest{target.left+LONG(b.x),target.top+LONG(b.y),target.left+LONG(b.right()),target.top+LONG(b.bottom())};
    if(displayed==tile.pixels && EqualRect(&area,&dest))return;
    if(!displayed && !SetWindowDisplayAffinity(window,WDA_EXCLUDEFROMCAPTURE))return;
    if(!showPixels(window,*tile.pixels,dest)){hide();return;}
    area=dest;displayed=tile.pixels;
}
void WidgetMonitor::update(const Target& t,WidgetFeed& feed){
    if(!feed.live){hide();return;}
    RECT bounds=t.mode==Mode::Area?t.area:t.screen;
    if(t.mode==Mode::Window){
        DWORD pid{};GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        if(!IsWindow(t.window) || t.pid!=pid || IsIconic(t.window)){hide();return;}
        if(FAILED(DwmGetWindowAttribute(t.window,DWMWA_EXTENDED_FRAME_BOUNDS,&bounds,sizeof bounds)))
            GetWindowRect(t.window,&bounds);
    }
    std::array<WidgetFrame,2> tiles;
    {std::lock_guard lock(feed.guard);tiles=feed.tiles;}
    for(int i=0;i<2;i++)layers[i].show(tiles[i],bounds);
}
void WidgetMonitor::hide(){for(auto& layer:layers)layer.hide();}
} // namespace qf
