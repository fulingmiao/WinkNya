#include "compat.hpp"
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <cstring>
#include <deque>

namespace classic {
namespace {
template<class T>struct Ptr {
    T* p{};
    Ptr()=default;
    Ptr(const Ptr&)=delete;
    ~Ptr(){if(p)p->Release();}
    T* operator->()const{return p;}
};
struct Apartment {
    HRESULT hr{CoInitializeEx(nullptr,COINIT_MULTITHREADED)};
    ~Apartment(){if(SUCCEEDED(hr))CoUninitialize();}
};
bool endpoint(bool input,IMMDevice** dst){
    Ptr<IMMDeviceEnumerator> devices;
    return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices.p))) &&
           SUCCEEDED(devices->GetDefaultAudioEndpoint(input?eCapture:eRender,eConsole,dst));
}
struct Segment {
    Tick at{};
    vector<float> samples;
    Tick end()const{return at+Tick(samples.size()/2);}
};
struct Source {
    Ptr<IAudioClient> client;
    Ptr<IAudioCaptureClient> packets;
    WAVEFORMATEX* fmt{};
    std::deque<Segment> queue;
    int stride{},channels{},bytes{},rate{};
    bool floating{},live{};
    Tick priorEnd{-1};
    double residual{};
    ~Source(){
        if(live)client->Stop();
        if(fmt)CoTaskMemFree(fmt);
    }
    void begin(bool input){
        Ptr<IMMDevice> dev;
        if(!endpoint(input,&dev.p))fail(tr(L"未找到设备。请重新选择，或关闭该声源后重试。"));
        if(FAILED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(&client.p))) ||
           FAILED(client->GetMixFormat(&fmt)))fail(tr(L"无法打开设备。"));
        channels=fmt->nChannels;bytes=fmt->wBitsPerSample/8;stride=fmt->nBlockAlign;rate=int(fmt->nSamplesPerSec);
        DWORD type=fmt->wFormatTag;
        if(type==WAVE_FORMAT_EXTENSIBLE && fmt->cbSize>=22)
            type=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(fmt)->SubFormat.Data1;
        floating=type==WAVE_FORMAT_IEEE_FLOAT;
        if(rate<8000 || rate>384000 || channels<1 || channels>32 || stride!=bytes*channels ||
           (floating?bytes!=4:type!=WAVE_FORMAT_PCM || bytes<2 || bytes>4))
            fail(tr(L"音频格式不受支持，请改用其他设备。"));
        DWORD flags=input?0:AUDCLNT_STREAMFLAGS_LOOPBACK;
        if(FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,second,0,fmt,nullptr)) ||
           FAILED(client->GetService(IID_PPV_ARGS(&packets.p))) || FAILED(client->Start()))
            fail(input?tr(L"无法启用麦克风，请确认权限。"):tr(L"无法启动系统声音。"));
        live=true;
    }
    float sample(const BYTE* p)const{
        if(floating){float v;std::memcpy(&v,p,4);return std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;}
        int32_t value=0;
        std::memcpy(reinterpret_cast<BYTE*>(&value)+4-bytes,p,bytes);
        return float(value)*(1.f/2147483648.f);
    }
    void convert(BYTE* src,int frames,DWORD flags,Tick at){
        if(!src || (flags&AUDCLNT_BUFFERFLAGS_SILENT))return;
        if(priorEnd>=0 && std::abs(at-priorEnd)<192)at=priorEnd;
        else residual=0;
        const double step=double(rate)/48000;
        int count=int(std::ceil((frames-residual)/step));
        if(count<=0)return;
        Segment part;part.at=at;part.samples.resize(count*2);
        for(int i=0;i<count;++i){
            double pos=std::min(residual+i*step,double(frames-1));
            int ix=int(pos),next=std::min(ix+1,frames-1);
            float f=float(pos-ix);
            for(int c=0;c<2;++c){
                const auto p=src+(channels==1?0:c*bytes);
                part.samples[i*2+c]=sample(p+ix*stride)*(1-f)+sample(p+next*stride)*f;
            }
        }
        residual=std::max(0.,residual+count*step-frames);
        priorEnd=part.end();
        queue.push_back(std::move(part));
        // Keep memory bounded even if a driver supplies future timestamps.
        while(queue.size()>1 && (queue.back().at-queue.front().at>48000*3 || queue.size()>600))
            queue.pop_front();
    }
    bool drain(Tick origin,bool paused){
        if(!live)return true;
        if(paused){queue.clear();priorEnd=-1;residual=0;}
        for(int j=0;j<512;++j){
            BYTE* data{};UINT32 n{};DWORD flags{};UINT64 offset{},qpc{};
            auto hr=packets->GetBuffer(&data,&n,&flags,&offset,&qpc);
            if(hr==AUDCLNT_S_BUFFER_EMPTY)return true;
            if(FAILED(hr))break;
            Tick time=Tick(qpc),t=now();
            if((flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) || time<t-3*second || time>t+second/4)
                time=t-n*second/rate;
            bool valid=n>0 && n<=UINT32(rate*2);
            if(!paused && valid)convert(data,int(n),flags,(time-origin)*48000/second);
            if(FAILED(packets->ReleaseBuffer(n)) || !valid)break;
        }
        client->Stop();live=false;return false;
    }
    void mix(Tick start,int frames,float* dst,float volume){
        while(!queue.empty()){
            auto& p=queue.front();
            if(p.at>=start+frames)break;
            auto lo=std::max(start,p.at),hi=std::min(start+frames,p.end());
            for(Tick n=lo;n<hi;++n){
                for(int c=0;c<2;++c)dst[(n-start)*2+c]+=p.samples[(n-p.at)*2+c]*volume;
            }
            if(p.end()>start+frames)break;
            queue.pop_front();
        }
    }
};
struct Mixer {
    Source system,mic;
    Tick written{};
    bool enabled{},both{};
    void begin(const Capture& s){
        if(s.desktopAudio)system.begin(false);
        if(s.mic)mic.begin(true);
        both=s.desktopAudio && s.mic;enabled=s.desktopAudio || s.mic;
    }
    void drain(Tick origin,bool paused,Task& task){
        if(!system.drain(origin,paused))task.lostAudio=true;
        if(!mic.drain(origin,paused))task.lostAudio=true;
    }
    void write(Output& dst,Tick end){
        if(!enabled)return;
        Tick sampleEnd=(end*48000+second/2)/second;
        while(written<sampleEnd){
            float mix[4096]{};
            int16_t pcm[4096];
            int n=int(std::min<Tick>(2048,sampleEnd-written));
            system.mix(written,n,mix,both?.65f:1.f);
            mic.mix(written,n,mix,both?.8f:1.f);
            for(int i=0;i<n*2;i++)pcm[i]=int16_t(std::clamp(mix[i],-1.f,1.f)*32767.f);
            dst.audio(pcm,n,written*second/48000);written+=n;
        }
    }
};

struct Desktop {
    HDC dc{},buffer{};
    HBITMAP dib{};
    HGDIOBJ old{};
    void* bits{};
    RECT area{};
    int w{},h{};
    bool ownsDc{};
    ~Desktop(){
        if(old && old!=HGDI_ERROR)SelectObject(buffer,old);
        if(dib)DeleteObject(dib);
        if(buffer)DeleteDC(buffer);
        if(dc && ownsDc)ReleaseDC(nullptr,dc);
    }
    void init(const RECT& bounds,int width,int height){
        area=bounds;w=width;h=height;
        if(!dc){dc=GetDC(nullptr);ownsDc=true;}
        if(dc)buffer=CreateCompatibleDC(dc);
        BITMAPINFO info{};
        auto& hdr=info.bmiHeader;
        hdr.biSize=sizeof hdr;hdr.biWidth=w;hdr.biHeight=-h;
        hdr.biPlanes=1;hdr.biBitCount=32;hdr.biCompression=BI_RGB;
        if(buffer)dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(dib)old=SelectObject(buffer,dib);
        if(!old || old==HGDI_ERROR || !bits)fail(tr(L"无法捕获选定的画面，请检查录屏权限或重新选择。"));
        SetStretchBltMode(buffer,HALFTONE);SetBrushOrgEx(buffer,0,0,nullptr);
    }
    bool grab(Frame& frame,bool cursor){
        int sw=area.right-area.left,sh=area.bottom-area.top;
        if(!StretchBlt(buffer,0,0,w,h,dc,area.left,area.top,sw,sh,SRCCOPY|CAPTUREBLT))return false;
        if(cursor){
            CURSORINFO ci{sizeof ci};
            ICONINFO icon{};
            if(GetCursorInfo(&ci) && (ci.flags&CURSOR_SHOWING) && PtInRect(&area,ci.ptScreenPos) &&
               GetIconInfo(ci.hCursor,&icon)){
                int x=MulDiv(ci.ptScreenPos.x-area.left-int(icon.xHotspot),w,sw);
                int y=MulDiv(ci.ptScreenPos.y-area.top-int(icon.yHotspot),h,sh);
                BITMAP bm{};
                int cw=GetSystemMetrics(SM_CXCURSOR),ch=GetSystemMetrics(SM_CYCURSOR);
                if(GetObjectW(icon.hbmColor?icon.hbmColor:icon.hbmMask,sizeof bm,&bm)){
                    cw=bm.bmWidth;ch=bm.bmHeight/(icon.hbmColor?1:2);
                }
                DrawIconEx(buffer,x,y,ci.hCursor,std::max(1,MulDiv(cw,w,sw)),
                           std::max(1,MulDiv(ch,h,sh)),0,nullptr,DI_NORMAL);
                if(icon.hbmColor)DeleteObject(icon.hbmColor);
                if(icon.hbmMask)DeleteObject(icon.hbmMask);
            }
        }
        GdiFlush();
        std::memcpy(frame.address(),bits,frame.bytes());
        return true;
    }
};
} // namespace

bool audioAvailable(bool input){
    Ptr<IMMDevice> dev;
    return endpoint(input,&dev.p);
}
void record(const Capture& s,const wstring& path,Task& task){
    Apartment apartment;
    Desktop screen;
    int w=0,h=0;
    if(s.board){
        auto p=s.board->read();
        if(!p)fail(tr(L"白板未准备好，已取消录制。"));
        w=p->w;h=p->h;
    }else{
        int sw=s.rect.right-s.rect.left,sh=s.rect.bottom-s.rect.top;
        if(sw<32 || sh<32)fail(tr(L"无效的视频画面尺寸。"));
        double scale=std::min({1.,double(s.height)/sh,double(s.height)*16/(9.*sw)});
        w=std::max(32,int(scale*sw)&~1);h=std::max(32,int(scale*sh)&~1);
#ifdef QF_TEST
        if(!s.fixture)fail(L"Test needs a private memory surface");
        screen.dc=s.fixture;
#endif
        screen.init(s.rect,w,h);
    }
    Output dst(path,w,h,s.fps,s.mic||s.desktopAudio,true,s.codec);
    Frame frame(w,h);
    Mixer mixer;mixer.begin(s);
    Tick origin=now(),pts=0,next=0,pausedAt=-1;
    bool failed=false,haveFrame=false;
    const Tick step=second/s.fps;
    for(;;){
        Tick clock=now(),elapsed=clock-origin;
        if(task.paused && pausedAt<0){
            pausedAt=clock;
            mixer.drain(origin,false,task);mixer.write(dst,elapsed);
        }else if(!task.paused && pausedAt>=0){
            mixer.drain(origin,true,task);
            origin+=clock-pausedAt;pausedAt=-1;
            elapsed=clock-origin;next=elapsed;
        }
        if(pausedAt>=0)elapsed=pausedAt-origin;
        mixer.drain(origin,pausedAt>=0,task);
        if(haveFrame && task.cancel){
            task.elapsed=std::max(pts+1,elapsed);
            break;
        }
        if(pausedAt>=0 && haveFrame){Sleep(8);continue;}
        if(haveFrame && elapsed<next){
            Sleep(DWORD(std::clamp<Tick>((next-elapsed)/10000,1,8)));
            continue;
        }
        if(haveFrame){
            dst.video(frame,pts,std::max<Tick>(1,elapsed-pts));++task.frames;
            mixer.write(dst,elapsed-second/20);
        }
        pts=elapsed;
        if(s.board){
            auto image=s.board->read();
            if(!image || image->w!=w || image->h!=h){failed=true;break;}
            frame=*image;
        }else if(!screen.grab(frame,s.cursor)){failed=true;break;}
        if(!haveFrame)pts=0;
        haveFrame=true;task.started=true;task.elapsed=elapsed;
        next=(elapsed/step+1)*step;
    }
    if(!haveFrame)fail(tr(L"无法捕获选定的画面，请检查录屏权限或重新选择。"));
    if(!failed){
        Tick end=std::max<Tick>(task.elapsed,pts+second/1000);
        if(task.frames==0)end=std::max(step,end);
        dst.video(frame,pts,end-pts);++task.frames;
        mixer.drain(origin,pausedAt>=0,task);mixer.write(dst,end);
        task.elapsed=end;
    }else mixer.write(dst,pts);
    dst.finish();task.result=path;
    if(failed)fail(tr(L"无法捕获选定的画面，请检查录屏权限或重新选择。"));
}
} // namespace classic
