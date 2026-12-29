#pragma once
#include "compat.hpp"
#include <mmsystem.h>
#include <deque>

namespace classic {
// Preview is also a local video player. It decodes in the application even
// when the system shell has no HEVC association or Media Foundation codecs.
struct Preview {
    std::unique_ptr<Video> video;
    std::unique_ptr<Audio> audio;
    struct Packet {
        WAVEHDR header{};
        std::array<int16_t,2400*2> pcm{};
    };
    std::deque<Packet> queue;
    HWAVEOUT wave{};
    Tick origin{},base{},until{},sent{};
    bool playing{},silent{};
    ~Preview(){stop();}
    void closeAudio(){
        if(wave){
            waveOutReset(wave);
            for(auto& p:queue)waveOutUnprepareHeader(wave,&p.header,sizeof p.header);
            waveOutClose(wave);
            wave=nullptr;
        }
        queue.clear();audio.reset();
    }
    void stop(){playing=false;closeAudio();}
    void open(const wstring& file){
        stop();
        auto stream=std::make_unique<Video>(file);
        if(!stream->next())fail(tr(L"此视频里没有可用画面。"));
        video=std::move(stream);
    }
    void refill(){
        if(!wave || !audio)return;
        while(!queue.empty() && (queue.front().header.dwFlags&WHDR_DONE)){
            if(waveOutUnprepareHeader(wave,&queue.front().header,sizeof(WAVEHDR))!=MMSYSERR_NOERROR)return;
            queue.pop_front();
        }
        Tick length=(until-base)*48000/second;
        while(queue.size()<5 && sent<length){
            int n=int(std::min<Tick>(2400,length-sent));
            queue.emplace_back();
            auto& p=queue.back();
            audio->pull(p.pcm.data(),n);
            auto& h=p.header;
            h.lpData=reinterpret_cast<LPSTR>(p.pcm.data());
            h.dwBufferLength=DWORD(n)*4;
            if(waveOutPrepareHeader(wave,&h,sizeof h)!=MMSYSERR_NOERROR ||
               waveOutWrite(wave,&h,sizeof h)!=MMSYSERR_NOERROR){closeAudio();silent=true;break;}
            sent+=n;
        }
    }
    void play(const wstring& file,Tick t,Tick end,bool mute){
        stop();base=t;until=end;sent=0;silent=false;
        video->seek(t);
        if(video->info.audio && !mute){
            try{
                audio=std::make_unique<Audio>(file,t);
                WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,48000,48000*4,4,16,0};
                if(waveOutOpen(&wave,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR){
                    wave=nullptr;silent=true;audio.reset();
                }else refill();
            }catch(...){closeAudio();silent=true;}
        }
        origin=now();playing=true;
    }
    Tick update(){
        Tick time=std::min(until,base+now()-origin);
        if(time>=until){stop();return until;}
        if(audio)refill();
        for(int i=0;i<8 && video->pts+video->duration<=time;++i){
            if(!video->next()){stop();return until;}
        }
        return time;
    }
};
}
