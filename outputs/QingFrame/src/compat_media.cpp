#include "compat.hpp"
#include <cstring>

namespace classic {
const frmedia::Api& api(){
    static const auto table=[](){
        auto dll=localLibrary(L"WinkNyaMedia.dll");
        auto get=dll?std::bit_cast<frmedia::GetApi>(GetProcAddress(dll,"WinkNyaMedia")):nullptr;
        auto p=get?get(frmedia::abi):nullptr;
        if(!p)fail(tr(L"视频组件与当前版本不匹配，请重新安装。"));
        return p;
    }();
    return *table;
}
void check(int code){
    if(code>=0)return;
    char reason[256]{};
    api().error(code,reason,sizeof reason);
    wchar_t details[256]{};
    MultiByteToWideChar(CP_UTF8,0,reason,-1,details,int(std::size(details)));
    throw wstring(tr(L"操作未完成"))+L"\n"+details;
}
Video::Video(const wstring& path){
    check(api().input(path.c_str(),&info,&stream));
    try{image=Frame(info.width,info.height);}
    catch(...){api().close(stream);throw;}
}
Video::~Video(){if(stream)api().close(stream);}
bool Video::next(){
    int r=api().read(stream,image.data(),image.bytes(),&pts,&duration);check(r);
    if(r && (pts<-second*60 || pts>second*3600*72 || duration<=0))
        fail(tr(L"读取原片失败，请检查视频文件。"));
    return r>0;
}
void Video::seek(Tick t){
    check(api().seek(stream,t));
    do{
        if(!next())fail(tr(L"此视频里没有可用画面。"));
    }while(pts+duration<=t && pts+duration<info.duration-1);
}
Audio::Audio(const wstring& path,Tick from){
    if(api().openAudio(path.c_str(),from,&stream)<0)
        fail(tr(L"无法打开原片的音轨，已取消导出。"));
}
Audio::~Audio(){if(stream)api().closeAudio(stream);}
void Audio::pull(int16_t* dst,int n){
    if(api().pullAudio(stream,dst,n)<0)fail(tr(L"原片的音轨无法读取，已取消导出。"));
}

Output::Output(const wstring& path,int width,int height,int fps,bool audioOn,bool recording,int codec)
    :finalPath(path),w(width),h(height){
    if((w|h)&1 || w<32 || h<32 || w>4096 || h>4096 || int64_t(w)*h>4096LL*2160 ||
       fps<1 || fps>240)fail(tr(L"无效的视频画面尺寸。"));
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)ioError();
    nv12.resize(size_t(w)*h*3/2);
    frmedia::Format opt{};
    opt.width=w;opt.height=h;opt.fps=fps;opt.codec=codec;
    opt.bitrate=std::clamp(int(w*h*std::min(fps,90)*(codec==frmedia::H264?.24:.18)),650000,48000000);
    opt.path=frmedia::Software;opt.recording=recording;opt.quality=1;
    opt.audio=audioOn?frmedia::PCM:frmedia::Silent;
    opt.rate=48000;opt.channels=2;
    // Reserve an unused name in the destination directory. Publish by rename
    // without replace, after the muxer has written its trailer and closed.
    temp=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(now())+L".part";
    auto handle=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)ioError();
    CloseHandle(handle);
    try{check(api().output(temp.c_str(),&opt,&writer));}
    catch(...){DeleteFileW(temp.c_str());throw;}
}
Output::~Output(){
    if(writer)api().release(writer);
    if(!temp.empty())DeleteFileW(temp.c_str());
}
void Output::finish(){
    check(api().finish(writer));
    api().release(writer);writer=nullptr;
    if(!MoveFileW(temp.c_str(),finalPath.c_str()))ioError();
    temp.clear();
}
void Output::audio(const int16_t* samples,int n,Tick pts){
    check(api().sound(writer,reinterpret_cast<const uint8_t*>(samples),n*4,pts,n*second/48000));
}
static inline int red(uint32_t p){return (p>>16)&255;}
static inline int green(uint32_t p){return (p>>8)&255;}
static inline int blue(uint32_t p){return p&255;}
static inline int luma(uint32_t p){return (54*red(p)+183*green(p)+19*blue(p)+128)>>8;}
void Output::video(const Frame& frame,Tick pts,Tick duration){
    if(frame.w!=w || frame.h!=h)fail(tr(L"视频的画面尺寸已改变。"));
    auto y=nv12.data(),uv=y+w*h;
    // Limited-range BT.709. Average chroma over the full 2x2 footprint.
    for(int j=0;j<h;j+=2)for(int i=0;i<w;i+=2){
        int pos=j*w+i,r=0,g=0,b=0;
        for(int dy=0;dy<=1;dy++)for(int dx=0;dx<=1;dx++){
            int k=pos+dy*w+dx;
            uint32_t p=frame.pixels[k];
            int rr=red(p),gg=green(p),bb=blue(p);
            r+=rr;g+=gg;b+=bb;
            y[k]=uint8_t(16+((47*rr+157*gg+16*bb+128)>>8));
        }
        int k=j/2*w+i;
        uv[k]=uint8_t(128+((-26*r-87*g+113*b+512)>>10));
        uv[k+1]=uint8_t(128+((113*r-103*g-10*b+512)>>10));
    }
    check(api().video(writer,nv12.data(),int(nv12.size()),pts,duration));
}

static constexpr int tile=16;
void Flow::match(const Frame& prev,const Frame& next){
    w=prev.w;h=prev.h;
    if(w!=next.w || h!=next.h)fail(tr(L"视频的画面尺寸已改变。"));
    identical=prev.pixels==next.pixels;
    cut=false;
    if(identical)return;
    nx=(w+tile-1)/tile;ny=(h+tile-1)/tile;
    a.resize(size_t(w)*h);b.resize(a.size());field.resize(size_t(nx)*ny);
    unsigned long long total=0;
    for(size_t i=0;i<a.size();++i){
        a[i]=uint8_t(luma(prev.pixels[i]));b[i]=uint8_t(luma(next.pixels[i]));
        total+=std::abs(int(a[i])-b[i]);
    }
    if(total>uint64_t(a.size())*96){cut=true;return;}
    // Symmetric search locates the block in the interpolated picture. Coarse
    // candidates cover camera pans; immediate neighbours carry thin contours.
    int uncertain=0;
    for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        const int cx=std::min(i*tile+8,w-1),cy=std::min(j*tile+8,h-1);
        auto cost=[&](int dx,int dy,int step){
            int ax=dx/2,ay=dy/2,bx=dx-ax,by=dy-ay;
            int x0=std::max({cx-10,ax,-bx}),y0=std::max({cy-10,ay,-by});
            int x1=std::min({cx+10,w+ax,w-bx}),y1=std::min({cy+10,h+ay,h-by});
            if(x1-x0<8 || y1-y0<8)return 10000;
            int sum=0,n=0;
            for(int y=y0;y<y1;y+=step){
                int l=(y-ay)*w-ax,r=(y+by)*w+bx;
                for(int x=x0;x<x1;x+=step){
                    sum+=std::abs(int(a[l+x])-b[r+x]);++n;
                }
            }
            return (sum*16+n/2)/n+std::abs(dx)+std::abs(dy);
        };
        int k=j*nx+i,base=cost(0,0,2);
        Motion best{0,0,base,base};
        if(base>36){
            auto test=[&](int x,int y,int step){
                if(std::abs(x)>80 || std::abs(y)>64)return;
                int c=cost(x,y,step);
                if(c<best.cost)best={x,y,c,base};
            };
            for(int y=-32;y<=32;y+=8)for(int x=-48;x<=48;x+=8)test(x,y,4);
            for(int o:{i?k-1:-1,j?k-nx:-1}){
                if(o>=0)test(field[o].x,field[o].y,4);
            }
            best.cost=cost(best.x,best.y,2);
            test(0,0,2);
            for(int step:{4,2,1}){
                int px=best.x,py=best.y;
                for(int y=py-step;y<=py+step;y+=step)
                    for(int x=px-step;x<=px+step;x+=step)test(x,y,2);
            }
            // Half-resolution sampling can slip by a pixel on narrow vertical
            // strokes. Check the final horizontal and vertical offsets densely.
            int px=best.x,py=best.y;
            best.cost=cost(px,py,1);
            for(int delta:{-2,-1,1,2})test(px+delta,py,1);
            for(int delta:{-2,-1,1,2})test(best.x,py+delta,1);
            if(best.cost>base*9/10)best={0,0,base,base};
        }
        field[k]=best;
        if(best.cost>410)++uncertain;
    }
    cut=uncertain*5>nx*ny*3 && total>uint64_t(a.size())*30;
}
static inline uint32_t blend(uint32_t a,uint32_t b,int p){
    unsigned q=256-p;
    return 0xff000000u|((((a&0xff00ff)*q+(b&0xff00ff)*p+0x800080)>>8)&0xff00ff)
        |((((a&0xff00)*q+(b&0xff00)*p+0x8000)>>8)&0xff00);
}
static inline int distance(uint32_t a,uint32_t b){
    return std::max({std::abs(red(a)-red(b)),std::abs(green(a)-green(b)),std::abs(blue(a)-blue(b))});
}
void Flow::render(const Frame& prev,const Frame& next,double phase,Frame& out)const{
    if(identical || cut || phase<=0 || phase>=1){out=phase<1?prev:next;return;}
    if(out.w!=w || out.h!=h)out=Frame(w,h);
    int p=std::clamp(int(phase*256+.5),0,256);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        int idx=y*w+x;
        uint32_t start=prev.pixels[idx],end=next.pixels[idx];
        auto &dst=out.pixels[idx];
        const Motion& best=field[(y/tile)*nx+x/tile];
        if(best.base<24 && distance(start,end)<6){dst=start;continue;}
        // Refine disagreements using adjacent tiles, rather than extending a
        // foreground vector across an occlusion or clamping outside the image.
        int winning=100000;
        uint32_t l=start,r=end;
        auto consider=[&](const Motion& m,int extra){
            int ax=(m.x*p+128)>>8,ay=(m.y*p+128)>>8;
            int sx=x-ax,sy=y-ay,ex=sx+m.x,ey=sy+m.y;
            if(unsigned(sx)>=unsigned(w)||unsigned(ex)>=unsigned(w)||
               unsigned(sy)>=unsigned(h)||unsigned(ey)>=unsigned(h))return;
            auto av=prev.pixels[sy*w+sx],bv=next.pixels[ey*w+ex];
            int penalty=distance(av,bv)*3+std::min(m.cost/10,70)+extra;
            if(penalty<winning){winning=penalty;l=av;r=bv;}
        };
        consider(best,0);
        if(winning>=52 || best.base>200){
            int gx=x/tile,gy=y/tile;
            int hx=gx+(x%tile<8?-1:1),hy=gy+(y%tile<8?-1:1);
            if(hx>=0 && hx<nx)consider(field[gy*nx+hx],8);
            if(hy>=0 && hy<ny)consider(field[hy*nx+gx],8);
            if(distance(start,end)<8 && winning>=60){dst=start;continue;}
        }
        int d=distance(l,r);
        if(winning>=100000)dst=p<128?start:end;
        else if(d>52)dst=p<128?l:r;
        else dst=blend(l,r,p);
    }
}

static void zoomFrame(const Frame& input,float zoom,Frame& result){
    if(result.w!=input.w || result.h!=input.h)result=Frame(input.w,input.h);
    // Fixed centre crop, bilinear resampling. Never modify the decoded frame.
    const int w=input.w,h=input.h;
    for(int y=0;y<h;++y){
        float v=(y-(h-1)*.5f)/zoom+(h-1)*.5f;
        int j=std::clamp(int(v),0,h-2);
        for(int x=0;x<w;++x){
            float u=(x-(w-1)*.5f)/zoom+(w-1)*.5f;
            int i=std::clamp(int(u),0,w-2),p=int((u-i)*256);
            const auto src=input.pixels.data()+j*w+i;
            result.pixels[y*w+x]=blend(blend(src[0],src[1],p),blend(src[w],src[w+1],p),int((v-j)*256));
        }
    }
}

void exportClip(const Edit& edit,const wstring& path,Task& job){
    Video src(edit.file);
    Tick first=edit.from,last=std::min(edit.until,src.info.duration),length=last-first;
    if(first<0 || length<second/100 || edit.fps<0 || edit.fps>240 ||
       !(edit.zoom>=1 && edit.zoom<=4))fail(tr(L"片段太短，无法裁剪"));
    src.seek(first);
    std::unique_ptr<Audio> track;
    if(!edit.mute && src.info.audio)track=std::make_unique<Audio>(edit.file,first);
    int fps=edit.fps?edit.fps:std::clamp(int(src.info.fps+.5),1,240);
    Output dst(path,src.info.width,src.info.height,fps,track!=nullptr,false,edit.codec);
    Frame left,middle,scaled;
    Flow motion;
    Tick audioIndex=0,no=0;
    job.started=true;
    Tick at=first;
    while(!job.cancel && at<last){
        Tick prev=src.pts;
        std::swap(left,src.image);
        if(src.image.w==0)src.image=Frame(left.w,left.h);
        bool more=src.next();
        if(more && src.pts<=prev)fail(tr(L"读取原片失败，请检查视频文件。"));
        Tick end=more?std::min(src.pts,last):last;
        bool matched=false;
        while(at<end && !job.cancel){
            while(job.paused && !job.cancel)Sleep(15);
            if(job.cancel)return;
            Tick after=edit.fps?std::min(first+(no+1)*second/fps,last):end;
            if(after<=at)fail(tr(L"读取原片失败，请检查视频文件。"));
            const Frame* source=&left;
            if(more && edit.fps && at>prev+1000 && src.pts-at>1000 && src.pts-prev<second/3){
                if(!matched){motion.match(left,src.image);matched=true;}
                motion.render(left,src.image,double(at-prev)/double(src.pts-prev),middle);
                source=&middle;
                if(!motion.cut && !motion.identical)++job.generated;
            }else if(more && src.pts-at<=1000)source=&src.image;
            if(edit.zoom>1.001f){zoomFrame(*source,edit.zoom,scaled);source=&scaled;}
            dst.video(*source,at-first,after-at);
            if(track){
                Tick target=((after-first)*48000+second/2)/second;
                int16_t chunk[4096];
                while(audioIndex<target && !job.cancel){
                    int n=int(std::min<Tick>(2048,target-audioIndex));
                    track->pull(chunk,n);
                    dst.audio(chunk,n,audioIndex*second/48000);audioIndex+=n;
                }
            }
            ++no;++job.frames;
            at=after;job.elapsed=at-first;job.progress=int((at-first)*99/length);
        }
        if(!more)break;
    }
    if(!job.cancel){
        dst.finish();job.result=path;job.progress=100;
    }
}
} // namespace classic
