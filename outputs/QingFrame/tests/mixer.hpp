// Included only by the test build of audio.cpp. Feed timestamped in-memory
// packets into the real resampler, mute controls, meter and limiter.
void Mix::checkSynthetic() {
    Options o;
    o.mic=o.loopback=false;
    Mix mixer(o);
    auto& system=mixer.data->add();
    auto& mic=mixer.data->mic;
    auto requireNear=[](double actual,double value,double limit) {
        if (abs(actual-value)>limit) fail(L"Mixed signal differs at "+to_wstring(actual)+L", expected "+to_wstring(value));
    };
    // WASAPI formats found on stereo and mono endpoints.
    int16_t neg=-16384;
    system.bytesPerSample=2;
    requireNear(system.value(reinterpret_cast<const BYTE*>(&neg)),-.5,1.e-6);
    const BYTE positive[3]={0x00,0x00,0x40};
    system.bytesPerSample=3;
    requireNear(system.value(positive),.5,1.e-6);
    float sample=.77f;
    system.bytesPerSample=4;system.real=true;
    requireNear(system.value(reinterpret_cast<const BYTE*>(&sample)),sample,1.e-6);
    auto signal=[](Input& input,UINT rate,Tick start,int lengthMs,float l,float r) {
        input.hz=rate;input.running=true;
        auto& data=input.queue.emplace_back();
        data.begin=start;data.end=start+lengthMs*ms;
        const int n=rate*lengthMs/1000;
        data.pcm.resize(2*n);
        for (int j=0;j<n;j++) {
            data.pcm[2*j]=l;
            data.pcm[2*j+1]=r;
        }
    };
    const Tick start=15*sec;
    signal(system,44100,start,40,.2f,-.1f);
    signal(mic,16000,start+5*ms,30,.15f,.15f);
    AudioBlock block{};
    State state;
    auto check=[&](int i,double l,double r){
        requireNear(block.at(2*i)/32767.,l,1.e-4);
        requireNear(block.at(2*i+1)/32767.,r,1.e-4);
    };
    mixer.read(start,block,state);
    check(0,.2,-.1);check(239,.2,-.1);
    check(240,.35,.05);check(479,.35,.05);
    requireNear(state.level,.35,1.e-4);
    state.micMuted=true;
    mixer.read(start+10*ms,block,state);
    check(0,.2,-.1);check(479,.2,-.1);
    state.micMuted=false;state.systemMuted=true;
    mixer.read(start+20*ms,block,state);
    check(300,.15,.15);
    state.systemMuted=false;
    mixer.read(start+30*ms,block,state);
    check(239,.35,.05);check(240,.2,-.1);
    mixer.read(start+40*ms,block,state);
    check(14,0,0);
    signal(system,44100,start+50*ms,10,.96f,-.96f);
    signal(mic,48000,start+50*ms,10,.9f,-.9f);
    mixer.read(start+50*ms,block,state);
    if (block[0]<30400 || block[0]>=32767 || block[0]!=-block[1]) fail(L"Audio limiter failed");
    // Check sample positions of a resampled 441 Hz signal.
    signal(system,44100,start+60*ms,10,0,0);
    auto& pcm=system.queue.back().pcm;
    for (size_t k=0;k<pcm.size()/2;k++) pcm[2*k]=float(.25*std::sin(2*std::numbers::pi*k/100));
    mixer.read(start+60*ms,block,state);
    for (int k=0;k<479;k++)
        requireNear(block[2*k]/32767.,.25*std::sin(2*std::numbers::pi*441*k/48000),.00016);
    mixer.stop();
    if (!system.queue.empty() || !mic.queue.empty()) fail(L"Buffered audio retained after stop");
    // A WASAPI packet timestamp is in 100 ns ticks, not aligned to a
    // sample boundary. At 48 kHz a 100-tick offset is only 0.48 sample.
    // It must not turn an alternating waveform into an almost flat line.
    state.systemMuted=false;
    state.faders.system.reset(100);
    mixer.data->apps=true;
    auto& app2=mixer.data->add();
    state.faders.apps[0].reset(50);
    state.faders.apps[1].reset(100);
    signal(system,audioRate,start+100,40,0,0);
    signal(app2,audioRate,start-100,40,0,.15f);
    auto& tone=system.queue.back().pcm;
    for(size_t k=0;k<tone.size()/2;++k)tone[2*k]=(k%2?.4f:-.4f);
    mixer.read(start,block,state);
    check(1,.2,.15);check(0,-.2,.15);check(478,-.2,.15);check(479,.2,.15);
    state.faders.apps[1].mute=true;
    state.faders.apps[0].gain=100;
    mixer.read(start+10*ms,block,state);
    check(0,-.4,0);check(1,.4,0);check(479,.4,0);
    state.faders.system.gain=50;
    state.faders.apps[1].mute=false;
    mixer.read(start+20*ms,block,state);
    check(0,-.2,.075);check(479,.2,.075);
    state.systemMuted=true;
    mixer.read(start+30*ms,block,state);
    check(0,0,0);check(479,0,0);
    mixer.stop();
    // Adjacent 48 kHz packets split across mixer blocks must join exactly
    // once. Keep an intentional two-sample gap at the beginning.
    state.systemMuted=false;
    state.faders.system.gain=100;
    signal(system,audioRate,start+420,10,.1f,-.1f);
    signal(system,audioRate,start+420+10*ms,10,.2f,-.2f);
    mixer.read(start,block,state);
    check(0,0,0);check(1,0,0);check(2,.1,-.1);check(479,.1,-.1);
    mixer.read(start+10*ms,block,state);
    check(0,.1,-.1);check(1,.1,-.1);check(2,.2,-.2);check(479,.2,-.2);
    mixer.read(start+20*ms,block,state);
    check(0,.2,-.2);check(1,.2,-.2);check(2,0,0);
    mixer.stop();
}

