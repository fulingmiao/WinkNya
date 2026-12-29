// Publish only synthetic metadata to our own window. No playback, files,
// hotkeys, other applications or audio devices are used by this test.
void sessionCheck(){
    using namespace winrt::Windows::Media;
    using Manager=Control::GlobalSystemMediaTransportControlsSessionManager;
    bool free=false;
    std::thread preflight([&]{
        try{
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            Finally release([]{winrt::uninit_apartment();});
            auto manager=Manager::RequestAsync().get();
            free=manager && manager.GetSessions().Size()==0;
            if(manager)logLine(L"Windows media sessions already registered: "+to_wstring(manager.GetSessions().Size()));
        }catch(...){logLine(L"Cannot open session manager: "+describe());}
    });
    preflight.join();
    if(!free){logLine(L"SKIP existing media session or media API unavailable");return;}
    HWND window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"WinkNya media test",WS_POPUP,
        0,0,20,20,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    expect(window!=nullptr,L"media test window");
    Finally close([&]{DestroyWindow(window);});
    auto factory=winrt::get_activation_factory<SystemMediaTransportControls,ISystemMediaTransportControlsInterop>();
    SystemMediaTransportControls controls{nullptr};
    check_hresult(factory->GetForWindow(window,winrt::guid_of<SystemMediaTransportControls>(),winrt::put_abi(controls)));
    using Playback=MediaPlaybackStatus;
    controls.IsPlayEnabled(true);controls.IsPauseEnabled(true);controls.IsEnabled(true);
    auto display=controls.DisplayUpdater();
    Finally stop([&]{
        try{controls.PlaybackStatus(Playback::Closed);controls.IsEnabled(false);display.ClearAll();display.Update();}catch(...){}
    });
    auto publish=[&](const wchar_t* title,const wchar_t* artist){
        display.Type(MediaPlaybackType::Music);
        display.MusicProperties().Title(title);display.MusicProperties().Artist(artist);display.Update();
        controls.PlaybackStatus(Playback::Playing);
    };
    auto until=[&](SongWatcher& watcher,const NowPlaying& wanted,const wchar_t* label){
        auto begin=clockNow();
        do{
            MSG m{};
            while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
            if(watcher.current()==wanted){
                logLine(wstring(label)+L" observed in "+to_wstring((clockNow()-begin)/ms)+L" ms");
                return;
            }
            MsgWaitForMultipleObjects(0,nullptr,FALSE,20,QS_ALLINPUT);
        }while(clockNow()-begin<4*sec);
        fail(wstring(L"metadata missing: ")+label);
    };
    publish(L"Test Fixture 1",L"WinkNya QA");
    SongWatcher watcher(SystemMusic);
    until(watcher,{L"Test Fixture 1",L"WinkNya QA"},L"start");
    publish(L"演示曲目二",L"演示歌手");
    until(watcher,{L"演示曲目二",L"演示歌手"},L"track change");
    controls.PlaybackStatus(Playback::Paused);
    until(watcher,{},L"pause hides title");
    publish(L"Test Fixture 3",L"");
    until(watcher,{L"Test Fixture 3",L""},L"resume");
    watcher.suspend(true);
    expect(!watcher.current(),L"pausing capture immediately clears the displayed song");
    publish(L"Hidden A",L"Tester");
    publish(L"Hidden B",L"Tester");
    auto hold=clockNow()+260*ms;
    while(clockNow()<hold){
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        expect(!watcher.current(),L"no notification may restore a song while capture is paused");
        MsgWaitForMultipleObjects(0,nullptr,FALSE,15,QS_ALLINPUT);
    }
    watcher.suspend(false);
    until(watcher,{L"Hidden B",L"Tester"},L"resume capture reads the newest metadata");
    controls.PlaybackStatus(Playback::Stopped);
    until(watcher,{},L"stopped session clears title");
    logLine(L"PASS Windows media sessions");
}
