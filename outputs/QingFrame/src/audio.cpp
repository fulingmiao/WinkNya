#include "media.hpp"
#include "routes.hpp"
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>

namespace qf {
namespace {
com_ptr<IMMDeviceEnumerator> enumerator() {
    com_ptr<IMMDeviceEnumerator> dev;
    check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(dev.put())));
    return dev;
}
// Complete the asynchronous Windows process-loopback activation on its
// own COM object. A late callback never references the capture worker.
struct AudioActivation : winrt::implements<AudioActivation,IActivateAudioInterfaceCompletionHandler> {
    winrt::handle ready{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    HRESULT status=E_PENDING;
    com_ptr<IAudioClient> output;
    AUDIOCLIENT_ACTIVATION_PARAMS activation{};
    HRESULT __stdcall ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) noexcept final {
        com_ptr<IUnknown> value;
        HRESULT result{};
        status=operation->GetActivateResult(&result,value.put());
        if(SUCCEEDED(status))status=result;
        if(SUCCEEDED(status)){
            status=value?value->QueryInterface(IID_PPV_ARGS(output.put())):E_POINTER;
        }
        SetEvent(ready.get());
        return S_OK;
    }
};
struct Packet {
    Tick begin{}, end{};
    vector<float> pcm;
};
struct Input {
    com_ptr<IAudioClient> client;
    com_ptr<IAudioCaptureClient> port;
    std::deque<Packet> queue;
    UINT channels{}, hz{}, bytesPerSample{}, bytesPerFrame{};
    bool real{}, isSystem{}, running{};
    Tick next{};
    winrt::handle selected;
    bool lost{};
    ~Input() { stop(); }
    bool alive(){
        if(!selected || WaitForSingleObject(selected.get(),0)==WAIT_TIMEOUT)return true;
        lost=true;stop();return false;
    }
    void openProgram(const AppSource& app,bool exclude){
        if(!processAudioSupported())fail(tr(L"应用声音需要 Windows 版本 20348 或更高。"));
        auto unavailable=tr(L"应用已退出或存在多个实例，请重新选择声源。");
        selected.attach(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,app.pid));
        auto fresh=audioIdentity(app.pid);
        if(!selected || !alive() || fresh.born!=app.born ||
           _wcsicmp(app.path.c_str(),fresh.path.c_str())!=0)fail(unavailable);
        isSystem=true;
        auto handler=winrt::make_self<AudioActivation>();
        auto error=tr(L"无法隔离该应用的声音。请重新选择，未切换到全部声音。");
        if(!handler->ready)fail(error);
        auto& config=handler->activation;
        config.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        config.ProcessLoopbackParams.TargetProcessId=app.pid;
        config.ProcessLoopbackParams.ProcessLoopbackMode=exclude?
            PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE:PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT props{};props.vt=VT_BLOB;
        props.blob={ULONG(sizeof config),reinterpret_cast<BYTE*>(&config)};
        com_ptr<IActivateAudioInterfaceAsyncOperation> pending;
        require(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),
            &props,handler.get(),pending.put()),error);
        if(WaitForSingleObject(handler->ready.get(),5000)!=WAIT_OBJECT_0)fail(error);
        require(handler->status,error);
        if(!alive())fail(unavailable);
        client=std::move(handler->output);
        // Process loopback is device-independent. GetMixFormat is not
        // available on some builds of the virtual capture endpoint.
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,audioRate,audioRate*4,4,16,0};
        require(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK|
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,200*ms,0,&fmt,nullptr),error);
        require(client->GetService(IID_PPV_ARGS(port.put())),error);
        channels=2;hz=audioRate;bytesPerSample=2;bytesPerFrame=4;
    }
    void open(bool system, const wstring& id) {
        auto e = enumerator();
        com_ptr<IMMDevice> endpoint;
        isSystem = system;
        const wstring kind = isSystem ? tr(L"系统声音") : tr(L"麦克风");
        HRESULT hr = id.empty() ? e->GetDefaultAudioEndpoint(system?eRender:eCapture,eConsole,endpoint.put()) :
            e->GetDevice(id.c_str(),endpoint.put());
        require(hr,kind+L" · "+tr(L"未找到设备。请重新选择，或关闭该声源后重试。"));
        require(endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,client.put_void()),kind+L" · "+tr(L"无法打开设备。"));
        WAVEFORMATEX* f{};
        check_hresult(client->GetMixFormat(&f));
        Finally release([&]{ CoTaskMemFree(f); });
        GUID fmt{};
        if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= 22)
            fmt = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(f)->SubFormat;
        else if (f->wFormatTag == WAVE_FORMAT_PCM) fmt = KSDATAFORMAT_SUBTYPE_PCM;
        else if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) fmt = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        real = fmt == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        bytesPerSample = f->wBitsPerSample/8; bytesPerFrame = f->nBlockAlign;
        channels = f->nChannels; hz = f->nSamplesPerSec;
        if (!channels || !hz || bytesPerFrame < channels*bytesPerSample ||
            (real ? bytesPerSample != 4 : (fmt != KSDATAFORMAT_SUBTYPE_PCM || bytesPerSample < 2 || bytesPerSample > 4)))
            fail(kind+L" · "+tr(L"音频格式不受支持，请改用其他设备。"));
        DWORD flags = system ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0u;
        require(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,400*ms,0,f,nullptr),
            kind+L" · "+tr(L"无法初始化。请检查设备占用和 Windows 隐私设置。"));
        check_hresult(client->GetService(IID_PPV_ARGS(port.put())));
    }
    float value(const BYTE* sample) const {
        if (real) {
            float v;
            memcpy(&v,sample,4);
            return std::isfinite(v) ? v : 0.f;
        }
        int32_t v{};
        memcpy(reinterpret_cast<BYTE*>(&v)+4-bytesPerSample,sample,bytesPerSample);
        return float(v) / 2147483648.f;
    }
    void start() {
        if (client && !running && alive()) {
            require(client->Start(),isSystem?tr(L"无法启动系统声音。"):tr(L"无法启用麦克风，请确认权限。"));
            running = true; next = 0;
        }
    }
    void stop() {
        if (client && running) { client->Stop(); client->Reset(); running = false; }
        queue.clear(); next=0;
    }
    void pump() {
        if (!running || !alive()) return;
        for (int k=0;k<256;k++) {
            UINT frames{};
            DWORD flags{};
            BYTE* data{};
            UINT64 stamp{};
            auto hr = port->GetBuffer(&data,&frames,&flags,nullptr,&stamp);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            require(hr,isSystem?tr(L"系统声音设备断开，录制已停止。"):tr(L"麦克风断开，录制已停止。"));
            Finally release([&]{ port->ReleaseBuffer(frames); });
            if (!frames) break;
            const Tick now = clockNow();
            const Tick len = (Tick(frames)*sec+hz/2) / hz;
            Tick first = Tick(stamp);
            if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) || abs(now-first)>2*sec)
                first = next && abs(now-next-len)<40*ms ? next : now-len;
            // Smooth sub-millisecond timestamp noise, but retain genuine gaps (loopback silence).
            if (next && abs(next-first) < ms) first=next;
            next = first + len;
            while (!queue.empty() && queue.front().end < now-3*sec) queue.pop_front();
            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || !data) continue;
            auto& block = queue.emplace_back();
            block.begin=first; block.end=next; block.pcm.resize(frames*2);
            for (UINT j=0;j<frames;j++) {
                const BYTE* row = data+size_t(j)*bytesPerFrame;
                float l=value(row), r=channels>1?value(row+bytesPerSample):l;
                if (channels > 2) {
                    const float center = .7071f*value(row+2*bytesPerSample);
                    l+=center; r+=center;
                    for (UINT n=4;n<channels;n++) (n%2 ? r:l) += .5f * value(row+n*bytesPerSample);
                }
                block.pcm[2*j]=l; block.pcm[2*j+1]=r;
            }
        }
    }
    void mix(Tick at, std::array<float,2*audioBlock>& dest, float gain) {
        if (!running) return;
        while (!queue.empty() && queue.front().end <= at) queue.pop_front();
        if (gain<=0) return;
        for (auto& part : queue) {
            if (part.begin >= at+10*ms) break;
            const int n = int(part.pcm.size()/2);
            // Equal-rate streams need clock alignment, not resampling.
            // A fractional QPC offset fed to lerp would filter every sample
            // and attenuate treble differently for each process or restart.
            if(hz==audioRate){
                const int shift=int(std::llround(double(part.begin-at)*audioRate/sec));
                const int first=2*std::max(0,shift);
                const int end=2*std::min(audioBlock,shift+n);
                for(int j=first;j<end;++j)dest[j]+=gain*part.pcm[j-2*shift];
                continue;
            }
            const int begin = std::max(0,int(((part.begin-at)*audioRate+sec-1)/sec));
            const int end = std::min(audioBlock,int(((part.end-at)*audioRate+sec-1)/sec));
            const double offset = double(at-part.begin)*hz/sec;
            for (int i=begin;i<end;i++) {
                const double pos = std::clamp(offset+double(i)*hz/audioRate,0.,double(n-1));
                const int a=int(pos), b=std::min(n-1,a+1);
                const float frac=float(pos-a);
                for (int c=0;c<2;c++)
                    dest[2*i+c] += gain*std::lerp(part.pcm[2*a+c],part.pcm[2*b+c],frac);
            }
        }
    }
};
} // namespace
vector<Device> microphones(bool output) {
    vector<Device> result;
    auto e = enumerator();
    com_ptr<IMMDeviceCollection> list;
    check_hresult(e->EnumAudioEndpoints(output?eRender:eCapture,DEVICE_STATE_ACTIVE,list.put()));
    UINT count{};
    check_hresult(list->GetCount(&count));
    for (UINT idx=0;idx<count;idx++) {
        com_ptr<IMMDevice> dev;
        com_ptr<IPropertyStore> props;
        if (FAILED(list->Item(idx,dev.put())) || FAILED(dev->OpenPropertyStore(STGM_READ,props.put()))) continue;
        LPWSTR id{};
        if (FAILED(dev->GetId(&id))) continue;
        PROPVARIANT name{};
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&name)) && name.vt==VT_LPWSTR)
            result.push_back({name.pwszVal,id});
        PropVariantClear(&name); CoTaskMemFree(id);
    }
    return result;
}
struct Mix::Impl {
    vector<std::unique_ptr<Input>> channels;
    bool apps{};
    Input mic;
    Input& add(){return *channels.emplace_back(std::make_unique<Input>());}
};
Mix::Mix(const Options& o) : data(std::make_unique<Impl>()) {
    auto& r=o.sound;
    if(o.loopback){
        data->apps=r.mode==AudioMode::Only;
        if(r.perApp()){
            for(auto& app:resolvePrograms(r,soundPrograms()))
                data->add().openProgram(app,r.mode==AudioMode::Exclude);
        }else if(r.mode==AudioMode::Device)data->add().open(true,o.outputId);
        else fail(tr(L"请先选择应用。"));
    }
    if(o.mic)data->mic.open(false,o.micId);
}
Mix::~Mix() = default;
void Mix::start(){for(auto& ch:data->channels)ch->start();data->mic.start();}
void Mix::stop(){for(auto& ch:data->channels)ch->stop();data->mic.stop();}
void Mix::pump(){for(auto& ch:data->channels)ch->pump();data->mic.pump();}
void Mix::read(Tick at, AudioBlock& out, State& control) {
    using Buffer=std::array<float,2*audioBlock>;
    Buffer raw{},layer{};
    auto& f=control.faders;
    auto send=[](Buffer& mix,const Buffer& source,Fader& slider,bool mute){
        float peak=0;
        const float gain=mute?0.f:slider.gain.load()*.01f;
        for(size_t j=0;j<mix.size();j++){
            const float v=source[j]*gain;
            peak=std::max(peak,std::abs(v));
            mix[j]+=v;
        }
        slider.peak=std::max(slider.peak.load()*.92f,peak);
    };
    for(size_t i=0;i<data->channels.size();++i){
        auto& ch=*data->channels[i];
        if(ch.lost){
            control.audioAppLost=true;
            (data->apps?f.apps[i]:f.system).lost=true;
        }
        if(data->apps){
            Buffer track{};
            ch.mix(at,track,1.f);
            send(layer,track,f.apps[i],f.apps[i].mute);
        }else ch.mix(at,layer,1.f);
    }
    send(raw,layer,f.system,control.systemMuted);
    layer.fill(0);
    data->mic.mix(at,layer,1.f);
    send(raw,layer,f.mic,control.micMuted);
    float peak=0;
    for (size_t i=0;i<raw.size();i++) {
        float a=std::abs(raw[i]);
        if (a>.85f) a=.85f+.15f*(1.f-1.f/(1.f+(a-.85f)/.15f));
        peak=std::max(peak,a);
        out[i]=int16_t(std::lround(std::copysign(a,raw[i])*32767.f));
    }
    control.level=std::max(control.level.load()*.92f,peak);
}
#ifdef QF_TEST
#include "../tests/mixer.hpp"
#endif
} // namespace qf
