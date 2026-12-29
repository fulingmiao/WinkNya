// All WGC targets are windows created by the test executable itself.
// No real music sessions, keystrokes, accounts or camera frames are needed.
void titleTests(){
    expect(validEndpoint(L"http://127.0.0.1:8000") && validEndpoint(L"http://localhost:11434/v1/") &&
        validEndpoint(L"https://example.org/v1/chat/completions"),L"supported endpoints");
    for(auto address:{L"http://example.com",L"http://localhost.bad",L"https://user:pwd@x/v1",
                      L"https://x/v1?key=secret",L"https://x/#secret",L"file:///C:/test",L"https://x/v1\nHeader"})
        expect(!validEndpoint(address),L"no cleartext, credentials, query, fragments or control characters");
    wchar_t port[8]{};
    auto len=GetEnvironmentVariableW(L"QF_TEST_TITLE_PORT",port,UINT(std::size(port)));
    expect(len>0 && len<6 && _wtoi(port)>0 && _wtoi(port)<65536,L"a local mock port is required");
    AIOptions opt{true,L"http://127.0.0.1:"+to_wstring(_wtoi(port)),L"mock-local"};
    const auto base=opt.endpoint;
    auto bad=[&](const wstring& key){
        try{requestTitle(opt,key,L"manual test");return false;}catch(const Error&){return true;}
    };
    opt.enabled=false;expect(bad(L""),L"AI disabled by default");
    opt.enabled=true;expect(bad(L"invalid\r\nX-Dummy: 1"),L"reject malformed keys");
    TitleSession editor;editor.notes=L"手填内容\n测试";editor.token=L"test-dummy";
    editor.start(opt);
    for(int i=0;i<250 && !editor.reply->ready;++i)Sleep(20);
    expect(editor.reply->ready,L"mock response arrived");
    if(!editor.reply->error.empty())fail(editor.reply->error);
    expect(editor.reply->text==L"手填的测试标题",L"read JSON and normalize text");
    editor.cancel();expect(editor.token.empty() && editor.notes.empty(),L"clear session credentials");
    opt.endpoint=base+L"/custom/v1/chat/completions";
    expect(requestTitle(opt,{},L"custom path")==L"Local result",L"explicit path and no token");
    for(auto prefix:{L"/reject",L"/redirect",L"/malformed",L"/huge"}){
        opt.endpoint=base+wstring(prefix);
        expect(bad(L"test-dummy"),L"reject unsafe or invalid responses");
    }
    logLine(L"Only typed text sent to localhost. Request shape, no redirects, auth, response limits and disabled mode passed");
    auto local=[&]{return testServiceSong(static_cast<unsigned short>(_wtoi(port)));};
    expect(local()==NowPlaying{L"Blue Afternoon",L"演示歌手"},L"local song metadata with unicode artist");
    for(int i=0;i<7;i++)expect(!local(),L"paused, empty, ad, wrong JSON, redirected, large and error replies stay hidden");
    expect(local()==NowPlaying{L"新曲目",L""},L"recover without stale artist or cover fetch");
    {
        SongWatcher watcher(ServiceMusic,static_cast<unsigned short>(_wtoi(port)));
        auto awaitTrack=[&](const wchar_t* name){
            for(int i=0;i<150 && !watcher.current();i++)Sleep(10);
            expect(watcher.current().title==name,L"song reader refreshes after resume");
        };
        awaitTrack(L"Take 10");
        watcher.suspend(true);
        Sleep(1100);
        expect(!watcher.current(),L"no song cached while paused");
        watcher.suspend(false);
        awaitTrack(L"Take 11");
    }
    logLine(L"Local Now Playing Service contract, isolation, fallback and recovery passed");
}
void testDecorations(Target t){
    auto previous=loadOptions();Finally restore([&]{try{saveOptions(previous);}catch(...){}});
    Options o;o.folder=dir;o.mic=o.loopback=o.cursor=o.ripple=false;o.review=false;
    auto& d=o.extras;
    expect(!d.enabled() && !o.ai.enabled && o.sound.mode==AudioMode::Device,L"new features off by default");
    d.cat=d.music=d.keys=true;d.monitor=false;d.size=2;d.player=ManualMusic;d.manual=L"Demo";
    d.bindings=arrowPad;d.labels[0]=L"Move";d.petWindow=t.window;d.petPid=t.pid;
    o.ai={true,L"http://localhost:4567/v1",L"fixture"};
    o.sound.mode=AudioMode::Only;o.sound.include={{L"Illustration.exe",321,42,63,true}};
    o.sound.omit={L"Ignore.exe",123,100};saveOptions(o);
    auto read=loadOptions();
    expect(read.extras.enabled() && read.extras.size==2 && read.extras.player==ManualMusic &&
        read.extras.manual==L"Demo" && read.extras.labels[0]==L"Move" && read.extras.bindings==arrowPad &&
        !read.extras.petWindow && !read.extras.petPid && read.ai.model==o.ai.model &&
        read.sound.mode==AudioMode::Only && read.sound.include.size()==1 && !read.sound.include[0].pid &&
        !read.sound.include[0].born && read.sound.include[0].gain==63 && read.sound.include[0].muted &&
        read.sound.omit.path==o.sound.omit.path && !read.sound.omit.pid,L"configuration round trip, no transient identifiers");
    expect(musicClient(L"KuGou.exe")==KuGou && musicClient(L"QQMusic.exe")==QQMusic &&
        musicClient(L"CloudMusic.exe")==CloudMusic && musicClient(L"NetEaseMusic")==CloudMusic &&
        musicClient(L"NetEase.Mail")==0 && musicClient(L"editor.exe")==0,L"music filters");
    expect(musicClient(L"{GUID}\\Tencent\\QQMusic\\QQMusic.exe")==QQMusic &&
        musicClient(L"NetEase.CloudMusic_publisher!App")==CloudMusic &&
        musicClient(L"com.netease.cloudmusic")==CloudMusic && musicClient(L"KUGOU.KuGouMusic")==KuGou,
        L"desktop, namespaced and packaged media IDs");
    for(auto other:{L"C:\\QQMusic\\notes.exe",L"C:/KuGou/player.exe",L"QQMusicHelper.exe",
                    L"CloudMusic-test",L"unrelated-qqmusic-demo.exe",L"NetEase.Mail!CloudMusic",
                    L"MusicCloudMusic",L"com.other.qqmusic",L"酷狗工具箱"})
        expect(musicClient(other)==0,L"unrelated programs cannot match by substring");
    const wstring loop=L"酷狗音乐 演示歌手 - Blue-Afternoon - ";
    for(size_t i=0;i<loop.size();++i)
        expect(windowMetadata(KuGou,loop.substr(i)+loop.substr(0,i))==NowPlaying{L"Blue-Afternoon",L"演示歌手"},
               L"KuGou rolling title, including split marker");
    expect(windowMetadata(KuGou,L"演示歌手 - 新曲目")==NowPlaying{L"新曲目",L"演示歌手"} &&
        windowMetadata(QQMusic,L"新曲目 - 演示歌手 - QQ音乐")==NowPlaying{L"新曲目",L"演示歌手"} &&
        windowMetadata(CloudMusic,L"新曲目 - 演示歌手")==NowPlaying{L"新曲目",L"演示歌手"} &&
        !windowMetadata(KuGou,L"酷狗音乐 - 桌面歌词") && !windowMetadata(QQMusic,L"QQ音乐") &&
        !windowMetadata(SystemMusic,L"文档 - 编辑器"),L"window track order and non-track captions");
    expect(windowMetadata(QQMusic,L"新曲目 - Live - 演示歌手 - QQ音乐")==NowPlaying{L"新曲目 - Live",L"演示歌手"} &&
        windowMetadata(CloudMusic,L"新曲目 - Live - 演示歌手")==NowPlaying{L"新曲目 - Live",L"演示歌手"} &&
        windowMetadata(KuGou,L"演示歌手 - 新曲目 - Live")==NowPlaying{L"新曲目 - Live",L"演示歌手"} &&
        windowMetadata(QQMusic,L"QQMusic Nights - 演示歌手")==NowPlaying{L"QQMusic Nights",L"演示歌手"},
        L"titles retain version suffixes and words resembling a player");
    KeyPulses pulses;
    expect(pulses.update(3,0,140)==3 && pulses.update(4,70*ms,140)==7 &&
        pulses.update(0,140*ms,140)==4 && !pulses.update(0,220*ms,140),L"pulse hold and release");
    WidgetPainter painter;
    SoundProgram launcher{{L"Launcher.exe",11,7},L"Launcher",true,{}};
    SoundProgram game{{L"Game.exe",23,12},L"Game",true,{17,11}};
    SoundProgram chat{{L"Chat.exe",29,25},L"Chat",true,{17,11}};
    expect(overlaps(launcher,game) && overlaps(game,launcher) && !overlaps(game,chat),L"nested sources versus siblings");
    AudioRoutes routing{AudioMode::Only,{game.source,launcher.source},{}};
    bool rejected=false;
    try{resolvePrograms(routing,{launcher,game});}catch(const Error&){rejected=true;}
    expect(rejected,L"never mix a child and its parent twice");
    routing.include[1]=chat.source;
    expect(resolvePrograms(routing,{chat,game}).size()==2,L"sibling apps remain independent");
    d.petWindow=nullptr;d.petPid=0;
    auto up=painter.pad(d,0,true),a=painter.pad(d,1,true),b=painter.pad(d,32,true);
    expect(a->bgra!=b->bgra && a->bgra!=up->bgra && !a->bgra[3],L"animated paws and transparent edge");
    for(size_t i=0;i<a->bgra.size();i+=4)
        expect(std::max({a->bgra[i],a->bgra[i+1],a->bgra[i+2]})<=int(a->bgra[i+3])+1,L"premultiplied tile");
    for(auto size:{Dims{1920,1080},Dims{400,900},Dims{256,144}})for(int corner=0;corner<4;corner++){
        auto box=widgetBox(size,{a,corner,2,305});
        expect(box.x>0 && box.y>0 && box.right()<size.w && box.bottom()<size.h,L"widget clamped to canvas");
    }
    logLine(L"Opt-in preferences, music filters, key holds, alpha and placement passed");
    o.sound={};o.ai={};o.maxSide=1280;o.fps=30;
    auto run=[&](bool external=false){
        State st;
        st.pointerFixture=[](Tick){return Pointer{};};
        st.padFixture=[](Tick at){return at<500*ms?1u:32u;};
        st.songFixture=[](Tick at)->NowPlaying{
            if(at>=950*ms)return {};
            return at<450*ms?NowPlaying{L"Morning Light",L"Test A"}:NowPlaying{L"Paper Sky",L"Test B"};
        };
        std::atomic<bool> done{};
        auto thread=std::thread([&]{capture(t,o,st,false);done=true;});
        for(int i=0;i<1500 && !st.ready && !done;++i)Sleep(10);
        bool suspended=false;
        if(st.ready){
            Sleep(245);st.pause=true;Sleep(165);
            suspended=!st.widgets.live;
            st.pause=false;Sleep(1080);
        }
        st.finish=true;thread.join();
        if(!st.error.empty())fail(st.error);
        note(st.result);
        expect(st.result.warning.empty() && !st.result.file.empty() && st.result.duration>sec,L"video recorded");
        expect(!st.widgets.live && suspended && !st.widgets.tiles[0].pixels,L"no mirror during pause or after stop");
        if(external)expect(!st.widgets.fallback,L"second WGC source active");
        return st.result;
    };
    auto blue=[](const Image& f){
        int count=0;
        for(int y=12;y<49;y++)for(int x=12;x<100;x++){
            auto i=(size_t(y)*f.w+x)*4;
            if(f.bgra[i]>f.bgra[i+2]+30)++count;
        }
        return count;
    };
    auto direct=run();
    auto early=readVideo(direct.file,220*ms,0),late=readVideo(direct.file,1130*ms,0);
    savePng(dir/L"widgets-live.png",early);
    expect(blue(early)>160 && blue(late)<20,L"song title appears and disappears in MP4");
    int changed=0;
    for(int y=early.h-116;y<early.h-4;y++)for(int x=early.w-201;x<early.w-5;x++){
        auto i=(size_t(y)*early.w+x)*4;
        changed+=abs(early.bgra[i+2]-late.bgra[i+2])>55;
    }
    expect(changed>150 && !direct.hasProject,L"animated keys and paws in direct video");
    logLine(L"Decoded direct recording shows the correct key changes and song timings");
    d.onCanvas=true;o.studio=false;d.keys=d.cat=false;
    auto studio=run();
    Project p;
    expect(studio.hasProject && loadProject(studio,p) && p.music.changes.size()==3,L"track saved and loaded");
    expect(p.cues.empty() && !p.edits.cursor.separate,L"song-only edit track does not save pointer positions");
    expect(!blue(readVideo(studio.file,200*ms,0)),L"clean source has no title");
    expect(viewAt(p,0).song.title==L"Morning Light" && viewAt(p,700*ms).song.title==L"Paper Sky" &&
        !viewAt(p,1100*ms).song,L"timeline");
    renderStill(studio,p,700*ms,dir/L"widgets-studio.png");
    expect(blue(readPng(dir/L"widgets-studio.png",0))>160,L"song painted in editor export");
    p.edits.hideMusic=true;saveProject(studio,p,true);Project hidden;
    expect(loadProject(studio,hidden) && !viewAt(hidden,300*ms).song && hidden.music.changes.size()==3,L"hide and preserve");
    p.edits.hideMusic=false;saveProject(studio,p,true);
    Export cut;cut.begin=600*ms;cut.end=1220*ms;trimVideo(studio,cut,dir);
    if(!cut.error.empty())fail(cut.error);
    Project trimmed;
    expect(loadProject(cut.result,trimmed) && viewAt(trimmed,0).song.title==L"Paper Sky" &&
        !viewAt(trimmed,500*ms).song,L"trimmed song track starts with previous title");
    Export job;job.project=std::make_unique<Project>(p);job.interpolate=true;o.fps=60;
    smoothVideo(studio,o,job);if(!job.error.empty())fail(job.error);
    expect(blue(readVideo(job.result.file,200*ms,0))>160 && blue(readVideo(job.result.file,1100*ms,0))<20,L"interpolated recording includes timed song");
    note(job.result);
    logLine(L"Opt-in metadata, clean source, project reload, hide, trim and 60 fps export passed");
    o.fps=30;o.studio=false;d.music=false;d.cat=true;d.petWindow=t.window;d.petPid=t.pid;
    d.greenScreen=true;
    auto pet=run(true);
    auto second=readVideo(pet.file,700*ms,0);
    savePng(dir/L"widgets-window.png",second);
    auto corner=widgetBox({second.w,second.h},{second.w,second.h},d.padCorner,2,0);
    auto i=(size_t(corner.y+8)*second.w+size_t(corner.x+9))*4;
    expect(second.bgra[i+2]>175 && second.bgra[i]<120,L"second source rendered");
    auto clear=(size_t(corner.y+8)*second.w+size_t(corner.right()-10))*4;
    expect(second.bgra[clear+1]<125,L"green screen removed");
    logLine(L"Second WGC source and chroma key passed against an owned synthetic source");
}
