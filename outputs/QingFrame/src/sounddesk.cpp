#include "ui.hpp"
#include "routes.hpp"

namespace qf {
namespace {
constexpr float speakerY=65, appY=174, microphoneY=382;
constexpr float sliderX=205,sliderW=123;
float rowTop(int channel){
    return channel==0?speakerY:channel==1?microphoneY:appY+48*(channel-2);
}
int *volume(Options& o,int channel){
    if(channel==0)return &o.systemLevel;
    if(channel==1)return &o.micLevel;
    auto i=size_t(channel-2);
    if(o.sound.mode==AudioMode::Only && i<o.sound.include.size())return &o.sound.include[i].gain;
    return nullptr;
}
int maxGain(int channel){ return channel==1?200:150; }
int volumeAt(float fraction,int limit){
    int value=int(std::lround(std::clamp(fraction,0.f,1.f)*limit));
    return abs(value-100)<3?100:value;
}
void rail(Canvas& c,float x,float cy,float width,float amount,int limit,bool mute,bool hot=false,float peak=-1){
    float used=width*std::clamp(amount/limit,0.f,1.f);
    c.box({x,cy-2.5f,width,5},2.5f,ink::track);
    c.box({x,cy-2.5f,used,5},2.5f,mute?ink::faint:ink::active);
    c.box({x+width*100/limit-.7f,cy-6.f,1.4f,12},.7f,ink::muted,.52f);
    if(hot)c.dot(x+used,cy,12,ink::active,.15f);
    c.dot(x+used,cy+1,7.5f,ink::shadow,.12f);
    c.dot(x+used,cy,7,mute?ink::faint:ink::active);
    c.dot(x+used,cy,4.5f,ink::raised);
    if(peak>=0){
        auto len=std::min(1.f,std::sqrt(peak));
        c.box({x,cy+11,width,3},1.5f,ink::track);
        c.box({x,cy+11,width*len,3},1.5f,peak>.94f?ink::red:ink::active);
    }
}
wstring pickedName(const vector<Device>& list,const wstring& id){
    if(id.empty())return list.empty()?tr(L"未检测到设备"):tr(L"跟随系统默认");
    for(auto& d:list)if(d.id==id)return d.name;
    return tr(L"设备已断开");
}
}
void App::chooseApp(int index){
    auto& route=opt.sound;
    if(!processAudioSupported()){tell(tr(L"应用声音需要 Windows 版本 20348 或更高。"));return;}
    auto programs=soundPrograms();
    bool only=route.mode==AudioMode::Only;
    if(only){
        vector<SoundProgram> selected;
        for(int i=0;i<int(route.include.size());i++){
            if(i==index)continue;
            auto& chosen=route.include[i];
            for(auto& p:programs){
                if(chosen.pid && (chosen.pid!=p.source.pid || chosen.born!=p.source.born))continue;
                if(_wcsicmp(chosen.path.c_str(),p.source.path.c_str())==0)selected.push_back(p);
            }
        }
        std::erase_if(programs,[&](const SoundProgram& p){
            return std::any_of(selected.begin(),selected.end(),[&](auto& used){return overlaps(p,used);});
        });
    }
    if(programs.empty()){tell(tr(L"请先打开要录制的应用。"));return;}
    auto selected=only?(index<int(route.include.size())?route.include[index]:AppSource{}):route.omit;
    vector<Choice> list;
    for(auto& p:programs){
        auto text=(p.active?L"●   ":L"      ")+p.name+L"   ·   "+to_wstring(p.source.pid);
        list.push_back({text,selected.pid?p.source.pid==selected.pid:_wcsicmp(selected.path.c_str(),p.source.path.c_str())==0});
    }
    beginMenu({24,rowTop(index+2),406,42},std::move(list),[this,index,only,programs=std::move(programs)](int n){
        auto& r=opt.sound;
        auto item=programs.at(n).source;
        if(!only)r.omit=item;
        else if(index<int(r.include.size())){
            auto& old=r.include[index];item.gain=old.gain;item.muted=old.muted;old=item;
        }else if(r.include.size()<maxAppSources)r.include.push_back(item);
        opt.loopback=true;
        store();
    });
}
bool App::pressFader(Pt p){
    for(int i=0;i<int(maxAppSources)+2;i++){
        if(!volume(opt,i) || !Box{sliderX-9,rowTop(i)+4,sliderW+18,40}.contains(p))continue;
        mixDrag=i;pressed=-1;SetCapture(hwnd);dragFader(p);return true;
    }
    return false;
}
void App::dragFader(Pt p){
    if(auto* value=volume(opt,mixDrag)){
        *value=volumeAt((p.x-sliderX)/sliderW,maxGain(mixDrag));
        store();
    }
}
void App::sound(){
    header(tr(L"录制混音台"));
    auto& c=canvas;
    auto& r=opt.sound;
    iconButton({316,14,35,35},Mark::Refresh,tr(L"刷新音频设备"),[this]{
        openDevices(false);tell(tr(L"已刷新设备列表"));
    });
    auto channel=[&](int id,wstring name,bool off,Action toggle){
        float y=rowTop(id);
        int gain=*volume(opt,id);
        bool silent=off || (id>=2 && !opt.loopback);
        Box mute{30,y+6,36,36};
        bool hot=link(mute,name+L"  ·  "+(off?tr(L"已关闭"):tr(L"已开启")),std::move(toggle));
        c.box(mute.inset(2),10,hot?ink::hover:off?ink::inset:ink::hint);
        auto icon=id==1?(off?Mark::MicOff:Mark::Microphone):(off?Mark::SpeakerOff:Mark::Speaker);
        c.symbol(icon,38,y+14,20,off?ink::muted:ink::icon);
        if(id>=2){
            if(link({69,y+3,124,42},sourceName(r.include[id-2]),[this,id]{chooseApp(id-2);}))
                c.box({69,y+6,124,36},9,ink::hoverSoft);
            c.symbol(Mark::Drop,175,y+16,16,ink::muted);
            iconButton({392,y+8,32,32},Mark::Close,tr(L"移除"),[this,id]{
                opt.sound.include.erase(opt.sound.include.begin()+(id-2));
                store();
            },16,true);
        }else{
            link({69,y+4,124,40},name,[this,id]{bool& active=id?opt.mic:opt.loopback;active=!active;store();});
            c.toggle({386,y+13,36,22},!off,hot,slide(6+id,off?0.f:1.f));
            link({386,y+5,40,38},name,[this,id]{bool& active=id?opt.mic:opt.loopback;active=!active;store();});
        }
        c.text(name,{73,y,id>=2?100.f:117.f,48},13.5f,silent?ink::muted:ink::text,550);
        const wstring percent=to_wstring(gain)+L"%";
        auto pick=[this,id,y]{
            auto* level=volume(opt,id);
            if(!level)return;
            vector<int> stops{0,25,50,65,75,85,100,125,150};
            if(id==1)stops.push_back(200);
            vector<wstring> labels;
            for(int v:stops)labels.push_back(to_wstring(v)+L"%");
            menuValue({222,y,190,44},*level,stops,labels);
        };
        bool onRail=link({sliderX-9,y+4,sliderW+18,40},percent,pick);
        bool onText=link({338,y+4,46,40},tr(L"录制音量"),pick);
        auto amount=slide(8+id,float(gain));
        rail(c,sliderX,y+24,sliderW,mixDrag==id?float(gain):amount,maxGain(id),silent,onRail || mixDrag==id);
        c.text(percent,{338,y,43,48},12.5f,onText?ink::accent:ink::muted,550,Align::Right);
    };
    group(65,2);
    channel(0,tr(L"系统声音"),!opt.loopback,[this]{opt.loopback=!opt.loopback;store();});
    row(Mark::Layers,113,tr(L"录制范围"),soundModeLabel(r.mode),[this]{
        vector<Choice> choices;
        for(auto mode:{AudioMode::Device,AudioMode::Only,AudioMode::Exclude})
            choices.push_back({soundModeLabel(mode),mode==opt.sound.mode});
        beginMenu({110,113,306,46},std::move(choices),[this](int n){
            if(n && !processAudioSupported()){tell(tr(L"应用声音需要 Windows 版本 20348 或更高。"));return;}
            opt.sound.mode=AudioMode(n);opt.loopback=true;store();
        });
    });
    const bool only=r.mode==AudioMode::Only;
    const bool exclude=r.mode==AudioMode::Exclude;
    float listBottom=appY+48;
    if(only){
        int count=int(r.include.size());
        int lines=std::min(int(maxAppSources),count+1);
        group(appY,lines);
        for(int i=0;i<count;++i){
            auto& item=r.include[i];
            channel(i+2,fs::path(item.path).stem().wstring(),item.muted,[this,i]{
                auto& a=opt.sound.include.at(i);a.muted=!a.muted;store();
            });
        }
        if(count<int(maxAppSources))row(Mark::Plus,appY+48*count,tr(L"添加应用"),to_wstring(count)+L" / 4",[this,count]{chooseApp(count);});
        listBottom=appY+48*lines;
    }else{
        group(appY,1);
        if(exclude)row(Mark::SpeakerOff,appY,tr(L"排除选定应用"),r.omit.path.empty()?tr(L"选择应用"):sourceName(r.omit),[this]{chooseApp(0);});
        else row(Mark::Device,appY,tr(L"播放设备"),pickedName(outputs,opt.outputId),[this]{chooseDevice(0,{34,appY,381,44});});
    }
    if(listBottom+72<382){
        float y=(listBottom+382)*.5f;
        if(!only || r.include.empty()){
            c.box({155,y-54,144,39},16,ink::hint);
            c.symbol(exclude?Mark::SpeakerOff:Mark::Speaker,169,y-44,19,ink::icon);
            c.symbol(Mark::Plus,195,y-41,13,ink::muted);
            c.symbol(opt.mic?Mark::Microphone:Mark::MicOff,216,y-44,18,ink::icon);
            c.symbol(Mark::Next,243,y-42,15,ink::muted);
            c.symbol(Mark::Record,266,y-44,19,ink::icon);
            y+=13;
        }
        auto caption=only?tr(L"最多同时录制 4 个应用，含子进程。"):exclude?
            tr(L"排除一个应用及其子进程，其余应用照常录制。"):tr(L"录制该设备上播放的所有声音。");
        c.text(caption,{37,y-28,380,58},13,ink::muted,450,Align::Center,true);
    }
    group(microphoneY,2);
    channel(1,tr(L"麦克风"),!opt.mic,[this]{opt.mic=!opt.mic;store();});
    row(Mark::Device,430,tr(L"输入设备"),pickedName(inputs,opt.micId),[this]{chooseDevice(1,{34,430,381,44});});
    c.text(tr(L"音量只影响录制，混合为一条立体声音轨。录制时点电平表可调整。"),
        {28,484,398,67},12.5f,ink::muted,400,Align::Left,true);
}

namespace {
struct DeskChannel{
    wstring text;
    Fader* fader;
    std::atomic<bool>* mute;
    int limit;
    Mark on,off;
};
struct LiveSoundDesk {
    App& app;
    HWND window{};
    Canvas canvas;
    vector<DeskChannel> channels;
    float scale=1;
    int grab=-1,focus=-1;
    explicit LiveSoundDesk(App& owner):app(owner){
        auto& mix=app.control.faders;
        auto& o=app.opt;
        if(o.loopback){
            channels.push_back({tr(L"系统声音"),&mix.system,&app.control.systemMuted,150,Mark::Speaker,Mark::SpeakerOff});
            if(o.sound.mode==AudioMode::Only){
                for(size_t i=0;i<o.sound.include.size();i++){
                    channels.push_back({fs::path(o.sound.include[i].path).stem().wstring(),
                        &mix.apps[i],&mix.apps[i].mute,150,Mark::Speaker,Mark::SpeakerOff});
                }
            }
        }
        if(o.mic)channels.push_back({tr(L"麦克风"),&mix.mic,&app.control.micMuted,200,Mark::Microphone,Mark::MicOff});
        scale=app.scale;
    }
    int height()const{return 16+int(channels.size())*52;}
    void update(float x){
        if(grab<0)return;
        auto& ch=channels[grab];
        ch.fader->gain=volumeAt((x-173)/146,ch.limit);
        InvalidateRect(window,nullptr,FALSE);
    }
    void paint(){
        PAINTSTRUCT ps{};auto dc=BeginPaint(window,&ps);
        Finally done([&]{EndPaint(window,&ps);});
        RECT r{};GetClientRect(window,&r);
        if(!dc || !r.right || !r.bottom)return;
        scale=GetDpiForWindow(window)/96.f;
        canvas.dark=app.canvas.dark;
        canvas.begin(dc,r.right,r.bottom,scale*96);
        for(int i=0;i<int(channels.size());i++){
            auto& ch=channels[i];
            float y=8+i*52.f;
            bool lost=ch.fader->lost,mute=lost || *ch.mute;
            int gain=ch.fader->gain.load();
            canvas.box({8,y,372,48},12,ink::paper);
            if(focus==i)canvas.stroke({9,y+1,370,46},11,ink::active);
            canvas.symbol(mute?ch.off:ch.on,20,y+14,20,mute?ink::faint:ink::icon);
            canvas.text(ch.text,{50,y,111,48},13.5f,mute?ink::muted:ink::text,550);
            bool paused=app.control.pause || app.control.hiddenTarget;
            rail(canvas,173,y+21,146,float(gain),ch.limit,mute,grab==i,paused || mute?0.f:ch.fader->peak.load());
            canvas.text(lost?L"—":to_wstring(gain)+L"%",{328,y,43,48},12.5f,lost?ink::warn:ink::muted,550,Align::Right);
        }
        canvas.end();
    }
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp){
        float x=GET_X_LPARAM(lp)/scale,y=GET_Y_LPARAM(lp)/scale;
        switch(msg){
        case WM_PAINT:paint();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_TIMER:
            if(app.control.finish || app.page!=Page::Recording){DestroyWindow(window);return 0;}
            if(!IsIconic(window) && IsWindowVisible(window))InvalidateRect(window,nullptr,FALSE);
            return 0;
        case WM_DPICHANGED:{
            auto& r=*reinterpret_cast<const RECT*>(lp);
            SetWindowPos(window,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
            scale=HIWORD(wp)/96.f;return 0;
        }
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE){DestroyWindow(window);return 0;}
            if(wp==VK_TAB || wp==VK_DOWN || wp==VK_UP){
                int count=int(channels.size());
                int step=(wp==VK_UP || (wp==VK_TAB && GetKeyState(VK_SHIFT)<0))?-1:1;
                if(count)focus=(focus+step+count)%count;
            }else if(focus>=0){
                auto& ch=channels[focus];
                if(wp==VK_SPACE)*ch.mute=!*ch.mute;
                if(wp==VK_LEFT || wp==VK_RIGHT)
                    ch.fader->gain=std::clamp(ch.fader->gain.load()+(wp==VK_LEFT?-5:5),0,ch.limit);
            }
            InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_LBUTTONDOWN:{
            int index=int((y-8)/52);
            if(y<8 || index<0 || index>=int(channels.size()) || channels[index].fader->lost)return 0;
            focus=index;
            if(x<161)*channels[index].mute=!*channels[index].mute;
            else if(x<332){grab=index;SetCapture(window);update(x);}
            else channels[index].fader->gain=100;
            InvalidateRect(window,nullptr,FALSE);return 0;
        }
        case WM_MOUSEMOVE:if(grab>=0)update(x);break;
        case WM_LBUTTONUP:if(grab>=0){update(x);grab=-1;ReleaseCapture();}return 0;
        case WM_CAPTURECHANGED:grab=-1;return 0;
        case WM_DESTROY:KillTimer(window,1);app.soundPanel=nullptr;return 0;
        }
        return DefWindowProcW(window,msg,wp,lp);
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        auto self=reinterpret_cast<LiveSoundDesk*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(!self)return DefWindowProcW(h,msg,wp,lp);
        if(msg==WM_NCDESTROY){
            SetWindowLongPtrW(h,GWLP_USERDATA,0);delete self;return DefWindowProcW(h,msg,wp,lp);
        }
        try{return self->message(msg,wp,lp);}
        catch(...){PostMessageW(h,WM_CLOSE,0,0);return 0;}
    }
};
}
void App::openLiveSound(){
    if(soundPanel){
        ShowWindow(soundPanel,SW_SHOWNORMAL);SetForegroundWindow(soundPanel);return;
    }
    if(page!=Page::Recording || !control.ready || control.finish || shooting)return;
    auto view=std::make_unique<LiveSoundDesk>(*this);
    if(view->channels.empty())return;
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=LiveSoundDesk::proc;
    wc.lpszClassName=L"WinkNyaSessionMix";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return;
    constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_POPUP;
    constexpr DWORD ex=WS_EX_TOOLWINDOW|WS_EX_TOPMOST;
    RECT size{0,0,LONG(388*scale),LONG(view->height()*scale)};
    AdjustWindowRectExForDpi(&size,style,FALSE,ex,UINT(dpi));
    RECT screen{};GetWindowRect(hwnd,&screen);
    MONITORINFO info{sizeof info};GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info);
    RECT work=info.rcWork;
    auto x=std::max(work.left,std::min(screen.left,work.right-width(size)));
    auto y=screen.bottom+8+height(size)<work.bottom?screen.bottom+8:std::max(work.top,screen.top-height(size)-8);
    auto h=CreateWindowExW(ex,wc.lpszClassName,tr(L"录制混音台"),style,x,y,width(size),height(size),
        nullptr,nullptr,instance,nullptr);
    if(!h)return;
    if(!SetWindowDisplayAffinity(h,WDA_EXCLUDEFROMCAPTURE) && recordingTarget().mode!=Mode::Window){
        DestroyWindow(h);return;
    }
    soundPanel=view->window=h;
    SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(view.release()));
    BOOL dark=canvas.dark;
    DwmSetWindowAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof dark);
    SetTimer(h,1,allowMotion?40:110,nullptr);
    ShowWindow(h,SW_SHOWNORMAL);
}
} // namespace qf
