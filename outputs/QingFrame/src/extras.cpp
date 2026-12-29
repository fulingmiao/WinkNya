#include "ui.hpp"
#include "routes.hpp"

namespace qf {
namespace {
struct InputField {wstring label,value;int limit{};bool secret{};};
INT_PTR CALLBACK inputProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG){
        auto& field=*reinterpret_cast<InputField*>(lp);
        SetWindowLongPtrW(h,DWLP_USER,lp);
        SetWindowTextW(h,field.label.c_str());
        SetDlgItemTextW(h,IDOK,tr(L"确定"));SetDlgItemTextW(h,IDCANCEL,tr(L"取消"));
        SendDlgItemMessageW(h,211,EM_SETLIMITTEXT,field.limit,0);
        if(field.secret)SendDlgItemMessageW(h,211,EM_SETPASSWORDCHAR,0x25cf,0);
        SetDlgItemTextW(h,211,field.value.c_str());
        SendDlgItemMessageW(h,211,EM_SETSEL,0,-1);
        return TRUE;
    }
    if(msg==WM_COMMAND && (LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL)){
        auto& field=*reinterpret_cast<InputField*>(GetWindowLongPtrW(h,DWLP_USER));
        if(LOWORD(wp)==IDOK){
            if(field.secret)forget(field.value);
            field.value.resize(size_t(field.limit)+1);
            int n=GetDlgItemTextW(h,211,field.value.data(),field.limit+1);
            field.value.resize(n);
        }
        if(field.secret)SetDlgItemTextW(h,211,L"");
        EndDialog(h,LOWORD(wp));return TRUE;
    }
    return FALSE;
}
bool editText(App& app,const wstring& label,wstring& value,int limit,bool secret=false,bool multi=false){
    InputField input{label,value,limit,secret};
    app.blocked=true;
    Finally release([&]{app.blocked=false;if(secret)forget(input.value);});
    auto result=DialogBoxParamW(app.instance,MAKEINTRESOURCEW(multi?212:210),app.hwnd,inputProc,LPARAM(&input));
    if(result!=IDOK)return false;
    if(secret){forget(value);value=input.value;}
    else value=multi?input.value:plainLine(input.value,limit);
    return true;
}
bool copyTitle(HWND owner,const wstring& value){
    if(value.empty() || !OpenClipboard(owner))return false;
    Finally close([]{CloseClipboard();});
    size_t bytes=(value.size()+1)*sizeof(wchar_t);
    HGLOBAL saved=GlobalAlloc(GMEM_MOVEABLE,bytes);if(!saved)return false;
    void* destination=GlobalLock(saved);
    if(!destination){GlobalFree(saved);return false;}
    memcpy(destination,value.c_str(),bytes);GlobalUnlock(saved);
    if(EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,saved))return true;
    GlobalFree(saved);return false;
}
vector<wstring> locations(){return {tr(L"左上"),tr(L"右上"),tr(L"左下"),tr(L"右下")};}
vector<wstring> players(){
    return {tr(L"自动识别音乐软件"),tr(L"酷狗音乐"),tr(L"网易云音乐"),tr(L"QQ 音乐"),tr(L"系统当前媒体"),
        tr(L"手动填写"),L"Now Playing Service"};
}
}
void App::addonTimers(Page next){
    KillTimer(hwnd,9);
    KillTimer(hwnd,10);demoKeys=0;demoRelease=0;
    if(next!=Page::Recording)mirror.hide();
    if(next!=Page::Song){previewReader.reset();demoSong={};}
    if(next!=Page::Pet){petPose=~0u;petDemo.reset();}
    if(next==Page::Song && opt.extras.music){
        if(opt.extras.player!=ManualMusic && !previewReader)
            previewReader=std::make_unique<SongWatcher>(opt.extras.player);
        if(previewReader)SetTimer(hwnd,9,380,nullptr);
    }else if(next==Page::Pet && allowMotion)SetTimer(hwnd,9,420,nullptr);
    else if(next==Page::TitleAI && titles.reply)SetTimer(hwnd,9,85,nullptr);
    else if(next==Page::Recording && opt.extras.enabled() && opt.extras.monitor && !shooting && !inBoard())
        SetTimer(hwnd,9,24,nullptr);
}
void App::tickExtras(){
    if(page==Page::Recording){
        if(control.finish || control.pause || control.hiddenTarget || !control.ready || control.saving)mirror.hide();
        else mirror.update(recordingTarget(),control.widgets);
        if(control.finish)KillTimer(hwnd,9);
        return;
    }
    if(page==Page::TitleAI && titles.reply){
        if(!titles.reply->ready){if(allowMotion && !IsIconic(hwnd))redraw();return;}
        auto done=std::move(titles.reply);KillTimer(hwnd,9);
        if(opt.ai.enabled && !titles.request.get_stop_token().stop_requested()){
            if(!done->error.empty())tell(done->error);
            else titles.title=done->text;
        }
        redraw();return;
    }
    if(IsIconic(hwnd) || !IsWindowVisible(hwnd))return;
    if(page==Page::Song && previewReader){
        auto now=previewReader->current();
        if(now!=demoSong){demoSong=std::move(now);redraw();}
    }else if(page==Page::Pet && allowMotion && GetForegroundWindow()==hwnd && pop.items.empty())redraw();
}
void App::testPad(unsigned mask){
    demoKeys|=mask;
    int hold=std::max(170,opt.extras.hold);
    demoRelease=clockNow()+hold*ms;
    SetTimer(hwnd,10,UINT(hold),nullptr);redraw();
}
void App::extraPage(){
    header(tr(L"更多功能"));
    auto& d=opt.extras;
    auto tile=[&](float x,float y,Mark icon,const wstring& title,Page next,bool& on){
        Box box{x,y,199,102};
        bool hot=link(box,title,[this,next]{enter(next);});
        float distance=roll(hot?(pressed==int(hits.size())-1?1.f:-2.f):0.f);
        const auto action=title+L"  ·  "+(on?tr(L"已开启"):tr(L"已关闭"));
        bool switchHot=link({x+134,y+10,55,39},action,[this,next,flag=&on]{
            *flag=!*flag;
            if(next==Page::TitleAI && !*flag)titles.cancel();
            store();
        });
        box=box.offset(0,distance);y=box.y;
        canvas.card(box,16,hot?ink::hoverSoft:ink::paper);
        if(hot || on)canvas.stroke(box.inset(.5f),15.5f,hot?ink::active:ink::selection);
        canvas.box({x+14,y+13,35,35},11,ink::hint);
        canvas.symbol(icon,x+21,y+20,21,ink::icon);
        auto position=slide(unsigned(next)-unsigned(Page::Song),on?1.f:0.f);
        canvas.toggle({x+144,y+19,39,22},on,switchHot,position);
        float font=canvas.measure(title,15.5f,600)>149?13.5f:15.5f;
        canvas.text(title,{x+15,y+53,149,40},font,ink::title,600);
        canvas.symbol(Mark::Next,x+166-distance,y+65,16,ink::muted);
    };
    tile(22,65,Mark::Audio,tr(L"正在播放"),Page::Song,d.music);
    tile(233,65,Mark::Logo,tr(L"键盘小猫"),Page::Pet,d.cat);
    tile(22,179,Mark::Keyboard,tr(L"按键显示"),Page::Pad,d.keys);
    tile(233,179,Mark::Spark,tr(L"AI 标题"),Page::TitleAI,opt.ai.enabled);
    group(296,3);
    row(Mark::Volume,296,tr(L"录制混音台"),opt.loopback?soundModeLabel(opt.sound.mode):tr(L"已关闭"),[this]{
        openDevices(false);
    });
    row(Mark::Eye,344,tr(L"录制时也在桌面显示"),L"",[this]{opt.extras.monitor=!opt.extras.monitor;store();},&d.monitor);
    vector<wstring> sizes{tr(L"小"),tr(L"中"),tr(L"大")};
    row(Mark::Expand,392,tr(L"挂件大小"),sizes[d.size],[this,sizes]{menuValue({219,392,193,44},opt.extras.size,{0,1,2},sizes);});
    canvas.text(tr(L"挂件仅用于普通录屏。关闭桌面显示后，视频中仍会显示已开启的挂件。"),
        {29,450,396,83},13,ink::muted,450,Align::Left,true);
}
void App::changePlayer(int source){
    opt.extras.player=source;
    previewReader.reset();demoSong={};
    addonTimers(page);store();
}
void App::songPage(){
    header(tr(L"正在播放"));
    auto& d=opt.extras;
    auto song=d.player==ManualMusic?NowPlaying{d.manual,{}}:demoSong;
    if(!d.artist)song.artist.clear();
    canvas.gradient({22,65,410,110},17,{0xdeedff,0x233b62},{0xc2dcff,0x132848});
    if(song && d.music){
        auto tile=previewSong.tile(song,0,1,0);
        if(tile.pixels)canvas.alphaImage(*tile.pixels,{71,87,312,66});
    }else{
        canvas.symbol(Mark::Audio,209,80,36,ink::icon);
        auto status=!d.music?tr(L"已关闭"):d.player==ServiceMusic?
            tr(L"等待本机 Now Playing Service 播放歌曲（端口 9863）"):tr(L"等待可用的歌名");
        canvas.text(status,{34,119,386,49},13.5f,ink::text,550,Align::Center,true);
    }
    group(189,3);
    row(189,tr(L"显示歌名"),L"",[this]{opt.extras.music=!opt.extras.music;changePlayer(opt.extras.player);},&d.music);
    row(237,tr(L"播放器"),players()[d.player],[this]{
        vector<Choice> list;
        for(auto& name:players())list.push_back({name,int(list.size())==opt.extras.player});
        beginMenu({137,237,271,44},std::move(list),[this](int source){changePlayer(source);});
    });
    if(d.player==ManualMusic){
        row(285,tr(L"歌曲名称"),d.manual.empty()?tr(L"手动填写"):d.manual,[this]{
            if(editText(*this,tr(L"歌曲名称"),opt.extras.manual,96))store();
        });
    }else row(285,tr(L"显示歌手"),L"",[this]{opt.extras.artist=!opt.extras.artist;store();},&d.artist);
    group(347,2);
    row(347,tr(L"位置"),locations()[d.songCorner],[this]{menuValue({184,347,224,44},opt.extras.songCorner,{0,1,2,3},locations());});
    row(395,tr(L"录后单独叠加歌名"),L"",[this]{
        opt.extras.onCanvas=!opt.extras.onCanvas;
        store();
    },&d.onCanvas);
    canvas.text(d.onCanvas?tr(L"歌名与时间保存在本地项目中，可在编辑器隐藏。原片不显示歌名。"):
        tr(L"歌名会写入原片。播放器需提供曲目信息，无歌名时自动隐藏。"),
        {29,452,396,87},13,ink::muted,450,Align::Left,true);
}

void App::petPage(){
    header(tr(L"键盘小猫"));
    auto& d=opt.extras;
    bool external=d.petWindow!=nullptr;
    canvas.gradient({22,65,410,158},17,{0xeaf4ff,0x233e62},{0xc8dfff,0x162c47});
    // Alternate paws until the user clicks the keyboard or tests a binding
    // in this window. Preview never polls system-wide keyboard state.
    constexpr unsigned poses[]={0,1,0,32,3,0,128,0};
    unsigned mask=demoKeys;
    if(!demoRelease || paintTime>demoRelease+1400*ms)
        mask=poses[allowMotion && paintTime?size_t(paintTime/(420*ms))%std::size(poses):1];
    auto dip=[&](unsigned id,unsigned group){
        return unsigned(std::lround(8*slide(id,(mask&group)?1.f:0.f)));
    };
    unsigned left=dip(15,15),right=dip(16,240);
    unsigned next=mask|(left<<8)|(right<<12);
    if(!petDemo || petPose!=next){
        petDemo=samplePainter.pad(d,mask,true,false,left*.125f,right*.125f);
        petPose=next;
    }
    canvas.alphaImage(*petDemo,{71,69,312,149});
    for(int i=0;i<padKeys;++i)
        link({78+37.5f*i,172,37.5f,41},padLabel(d,i),[this,i]{testPad(1u<<i);});
    if(external)canvas.text(tr(L"内置预览"),{36,73,119,30},12,ink::muted,500);
    group(236,4);
    row(236,tr(L"显示键盘小猫"),L"",[this]{opt.extras.cat=!opt.extras.cat;store();},&d.cat);
    row(284,tr(L"小猫来源"),external?L"BongoCat  ·  "+to_wstring(d.petPid):tr(L"内置小猫"),[this]{
        auto sources=petChoices();
        vector<Choice> list{{tr(L"内置小猫"),!opt.extras.petWindow}};
        for(auto& item:sources)list.push_back({item.label,item.window==opt.extras.petWindow});
        if(sources.empty())list.push_back({tr(L"未找到 BongoCat 窗口"),false});
        beginMenu({46,284,366,44},std::move(list),[this,sources](int index){
            auto& x=opt.extras;
            if(index && sources.empty()){tell(tr(L"请先打开 BongoCat 的窗口模式。"));return;}
            x.petWindow=index?sources.at(index-1).window:nullptr;
            x.petPid=index?sources.at(index-1).pid:0;
            store();
        });
    });
    row(332,tr(L"位置"),locations()[d.padCorner],[this]{menuValue({173,332,240,44},opt.extras.padCorner,{0,1,2,3},locations());});
    if(external)row(380,tr(L"去除绿色背景"),L"",[this]{opt.extras.greenScreen=!opt.extras.greenScreen;store();},&d.greenScreen);
    else row(380,tr(L"自定义键位"),d.keys?tr(L"已开启"):tr(L"已关闭"),[this]{enter(Page::Pad);});
    canvas.text(external?tr(L"仅本次使用选中的窗口。请保持窗口可见，避免在录制区域重复出现。"):
        tr(L"左右各四个键控制两只爪子。可选择已运行的 BongoCat 窗口。"),
        {29,438,396,91},13,ink::muted,450,Align::Left,true);
}
void App::rebind(int vk){
    if(requestKey<0 || requestKey>=padKeys || vk<0 || vk>254)return;
    auto& d=opt.extras;
    int index=requestKey;requestKey=-1;
    // Swap occupied bindings so a key never fires two paw pads.
    if(vk)for(int i=0;i<padKeys;i++)if(index!=i && d.bindings[i]==vk){
        d.bindings[i]=d.bindings[index];
        std::swap(d.labels[i],d.labels[index]);
        break;
    }
    d.bindings[index]=vk;
    d.labels[index].clear();petDemo.reset();
    store();
}
void App::editPad(int index){
    vector<Choice> items{{tr(L"按下新键")},{tr(L"显示名称")}};
    for(auto key:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2})
        items.push_back({tr(L"鼠标")+wstring(L" · ")+padName(key),opt.extras.bindings[index]==key});
    items.push_back({tr(L"清空")});
    beginMenu({76,132,302,42},std::move(items),[this,index](int n){
        if(n==1){
            auto& label=opt.extras.labels[index];
            if(editText(*this,tr(L"显示名称"),label,10))store();
            return;
        }
        requestKey=index;
        if(!n){resetHits();redraw();return;}
        constexpr int mouse[]{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2,0};
        rebind(mouse[n-2]);
    });
}
void App::padPage(){
    auto& d=opt.extras;
    auto& c=canvas;
    header(tr(L"按键显示"));
    group(65,1);
    row(Mark::Keyboard,65,tr(L"显示按键名称"),L"",[this]{opt.extras.keys=!opt.extras.keys;store();},&d.keys);
    c.card({22,127,410,139},15);
    for(int i=0;i<padKeys;i++){
        Box b{35+float(i%4)*97,138+float(i/4)*57,92,50};
        auto caption=padLabel(d,i);
        bool active=requestKey==i;
        bool lit=active || (demoKeys&(1u<<i))!=0;
        bool hot=link(b,caption+L"  ·  "+tr(L"自定义键位"),[this,i]{requestKey=-1;editPad(i);});
        float press=roll(lit || (hot && pressed==int(hits.size())-1)?2.f:hot?-1.f:0.f);
        c.box(b.offset(0,2),10,ink::border);
        b=b.offset(0,press);
        c.box(b,10,lit?ink::primary:hot?ink::hover:ink::inset);
        bool named=!d.labels[i].empty() && d.bindings[i]!=0;
        c.text(active?L"…":caption,{b.x+2,b.y,b.w-4,named?31.f:b.h},14,lit?ink::onPrimary:ink::text,600,Align::Center);
        if(named)c.text(padName(d.bindings[i]),{b.x,b.y+27,b.w,21},11.5f,lit?ink::onPrimary:ink::muted,500,Align::Center);
    }
    if(requestKey>=0){
        c.text(wstring(tr(L"按下新键"))+L"  ·  Esc  "+tr(L"取消"),{28,271,398,44},14,ink::accent,600,Align::Center);
        button({88,337,278,44},tr(L"取消"),[this]{requestKey=-1;redraw();});return;
    }
    group(280,3);
    row(280,tr(L"键位预设"),d.bindings==gamePad?L"WASD":d.bindings==arrowPad?L"← ↑ ↓ →":d.bindings==workPad?tr(L"办公"):tr(L"自定义"),
        [this]{
            auto& map=opt.extras.bindings;
            beginMenu({165,280,247,44},{{L"WASD",map==gamePad},{L"← ↑ ↓ →",map==arrowPad},{tr(L"办公"),map==workPad}},[this](int i){
                opt.extras.bindings=i==0?gamePad:i==1?arrowPad:workPad;
                opt.extras.labels={};petDemo.reset();store();
            });
        });
    row(328,tr(L"点亮时长"),to_wstring(d.hold)+L" ms",[this]{
        menuValue({167,328,245,44},opt.extras.hold,{70,140,250,400},{L"70 ms",L"140 ms",L"250 ms",L"400 ms"});
    });
    row(376,tr(L"位置"),locations()[d.padCorner],[this]{menuValue({165,376,247,44},opt.extras.padCorner,{0,1,2,3},locations());});
    c.text(tr(L"点键帽换键或改名。按键会显示在原片中，输入密码时请暂停录制。"),{29,435,396,95},13,ink::muted,450,Align::Left,true);
}

void App::titlePage(){
    header(tr(L"AI 标题"));
    auto& ai=opt.ai;
    auto& c=canvas;
    bool busy=bool(titles.reply);
    group(65,5);
    row(Mark::Spark,65,tr(L"启用 AI 标题"),L"",[this]{
        opt.ai.enabled=!opt.ai.enabled;
        if(!opt.ai.enabled)titles.cancel();
        store();
    },&ai.enabled);
    auto writable=[this,busy]{
        if(busy){tell(tr(L"正在生成"));return false;}
        if(!opt.ai.enabled){tell(tr(L"请开启 AI 并填写地址、模型和文字。"));return false;}
        return true;
    };
    row(113,tr(L"接口地址"),ai.endpoint.empty()?L"https://…/v1":ai.endpoint,[this,writable]{
        if(!writable())return;
        auto endpoint=opt.ai.endpoint;
        if(editText(*this,tr(L"接口地址"),endpoint,1024) && endpoint!=opt.ai.endpoint){
            if(!endpoint.empty() && !validEndpoint(endpoint)){tell(tr(L"请使用 HTTPS 地址，本机可用 HTTP。"));return;}
            opt.ai.endpoint=endpoint;forget(titles.token);titles.title.clear();store();
        }
    });
    row(161,tr(L"模型"),ai.model.empty()?tr(L"手动填写"):ai.model,[this,writable]{
        if(writable() && editText(*this,tr(L"模型"),opt.ai.model,160)){titles.title.clear();store();}
    });
    row(209,tr(L"API 密钥"),titles.token.empty()?tr(L"可选，仅本次"):L"••••••••",[this,writable]{
        if(writable())editText(*this,tr(L"API 密钥"),titles.token,1024,true);
    });
    row(257,tr(L"手动输入文字"),titles.notes.empty()?tr(L"手动填写"):plainLine(titles.notes,128),[this,writable]{
        if(writable() && editText(*this,tr(L"手动输入文字"),titles.notes,2000,false,true))titles.title.clear();
    });
    if(!titles.title.empty()){
        c.card({22,319,410,87},14);
        c.text(titles.title,{36,326,380,73},14,ink::text,550,Align::Left,true);
    }else{
        c.text(tr(L"兼容 OpenAI。仅点击生成时发送手填文字，不上传录屏、歌名或按键。"),
            {29,314,398,94},13,ink::muted,450,Align::Left,true);
    }
    if(busy && allowMotion){
        float t=paintTime%(1200*ms)/float(1200*ms);
        for(int i=0;i<3;i++)c.dot(212+15.f*i,412-3*std::sin(6.283f*t-1.6f*i),3.2f,ink::active);
    }
    button({22,427,410,47},busy?tr(L"正在生成"):tr(L"生成标题"),[this]{
        if(!opt.ai.enabled || !validEndpoint(opt.ai.endpoint) || opt.ai.model.empty() || plainLine(titles.notes,2000).empty()){
            tell(tr(L"请开启 AI 并填写地址、模型和文字。"));return;
        }
        titles.start(opt.ai);addonTimers(page);redraw();
    },true,Mark::Spark,busy || !ai.enabled);
    button({22,486,131,44},tr(L"复制"),[this]{
        tell(copyTitle(hwnd,titles.title)?tr(L"已复制"):tr(L"复制失败"));
    },false,Mark::Copy,titles.title.empty());
    button({165,486,267,44},tr(L"用作录制主题"),[this]{
        auto subject=safeSubject(titles.title);
        if(subject.empty()){tell(tr(L"未收到有效标题。"));return;}
        opt.topic=subject;opt.storage=0;store();tell(tr(L"已保存录制主题"));
    },false,Mark::Save,titles.title.empty());
}
void App::songStamp(Box area,const FocusFrame& look){
    if(!look.song || area.w<1 || area.h<1)return;
    Dims size=look.backdrop.output(clip.size);
    if(size.w<=0 || size.h<=0)return;
    float ratio=std::min(area.w/size.w,area.h/size.h);
    area={area.cx()-size.w*ratio*.5f,area.cy()-size.h*ratio*.5f,size.w*ratio,size.h*ratio};
    auto tile=previewSong.tile(look.song,look.songCorner,look.songSize,look.songOffset);
    if(tile.pixels){
        auto b=widgetBox({int(std::lround(area.w)),int(std::lround(area.h))},tile);
        canvas.alphaImage(*tile.pixels,b.offset(area.x,area.y));
    }
}
} // namespace qf
