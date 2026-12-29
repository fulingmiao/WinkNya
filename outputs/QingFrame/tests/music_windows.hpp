// Real process ancestry, synthetic captions and explicit audio PIDs. These
// checks never open a player, inspect other windows or play/record audio.
int waitForCaptionTest(const wchar_t* name){
    winrt::handle stop(OpenEventW(SYNCHRONIZE,FALSE,name));
    return stop && WaitForSingleObject(stop.get(),10000)==WAIT_OBJECT_0?0:20;
}
winrt::handle captionProcess(const fs::path& image,const wstring& args,DWORD& pid){
    auto cmd=L"\""+image.wstring()+L"\" "+args;
    STARTUPINFOW si{};si.cb=sizeof si;
    si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION pi{};
    expect(CreateProcessW(image.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                          nullptr,nullptr,&si,&pi)!=FALSE,L"start caption fixture");
    CloseHandle(pi.hThread);
    pid=pi.dwProcessId;
    return winrt::handle(pi.hProcess);
}
int captionHost(){
    try{
        auto host=audioIdentity(GetCurrentProcessId());
        const auto player=musicClient(sourceName(host));
        if(!player)return 21;
        auto title=[&](bool next){
            if(player==KuGou)return next?L"酷狗音乐 Test Artist - Next - ":L"酷狗音乐 Test Artist - First - ";
            return next?L"Next - Test Artist":L"First - Test Artist";
        };
        auto h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",title(false),
                              WS_POPUP,0,0,20,20,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!h)return 22;
        Finally destroy([&]{DestroyWindow(h);});
        const NowPlaying first{L"First",L"Test Artist"},next{L"Next",L"Test Artist"};
        for(bool same:{true,false}){
            auto binary=fs::path(host.path);
            if(!same)binary=binary.parent_path()/L"other"/binary.filename();
            auto name=L"WinkNyaCaption_"+to_wstring(host.pid)+(same?L"_same":L"_different");
            winrt::handle stop(CreateEventW(nullptr,TRUE,FALSE,name.c_str()));
            if(!stop)return 23;
            DWORD pid{};
            auto child=captionProcess(binary,L"caption-wait "+name,pid);
            Finally finish([&]{SetEvent(stop.get());WaitForSingleObject(child.get(),2500);});
            auto active=audioIdentity(pid);
            if(!active.pid)return 24;
            auto stale=active;++stale.born;
            if(!audioWindowParents({stale}).empty())return 25;
            if(!same){
                if(testWindowSong(pid,MusicAuto) || testWindowSong(pid,player))return 26;
                continue;
            }
            if(testWindowSong(pid,player)!=first || testWindowSong(pid,MusicAuto)!=first)return 27;
            if(testWindowSong(pid,player==QQMusic?CloudMusic:QQMusic))return 28;
            if(testWindowSong(pid,MusicAuto,1u<<player) || testWindowSong(pid,player,1u<<player))return 29;
            SetWindowTextW(h,title(true));
            if(testWindowSong(pid,player)!=next)return 30;
            SetWindowTextW(h,L"");
            if(testWindowSong(pid,player))return 31;
            SetWindowTextW(h,title(false));
        }
        return 0;
    }catch(...){return 32;}
}
void captionChecks(){
    auto src=audioIdentity(GetCurrentProcessId());
    auto folder=dir/(L"caption-test-"+to_wstring(src.pid));
    expect(fs::create_directory(folder),L"new caption test folder");
    std::error_code ec;
    Finally cleanup([&]{fs::remove(folder/L"other",ec);fs::remove(folder,ec);});
    fs::create_directory(folder/L"other");
    for(auto file:{L"KuGou.exe",L"CloudMusic.exe",L"QQMusic.exe"}){
        auto app=folder/file,other=folder/L"other"/file;
        fs::copy_file(src.path,app);
        Finally removeApp([&]{fs::remove(app,ec);});
        fs::copy_file(src.path,other);
        Finally removeOther([&]{fs::remove(other,ec);});
        DWORD pid{},code{};
        auto process=captionProcess(app,L"caption-host",pid);
        expect(WaitForSingleObject(process.get(),20000)==WAIT_OBJECT_0 && GetExitCodeProcess(process.get(),&code),
               L"caption host completed");
        if(code)fail(wstring(file)+L" caption fixture error "+to_wstring(code));
        logLine(wstring(file)+L" synthetic tree: parent, distinct path, PID reuse, selection, pause and track change OK");
    }
}
