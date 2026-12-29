#pragma once
// Deliberately free of WinRT, Media Foundation, Direct3D and modern shell APIs.
#include "entry.hpp"
#include "../codecs/api.hpp"
#include "../../FrayvuLive/src/language.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace classic {
namespace lang=winknya::i18n;
using lang::tr;
using std::wstring;
using std::vector;
using Tick=int64_t;
constexpr Tick second=10000000;
inline Tick now(){
    static const Tick hz=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}();
    LARGE_INTEGER t{};QueryPerformanceCounter(&t);
    return (t.QuadPart/hz)*second+(t.QuadPart%hz)*second/hz;
}
[[noreturn]] inline void fail(const wchar_t* reason){throw wstring(reason);}
inline wstring error(){
    try{throw;}
    catch(const wstring& msg){return msg;}
    catch(const std::bad_alloc&){return tr(L"可用内存不足。请关闭部分应用后重试。");}
    catch(...){return tr(L"操作未能完成，请重试。");}
}
inline void ioError(){fail(tr(L"无法读写文件，请检查保存位置和磁盘空间。"));}
inline wstring besideExe(const wchar_t* leaf){
    wstring path(32768,0);
    DWORD len=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
    if(!len || len>=path.size())ioError();
    path.resize(len);path.resize(path.find_last_of(L'\\')+1);
    return path+leaf;
}
// An absolute path and the system directory are sufficient for our own DLLs.
// Unpatched Win7 lacks the search flags introduced with KB2533623.
inline HMODULE localLibrary(const wchar_t* leaf){
    auto path=besideExe(leaf);
    if(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"SetDefaultDllDirectories"))
        return LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetDllDirectoryW(L"");
    return LoadLibraryW(path.c_str());
}
struct Frame {
    int w{},h{};
    vector<uint32_t> pixels; // top down BGRX
    Frame()=default;
    Frame(int width,int height,uint32_t color=0):w(width),h(height){
        if(w<=0 || h<=0 || int64_t(w)*h>4096LL*2304)fail(tr(L"无效的视频画面尺寸。"));
        pixels.resize(size_t(w)*h,color);
    }
    uint8_t* data(){return reinterpret_cast<uint8_t*>(pixels.data());}
    int bytes()const{return int(pixels.size()*4);}
    void* address(){return pixels.data();}
};
struct Canvas {
    // A recording sees only the committed canvas, never an occluding window.
    mutable std::mutex lock;
    std::shared_ptr<const Frame> current;
    std::shared_ptr<const Frame> read()const{
        std::lock_guard hold(lock);return current;
    }
    void publish(std::shared_ptr<const Frame> image){
        std::lock_guard hold(lock);current=std::move(image);
    }
};
struct Capture {
    RECT rect{};
    int fps{30},height{720};
    int codec{frmedia::H264};
    bool desktopAudio{},mic{},cursor{true};
    const Canvas* board{};
#ifdef QF_TEST
    HDC fixture{};
#endif
};
struct Edit {
    wstring file;
    Tick from{},until{};
    int fps{}; // zero keeps the original timing
    bool mute{};
    float zoom{1.f};
    int codec{frmedia::H264};
};
struct Task {
    std::atomic<bool> cancel{},paused{},done{},started{},lostAudio{};
    std::atomic<int> progress{};
    std::atomic<Tick> elapsed{};
    std::atomic<int> frames{},generated{};
    std::thread worker;
    wstring result,failure;
    ~Task(){cancel=true;join();}
    void join(){if(worker.joinable())worker.join();}
    template<class Fn> void launch(Fn fn) {
        worker=std::thread([this,work=std::move(fn)](){
            try{work(*this);}catch(...){failure=error();}
            done=true;
        });
    }
};
const frmedia::Api& api();
void check(int status);
struct Video {
    frmedia::Reader* stream{};
    frmedia::Info info{};
    Tick pts{},duration{};
    Frame image;
    explicit Video(const wstring& path);
    ~Video();
    Video(const Video&)=delete;
    Video& operator=(const Video&)=delete;
    bool next();
    void seek(Tick time);
};
struct Audio {
    frmedia::AudioReader* stream{};
    Audio(const wstring& path,Tick from);
    Audio(const Audio&)=delete;
    ~Audio();
    void pull(int16_t* dst,int n);
};
struct Output {
    frmedia::Writer* writer{};
    vector<uint8_t> nv12;
    wstring temp,finalPath;
    int w{},h{};
    Output(const wstring& path,int width,int height,int fps,bool audio,bool recording,int codec);
    Output(const Output&)=delete;
    ~Output();
    void video(const Frame& frame,Tick pts,Tick duration);
    void audio(const int16_t* samples,int n,Tick pts);
    void finish();
};
struct Flow {
    struct Motion {int x{},y{},cost{},base{};};
    vector<Motion> field;
    vector<uint8_t> a,b;
    int w{},h{},nx{},ny{};
    bool cut{},identical{};
    void match(const Frame& prev,const Frame& next);
    void render(const Frame& prev,const Frame& next,double phase,Frame& out)const;
};
void exportClip(const Edit& edit,const wstring& path,Task& task);
void record(const Capture& settings,const wstring& path,Task& task);
bool audioAvailable(bool input);
int run(HINSTANCE instance,int show,const wstring& path);
}
