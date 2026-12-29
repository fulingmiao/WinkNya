// An explicit integration test. Two short, very quiet calibration tones
// are identified by their frequencies. No captured samples are saved.
int calibrationSource(const wstring& args) {
    auto stop=winrt::handle(OpenEventW(SYNCHRONIZE,FALSE,args.substr(5).c_str()));
    if(!stop)return 21;
    const int freq=args[4]==L'A'?16100:17700;
    WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,audioRate,audioRate*4,4,16,0};
    HWAVEOUT dev{};
    if(waveOutOpen(&dev,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)return 22;
    Finally close([&]{waveOutClose(dev);});
    vector<short> samples(audioRate*2);
    for(int i=0;i<audioRate;++i)
        samples[2*i]=samples[2*i+1]=short(std::lround(112*std::sin(2*std::numbers::pi*freq*i/audioRate)));
    WAVEHDR h{};h.lpData=reinterpret_cast<char*>(samples.data());
    h.dwBufferLength=DWORD(samples.size()*2);h.dwFlags=WHDR_BEGINLOOP|WHDR_ENDLOOP;h.dwLoops=12;
    if(waveOutPrepareHeader(dev,&h,sizeof h)!=MMSYSERR_NOERROR)return 23;
    Finally end([&]{waveOutReset(dev);waveOutUnprepareHeader(dev,&h,sizeof h);});
    if(waveOutWrite(dev,&h,sizeof h)!=MMSYSERR_NOERROR)return 24;
    WaitForSingleObject(stop.get(),12000);
    return 0;
}
struct CalibrationProcess {
    wstring eventName;
    winrt::handle stop,process;
    fs::path exe;
    DWORD pid{};
    explicit CalibrationProcess(wchar_t id){
        wchar_t path[32768]{};
        GetModuleFileNameW(nullptr,path,UINT(std::size(path)));
        eventName=L"WinkNyaTest"+to_wstring(GetCurrentProcessId())+id;
        stop.attach(CreateEventW(nullptr,TRUE,FALSE,eventName.c_str()));
        exe=dir/(eventName+L".exe");
        fs::copy_file(path,exe,fs::copy_options::overwrite_existing);
        auto command=L"\""+exe.wstring()+L"\" tone"+id+eventName;
        STARTUPINFOW start{};start.cb=sizeof start;start.dwFlags=STARTF_USESHOWWINDOW;start.wShowWindow=SW_HIDE;
        PROCESS_INFORMATION info{};
        expect(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&info)!=0,
            L"start audio fixture");
        CloseHandle(info.hThread);
        pid=info.dwProcessId;process.attach(info.hProcess);
    }
    void finish(){
        SetEvent(stop.get());
        WaitForSingleObject(process.get(),2500);
    }
    ~CalibrationProcess(){
        finish();
        std::error_code ec;
        fs::remove(exe,ec);
    }
};
void appAudioTests(){
    Mix::checkSynthetic();
    logLine(L"Resampling, levels, mute, peak and limiter OK");
    if(!processAudioSupported())fail(L"Process loopback unsupported on this host");
    CalibrationProcess first(L'A'),second(L'B');
    auto present=[](const auto& all,DWORD id){
        return std::any_of(all.begin(),all.end(),[&](auto& p){return p.source.pid==id && p.active;});
    };
    for(int i=0;i<35;++i) {
        Sleep(55);
        auto all=soundPrograms();
        if(present(all,first.pid)&&present(all,second.pid))break;
    }
    auto all=soundPrograms();
    expect(present(all,first.pid)&&present(all,second.pid),L"discovery of active WASAPI applications");
    AppSource a=audioIdentity(first.pid),b=audioIdentity(second.pid);
    Options o;o.systemLevel=100;
    auto& route=o.sound;
    route.mode=AudioMode::Only;
    auto rejects=[&]{
        try{resolvePrograms(route,all);return false;}catch(const Error&){return true;}
    };
    expect(rejects(),L"empty route is closed");
    route.include={a,a};
    expect(rejects(),L"duplicate source rejected");
    route.include={a};++route.include[0].born;
    expect(rejects(),L"reused PID rejected");
    route.include={a};
    State state;
    auto sample=[&](Mix& mixer,const wchar_t* name){
        Tick start=clockNow();
        std::array<double,2> energy{};
        for(int k=0;k<36;k++){
            auto at=start+k*10*ms;
            while(clockNow()<at+75*ms){mixer.pump();Sleep(3);}
            mixer.pump();
            AudioBlock block{};
            mixer.read(at,block,state);
            if(k<8)continue;
            for(int f=0;f<2;f++){
                double c=0,s=0;
                for(int j=0;j<audioBlock;++j){
                    const auto t=2*std::numbers::pi*(f?17700:16100)*j/audioRate;
                    double sampleValue=(1-std::cos(2*std::numbers::pi*j/audioBlock))*block[2*j];
                    c+=std::cos(t)*sampleValue;s+=std::sin(t)*sampleValue;
                }
                energy[f]+=2*std::hypot(c,s)/(audioBlock*28);
            }
        }
        logLine(wstring(name)+L"   A 16100 Hz = "+to_wstring(energy[0])+L"   B 17700 Hz = "+to_wstring(energy[1]));
        return energy;
    };
    double base=0;
    {
        state.faders.reset(o);
        Mix mixer(o);mixer.start();
        auto r=sample(mixer,L"Only A");
        base=r[0];
        expect(r[0]>3 && r[1]<r[0]*.08,L"only A audible");
        mixer.stop();
    }
    route.mode=AudioMode::Exclude;route.omit=a;
    {
        state.faders.reset(o);
        Mix mixer(o);mixer.start();
        auto r=sample(mixer,L"Exclude A");
        expect(r[1]>3 && r[0]<r[1]*.15,L"application A excluded and B retained");
        mixer.stop();
    }
    route.mode=AudioMode::Only;route.include={a,b};route.include[0].gain=50;
    {
        state.faders.reset(o);
        Mix mixer(o);mixer.start();
        auto r=sample(mixer,L"A half + B full");
        expect(r[0]>.44*base && r[0]<.56*base && r[1]>3,L"two channels at different levels");
        state.faders.apps[1].mute=true;
        state.faders.apps[0].gain=100;
        r=sample(mixer,L"Live B mute");
        expect(r[0]>.88*base && r[0]<1.12*base && r[1]<r[0]*.08,L"live faders");
        state.faders.apps[1].mute=false;
        first.finish();
        r=sample(mixer,L"A exited");
        expect(r[0]<r[1]*.08 && r[1]>3 && state.audioAppLost && state.faders.apps[0].lost,L"lost source stays silent");
        mixer.stop();
    }
    expect(!audioIdentity(first.pid).pid,L"test process ended");
}
