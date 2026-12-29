// SPDX-License-Identifier: LGPL-2.1-or-later
// Included by media.cpp in namespace frmedia. Read a bounded block at a time,
// so an export of a long recording never needs the entire soundtrack in RAM.
struct AudioReader {
    File file;
    Packet packet;
    Process audio;
    AVFormatContext* fmt{};
    SwrContext* converter{};
    std::vector<int16_t> block;
    int sourceRate{},sourceChannels{},sourceFormat{-1},count{};
    int64_t cursor{},origin{},first{},following{};
    bool draining{},eof{},haveTime{};
    static constexpr AVRational samples{1,48000};
    ~AudioReader(){swr_free(&converter);avformat_close_input(&fmt);}
    void open(const wchar_t* path,int64_t offset) {
        need(offset>=0 && offset<=72LL*3600*clockBase.den);
        openLocal(file,fmt,path);
        const int vi=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0);
        check(vi);
        const int ai=av_find_best_stream(fmt,AVMEDIA_TYPE_AUDIO,-1,vi,nullptr,0);
        check(ai);
        auto video=fmt->streams[vi];
        if(video->start_time!=AV_NOPTS_VALUE)
            origin=av_rescale_q(video->start_time,video->time_base,samples);
        need(origin>=-48000LL*3600*1000 && origin<=48000LL*3600*1000,AVERROR_INVALIDDATA);
        auto s=audio.stream=fmt->streams[ai];
        auto params=s->codecpar;
        need(params->codec_id==AV_CODEC_ID_AAC || params->codec_id==AV_CODEC_ID_MP3,AVERROR_DECODER_NOT_FOUND);
        auto decoder=avcodec_find_decoder(params->codec_id);
        need(decoder!=nullptr,AVERROR_DECODER_NOT_FOUND);
        auto ctx=audio.ctx=allocated(avcodec_alloc_context3(decoder));
        check(avcodec_parameters_to_context(ctx,params));
        ctx->pkt_timebase=s->time_base;
        check(avcodec_open2(ctx,decoder,nullptr));
        cursor=av_rescale_q(offset,clockBase,samples);
        // Give the decoder and resampler a little history before the edit.
        if(cursor>48000){
            int64_t pos=av_rescale_q(cursor-24000+origin,samples,s->time_base);
            if(s->start_time==AV_NOPTS_VALUE || pos>s->start_time)
                check(av_seek_frame(fmt,ai,pos,AVSEEK_FLAG_BACKWARD));
        }
    }
    void convert(AVFrame* f) {
        if(!converter){
            need(f && f->sample_rate>=7350 && f->sample_rate<=192000 &&
                f->ch_layout.nb_channels>0 && f->ch_layout.nb_channels<=8,AVERROR_INVALIDDATA);
            sourceRate=f->sample_rate;sourceChannels=f->ch_layout.nb_channels;sourceFormat=f->format;
            AVChannelLayout layout=AV_CHANNEL_LAYOUT_STEREO;
            check(swr_alloc_set_opts2(&converter,&layout,AV_SAMPLE_FMT_S16,48000,
                     &f->ch_layout,AVSampleFormat(f->format),sourceRate,0,nullptr));
            check(swr_init(converter));
        }
        int n=0;
        first=following;
        if(f){
            need(f->sample_rate==sourceRate && f->format==sourceFormat &&
                f->ch_layout.nb_channels==sourceChannels && f->nb_samples>0 &&
                f->nb_samples<=65536,AVERROR_INVALIDDATA);
            n=f->nb_samples;
            auto time=f->best_effort_timestamp;
            if(time==AV_NOPTS_VALUE)time=f->pts;
            if(time!=AV_NOPTS_VALUE){
                auto at=av_rescale_q(time,audio.stream->time_base,samples);
                need(at>=-48000LL*3600*1000 && at<=48000LL*3600*1000,AVERROR_INVALIDDATA);
                at-=origin+swr_get_delay(converter,48000);
                if(!haveTime || std::abs(at-following)>2)first=at;
            }
        }
        int capacity=swr_get_out_samples(converter,n);
        check(capacity);need(capacity<=524288);
        block.resize(size_t(capacity)*2);
        auto out=reinterpret_cast<uint8_t*>(block.data());
        count=swr_convert(converter,&out,capacity,f?f->extended_data:nullptr,n);
        check(count);
        following=first+count;haveTime=true;
    }
    bool next(){
        auto f=audio.frame;
        for(;;){
            int r=avcodec_receive_frame(audio.ctx,f);
            if(!r){
                convert(f);
                av_frame_unref(f);
                if(count)return true;
                continue;
            }
            if(r==AVERROR_EOF){
                if(converter){convert(nullptr);if(count)return true;}
                eof=true;return false;
            }
            if(r!=AVERROR(EAGAIN) || draining)check(r);
            auto p=packet.p;
            do {
                av_packet_unref(p);
                r=av_read_frame(fmt,p);
            }while(r>=0 && p->stream_index!=audio.stream->index);
            if(r==AVERROR_EOF){
                check(file.io->error);
                draining=true;
                check(avcodec_send_packet(audio.ctx,nullptr));
            }else{
                check(r);
                check(avcodec_send_packet(audio.ctx,p));
                av_packet_unref(p);
            }
        }
    }
    int pull(int16_t* dst,int frames){
        need(dst && frames>0 && frames<=48000);
        int copied=0;
        std::fill_n(dst,frames*2,int16_t{});
        while(copied<frames && !eof){
            if(!count || cursor>=first+count){
                if(!next())break;
                continue;
            }
            int n=frames-copied;
            if(cursor<first)n=int(std::min<int64_t>(n,first-cursor));
            else {
                int offset=int(cursor-first);
                n=std::min(n,count-offset);
                std::copy_n(block.data()+offset*2,n*2,dst+copied*2);
            }
            cursor+=n;copied+=n;
        }
        cursor+=frames-copied;
        return copied;
    }
};
