// Tests run without camera, microphone, desktop captures or external services.
#include "compat.hpp"
#include "compat_board.hpp"
#include "storage_paths.hpp"
#include <cstdio>

using namespace classic;
static void require(bool ok,const wchar_t* label){if(!ok)fail(label);}
static Frame pattern(int x){
    Frame f(384,216,0xff193a57);
    for(int y=48;y<168;++y)for(int i=x;i<x+64;++i)
        f.pixels[y*f.w+i]=i<x+8?0xff9431ed:0xfff8cf46;
    return f;
}
static double centre(const Frame& f){
    int n=0;double sum=0;
    for(int y=60;y<155;y++)for(int x=0;x<f.w;x++){
        auto p=f.pixels[y*f.w+x];
        if(((p>>16)&255)>100){++n;sum+=x;}
    }
    require(n>0,L"lost moving target");return sum/n;
}
static void flowTests(){
    Flow m;Frame out;
    auto a=pattern(68),b=pattern(84);
    m.match(a,a);m.render(a,a,.5,out);require(out.pixels==a.pixels,L"static drift");
    Frame flash(a.w,a.h,0xfff7faff);
    m.match(a,flash);m.render(a,flash,.6,out);require(out.pixels==a.pixels,L"scene cut blended");
    m.match(a,b);m.render(a,b,.5,out);
    auto c=centre(out);
    int color=0;
    for(auto p:out.pixels)if((p&255)>180 && (p>>8&255)<95)++color;
    printf("Midpoint %.2f (107.50 expected), purple pixels %d of 960\n",c,color);
    require(std::abs(c-107.5)<.2 && color>900,L"motion position or colour");
}
static void wave(const wstring& path,Tick offset=0){
    Audio music(path,offset);
    int16_t pcm[9600]{};music.pull(pcm,4800);
    double sum=0;
    for(auto x:pcm)sum+=double(x)*x;
    auto rms=sqrt(sum/std::size(pcm));
    printf("Decoded PCM at %.2fs, RMS %.1f\n",double(offset)/second,rms);
    require(rms>150,L"lost sound");
}
static void regionTest(const wstring& dir){
    // Never read from the user's desktop. The same capture + scale routine
    // receives a guarded memory DC with three distinct colour bands instead.
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),960,-600,1,32,BI_RGB};
    void* raw{};
    auto bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&raw,nullptr,0);
    require(raw && bmp,L"memory test surface");
    auto old=SelectObject(dc,bmp);
    auto pixels=static_cast<uint32_t*>(raw);
    std::fill_n(pixels,960*600,0xffdf1a1a);
    for(int y=60;y<540;++y)for(int x=80;x<880;++x)
        pixels[960*y+x]=x<480?0xff2156d8:0xfff5d633;
    Capture options;
    options.rect={80,60,880,540};options.height=240;
    options.cursor=false;options.fixture=dc;
    auto path=dir+L"\\region.mp4";
    Task job;
    job.launch([&](Task& t){record(options,path,t);});
    for(int i=0;i<300 && !job.started && !job.done;++i)Sleep(10);
    Sleep(300);job.cancel=true;job.join();
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    if(!job.failure.empty())throw job.failure;
    Video clip(path);
    require(clip.next() && clip.image.w==400 && clip.image.h==240,L"desktop crop resolution");
    for(int y:{3,120,236}){
        auto left=clip.image.pixels[400*y+4],right=clip.image.pixels[400*y+395];
        require((left&255)>165 && ((left>>16)&255)<100 && (right&255)<100 &&
                ((right>>8)&255)>145,L"crop leaked adjacent pixels");
    }
    printf("PASS GDI region, downscale, H.264 decode and boundaries\n");
}
static int count(const wstring& path,Tick ms,int n,int codec,bool audible){
    Video src(path);
    int total=0;
    Tick last=-1;
    while(src.next()){
        require(src.pts>last,L"nonmonotonic pts");
        last=src.pts;++total;
    }
    printf("%d frames, %.3fs, codec %d, sound %d\n",total,src.info.duration/double(second),src.info.codec,src.info.audio);
    require(total>0 && (n<0 || n==total),L"frame count");
    if(ms>0)require(std::abs(src.info.duration-ms*10000)<20000,L"duration mismatch");
    require(src.info.codec==codec && bool(src.info.audio)==audible,L"streams");
    return total;
}
static void boardRecording(const wstring& dir,Board& board){
    const auto path=dir+L"\\presentation-720p.mp4";
    Capture settings;settings.board=&board.canvas;
    Task cap;
    cap.launch([&](Task& t){record(settings,path,t);});
    auto waitFrames=[&](int count){
        for(int i=0;i<600 && cap.frames<count && !cap.done;++i)Sleep(10);
        if(cap.done && !cap.failure.empty())throw cap.failure;
        require(cap.frames>=count,L"720p H.264 capture stalled");
    };
    waitFrames(7);
    board.select(1);
    waitFrames(16);
    board.start(400,530);board.move(800,530);board.writing=false;board.render();
    waitFrames(23);
    cap.cancel=true;cap.join();
    if(!cap.failure.empty())throw cap.failure;
    count(path,cap.elapsed/10000,cap.frames,frmedia::H264,false);
    Video clip(path);
    require(clip.next() && clip.image.w==1280 && clip.image.h==720,L"720p dimensions");
    auto first=clip.image.pixels[230*1280+210];
    clip.seek(clip.info.duration-20000);
    auto last=clip.image.pixels[230*1280+210];
    auto pen=clip.image.pixels[530*1280+640];
    require((first&255)>160 && ((last>>16)&255)>160 && (last&255)<120 &&
            (pen&255)>155 && ((pen>>16)&255)<120,L"slide or ink lost in recording");
    printf("PASS 1280x720 board capture, page change and live ink\n");
}
static void runTests(const wstring& dir,const wchar_t* h264){
    {
        namespace paths=winknya::filing;
        const wstring mode=L"白板录制",title=L"Test title";
        auto file=paths::recording(dir,0,mode,L"",title);
        require(paths::parse(file) && paths::parse(file)->subject==title,L"subject folder");
        auto topic=paths::recording(dir,0,mode,L"CON",title);
        require(paths::parse(topic)->subject==L"_CON",L"safe topic");
        auto shot=paths::recording(dir,1,L"白板截图",title,title,L".png");
        require(shot.native().find(title)==wstring::npos && shot.extension()==L".png",L"private PNG");
        auto hidden=paths::derived(dir,1,file,L"_60帧",L".mp4");
        require(hidden.native().find(title)==wstring::npos && paths::parse(hidden) &&
                paths::parse(hidden)->mode==mode,L"derived file contains private name");
        auto flat=paths::derived(dir,2,file,L"_剪辑",L".mp4");
        require(flat.parent_path()==dir && flat.native().find(title)==wstring::npos,L"flat output");
        auto foreign=paths::derived(dir,0,L"external.mp4",L"_剪辑",L".mp4");
        require(foreign.parent_path()==dir && foreign.native().find(L"external")==wstring::npos,L"external title leaked");
        printf("PASS category, title, hidden recording/PNG/export, flat and external paths\n");
    }
    flowTests();
    regionTest(dir);
    for(auto [width,height]:{std::pair{1280,32},std::pair{720,1280},std::pair{3840,2160}}){
        auto path=dir+L"\\size-"+std::to_wstring(width)+L".mp4";
        Output dst(path,width,height,30,false,true,frmedia::H264);
        Frame frame(width,height,0xff2760df);
        dst.video(frame,0,second/30);
        dst.video(frame,second/30,second/30);
        dst.finish();
        Video probe(path);
        require(probe.next() && probe.image.w==width && probe.image.h==height,L"H.264 dimensions");
        require((probe.image.pixels.front()&255)>170 && probe.next(),L"H.264 output missing");
        printf("PASS H.264 %d x %d\n",width,height);
    }
    {
        gp::GdiplusStartupInput opts;
        ULONG_PTR token{};
        require(gp::GdiplusStartup(&token,&opts,nullptr)==gp::Ok,L"GDI+ unavailable");
        Board page;
        page.render();page.start(200,360);page.move(1000,360);page.writing=false;page.render();
        auto ink=page.canvas.read();
        require((ink->pixels[360*1280+640]&255)>200 && (ink->pixels[360*1280+640]>>16&255)<100,L"pen");
        auto art=dir+L"\\page.png";
        page.save(art);page.append(art);
        auto background=page.canvas.read();
        page.ink=2;page.start(640,330);page.move(640,390);page.writing=false;page.render();
        auto marked=page.canvas.read();
        require(marked->pixels[360*1280+640]!=background->pixels[360*1280+640],L"mark over image");
        page.erase=true;page.start(640,345);page.move(640,375);page.writing=false;page.render();
        require(page.canvas.read()->pixels[360*1280+640]==background->pixels[360*1280+640],L"erase destroyed picture");
        page.history(-1);require(page.canvas.read()->pixels==marked->pixels,L"undo");
        page.history(1);page.clear();require(page.canvas.read()->pixels==background->pixels,L"clear");
        page.select(0);require(page.canvas.read()->pixels==ink->pixels,L"page lost");
        Board office;
        office.append(besideExe(L"pages.pptx"));
        require(office.pages.size()==2 && office.page==0,L"slides order");
        auto slide=office.canvas.read();
        require((slide->pixels[230*1280+210]&0xffffff)==0x195bd9,L"slide 1");
        office.select(1);
        require(office.subject()==L"pages",L"document subject on second page");
        require((office.canvas.read()->pixels[230*1280+210]&0xffffff)==0xe4523a,L"slide 2");
        office.select(0);
        require(office.canvas.read()->pixels==slide->pixels,L"slide render repeat");
        boardRecording(dir,office);
        office.append(besideExe(L"pages.docx"));
        require(office.pages.size()==4 && office.page==2,L"Word pages");
        for(int i:{2,3}){
            office.select(i);
            auto doc=office.canvas.read();
            require(std::count_if(doc->pixels.begin(),doc->pixels.end(),[](auto c){
                return (c&0xffffff)!=0xffffff;
            })>40,L"blank Word document");
        }
        printf("PASS two PPTX slides and two DOCX pages without opening Office\n");
        gp::GdiplusShutdown(token);
        printf("PASS pen, photo, eraser, undo, redo, clear, PNG and pages\n");
    }
    auto original=dir+L"\\test-é-白板.mp4",edited=dir+L"\\cut.mp4";
    {
        Output dst(original,384,216,30,true,true,frmedia::HEVC);
        for(int i=0;i<60;++i){
            Tick start=i*second/30;
            dst.video(pattern(24+4*i),start,(i+1)*second/30-start);
            int16_t tone[3200]{};
            for(int k=0;k<1600;k++)
                tone[k*2]=tone[k*2+1]=int16_t(7500*sin((i*1600+k)*6.283185307*503/48000));
            dst.audio(tone,1600,start);
        }
        dst.finish();
    }
    count(original,2000,60,frmedia::HEVC,true);wave(original);wave(original,second*14/10);
    auto tail=dir+L"\\partial-frame.mp4";
    {
        Output dst(tail,384,216,30,false,true,frmedia::HEVC);
        dst.video(pattern(30),0,second/30);
        dst.video(pattern(34),second/30,70000);
        dst.finish();
    }
    count(tail,40,2,frmedia::HEVC,false);
    Task job;
    Edit e{original,second/2,second*3/2,60};
    exportClip(e,edited,job);
    require(job.progress==100 && job.generated>=27,L"interpolation did not run");
    count(edited,1000,60,frmedia::H264,true);wave(edited);
    Video c(edited);
    require(c.next() && std::abs(centre(c.image)-115.5)<1.5,L"trim location");
    require(c.next() && std::abs(centre(c.image)-117.5)<1.5,L"intermediate frame");
    for(int fps:{120,144,240}){
        auto path=dir+L"\\rate-"+std::to_wstring(fps)+L".mp4";
        Task high;
        Edit spec{original,0,second/2,fps,true};
        exportClip(spec,path,high);
        require(high.generated>fps/4 && high.frames==fps/2,L"high FPS motion missing");
        count(path,500,fps/2,frmedia::H264,false);
    }
    Task muted;
    e.mute=true;e.codec=frmedia::AV1;e.zoom=1.25f;e.fps=0;
    auto silent=dir+L"\\silent.mp4";
    exportClip(e,silent,muted);
    count(silent,1000,30,frmedia::AV1,false);
    bool conflict=false;
    try{Task reject;exportClip(e,original,reject);}catch(...){conflict=true;}
    require(conflict,L"overwrite allowed");
    count(original,2000,60,frmedia::HEVC,true);
    Task canceled;canceled.cancel=true;
    auto skip=dir+L"\\cancel.mp4";
    exportClip(e,skip,canceled);
    require(GetFileAttributesW(skip.c_str())==INVALID_FILE_ATTRIBUTES,L"cancelled output published");
    if(h264){
        Video external(h264);require(external.info.codec==frmedia::H264 && external.next(),L"H264 unavailable");
        require(external.info.audio!=0,L"audio reference missing");
        auto file=dir+L"\\h264-edit.mp4";
        Edit reference{h264,second/4,second*3/4,30};
        Task fromH264;exportClip(reference,file,fromH264);
        count(file,500,15,frmedia::H264,true);wave(file);
    }
    Canvas canvas;
    canvas.publish(std::make_shared<Frame>(pattern(22)));
    auto path=dir+L"\\canvas.mp4";
    Capture options;options.board=&canvas;
    Task cap;
    cap.launch([&](Task& t){record(options,path,t);});
    for(int n=0;n<200 && !cap.started && !cap.done;n++)Sleep(10);
    require(cap.started,L"board never started");
    Tick start=now();
    for(int i=0;i<15;++i){Sleep(32);canvas.publish(std::make_shared<Frame>(pattern(28+4*i)));}
    Tick active=now()-start;
    cap.paused=true;Sleep(80);
    Tick pause=cap.elapsed;
    Sleep(240);require(cap.elapsed==pause,L"recording continued while paused");
    start=now();cap.paused=false;Sleep(425);
    active+=now()-start;
    cap.cancel=true;cap.join();
    if(!cap.failure.empty())throw cap.failure;
    require(std::abs(cap.elapsed-active)<second/10,L"pause duration");
    require(count(path,cap.elapsed/10000,-1,frmedia::H264,false)>=12,L"capture fps");
    Video board(path);board.seek(board.info.duration*8/10);
    require(centre(board.image)>108,L"canvas updates missing");
    printf("PASS compatibility engine, capture clock, media, CPU motion, colour, audio, edits and original preservation\n");
}
int wmain(int argc,wchar_t** argv){
    lang::use(3);
    if(FAILED(OleInitialize(nullptr)))return 2;
    struct End{~End(){OleUninitialize();}} end;
    auto base=besideExe((L"check-"+std::to_wstring(now())).c_str());
    try{
        require(CreateDirectoryW(base.c_str(),nullptr)!=FALSE,L"test folder");
        runTests(base,argc>1?argv[1]:nullptr);
        return 0;
    }catch(...){auto message=error();fwprintf(stderr,L"FAIL %ls\n",message.c_str());return 1;}
}
