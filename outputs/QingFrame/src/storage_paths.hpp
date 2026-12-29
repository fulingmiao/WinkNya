#pragma once
// One disk layout for both recording engines. Keep this header free of the
// modern capture stack when the process is built for Windows 7.
#ifdef WINKNYA_COMPAT
#include "compat.hpp"
#else
#include "base.hpp"
#endif
#include <filesystem>
#include <optional>

namespace winknya::filing {
namespace fs=std::filesystem;
using std::wstring;
using std::to_wstring;
using i18n::tr;
#ifdef WINKNYA_COMPAT
using classic::fail;
#else
using qf::fail;
#endif
// Stable category names are part of the on-disk format. Only localize the
// label after parsing a known recording, never the subject or the actual path.
inline constexpr const wchar_t* modes[]={
    L"全屏录制",L"窗口录制",L"区域录制",L"白板录制",L"白板与屏幕",
    L"全屏截图",L"窗口截图",L"区域截图",L"白板截图"
};
// Leave space for .mp4.qfz.<ticks>.tmp, hidden working files and collisions.
inline constexpr size_t pathBudget=222;
inline bool category(const wstring& s) {
    return std::find(std::begin(modes),std::end(modes),s)!=std::end(modes);
}
inline bool day(const wstring& s) {
    return s.size()==10 && s[4]==L'-' && s[7]==L'-' &&
           s.find_first_not_of(L"0123456789-")==wstring::npos && std::count(s.begin(),s.end(),L'-')==2;
}

inline wstring safeSubject(const wstring& source,size_t limit=42) {
    wstring out;
    bool gap=false;
    for(size_t i=0;i<source.size() && out.size()<limit;i++){
        auto c=source[i];
        if(c<=32 || c==127 || c==0x3000 || c==0x00a0 || (c>=0x2028 && c<=0x202e) ||
           (c>=0x2066 && c<=0x2069) || c==0x200e || c==0x200f || wcschr(L"<>:\"/\\|?*",c)){
            gap=!out.empty();continue;
        }
        if(c==L'.' && out.empty())continue;
        if(IS_LOW_SURROGATE(c))continue;
        if(IS_HIGH_SURROGATE(c) && (i+1>=source.size() || !IS_LOW_SURROGATE(source[i+1])))continue;
        size_t count=IS_HIGH_SURROGATE(c)?2:1;
        if(out.size()+size_t(gap)+count>limit)break;
        if(gap)out+=L' ';
        out+=c;gap=false;
        if(count==2)out+=source[++i];
    }
    while(!out.empty() && (out.back()==L' ' || out.back()==L'.'))out.pop_back();
    auto device=out.substr(0,out.find(L'.'));
    while(!device.empty() && device.back()==L' ')device.pop_back();
    for(auto& c:device)if(c>=L'a' && c<=L'z')c-=32;
    if(device==L"CON" || device==L"PRN" || device==L"AUX" || device==L"NUL" ||
       device==L"CONIN$" || device==L"CONOUT$" || device==L"CLOCK$" ||
       (device.size()==4 && (device.starts_with(L"COM") || device.starts_with(L"LPT")) &&
        wcschr(L"0123456789¹²³",device[3]))){
        if(out.size()==limit)return safeSubject(L"_"+out,limit);
        out.insert(out.begin(),L'_');
    }
    return out;
}
inline fs::path pendingName(const fs::path& p) {
    return p.parent_path()/(L"."+p.stem().wstring()+L".partial"+p.extension().wstring());
}

struct Parts {
    wstring stamp,date,mode,subject,extra;
    wstring stem() const {
        return stamp+(mode.empty()?L"":L"_"+mode)+(subject.empty()?L"":L"_"+subject)+extra;
    }
    fs::path path(const fs::path& root,const wstring& ext) const {
        auto dir=root;
        if(!mode.empty()){
            dir/=mode;
            if(!subject.empty())dir/=subject;
            dir/=date;
        }
        return dir/(stem()+ext);
    }
};
inline Parts timestamp(SYSTEMTIME t={}) {
    if(!t.wYear)GetLocalTime(&t);
    wchar_t stamp[48]{},date[16]{};
    swprintf_s(stamp,L"WinkNya_%04d%02d%02d_%02d%02d%02d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
    swprintf_s(date,L"%04d-%02d-%02d",t.wYear,t.wMonth,t.wDay);
    return {stamp,date,{},{},{}};
}
inline std::optional<Parts> parse(const fs::path& file) {
    auto parent=file.parent_path();
    Parts p;
    p.date=parent.filename().wstring();
    if(!day(p.date))return {};
    auto stem=file.stem().wstring();
    if(!stem.starts_with(L"WinkNya_") && !stem.starts_with(L"Frayvu_"))return {};
    const auto start=stem.find(L'_')+1;
    if(stem.size()<start+17 || stem[start+8]!=L'_' ||
       stem.substr(start+9,6).find_first_not_of(L"0123456789")!=wstring::npos ||
       stem.substr(start,8)!=p.date.substr(0,4)+p.date.substr(5,2)+p.date.substr(8))return {};
    p.stamp=stem.substr(0,start+15);
    auto level=parent.parent_path();
    // Try the longer layout first. The subject can equal the name of its category.
    for(bool withSubject:{true,false}){
        p.mode=(withSubject?level.parent_path():level).filename().wstring();
        if(!category(p.mode))continue;
        p.subject=withSubject?level.filename().wstring():L"";
        if(withSubject && (p.subject.empty() || safeSubject(p.subject)!=p.subject))continue;
        auto base=p.stem();
        if(stem.starts_with(base) && (stem.size()==base.size() || stem[base.size()]==L'_')){
            p.extra=stem.substr(base.size());
            return p;
        }
    }
    return {};
}
inline bool usableChild(const fs::path& path) {
    // Do not redirect recordings through an existing junction within a category.
    if(!CreateDirectoryW(path.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    DWORD flags=GetFileAttributesW(path.c_str());
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY) && !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline fs::path available(const fs::path& folder,Parts p,const wstring& ext) {
    // A later _镜头_240帧 export must still fit in the same subject directory.
    // Up to five additional characters belong to a simultaneous recording's index.
    const size_t reserve=13-std::min<size_t>(13,p.extra.size());
    auto length=p.path(folder,ext).native().size()+reserve;
    if(length>pathBudget && !p.subject.empty()){
        size_t excess=(length-pathBudget+1)/2;
        p.subject=excess>=p.subject.size()?L"":safeSubject(p.subject,p.subject.size()-excess);
    }
    if(p.path(folder,ext).native().size()+reserve>pathBudget){
        p.subject.clear();p.mode.clear();
    }
    if(p.path(folder,ext).native().size()>pathBudget)
        fail(tr(L"保存路径太长，请在设置中选择较短的保存位置。"));
    fs::create_directories(folder);
    if(!p.mode.empty()){
        auto dir=folder;
        for(auto& component:{p.mode,p.subject,p.date}){
            if(component.empty())continue;
            dir/=component;
            if(!usableChild(dir)){
                // A conflicting file or an unsafe subdirectory must not prevent
                // recording. Use the selected root without crossing the link.
                p.mode.clear();p.subject.clear();break;
            }
        }
    }
    auto name=p.path(folder,ext);
    for(int i=0;i<10000;i++){
        auto file=i?name.parent_path()/(name.stem().wstring()+L"_"+to_wstring(i)+ext):name;
        if(!fs::exists(file) && !fs::exists(pendingName(file)) &&
           (ext!=L".mp4" || !fs::exists(fs::path(file.wstring()+L".qfz"))))return file;
    }
    fail(tr(L"无法生成唯一文件名。"));
}

inline fs::path recording(const fs::path& folder,int storage,const wstring& mode,
                          const wstring& topic,const wstring& subject,const wstring& ext=L".mp4") {
    auto p=timestamp();
    if(storage!=2)p.mode=mode;
    if(storage==0){
        p.subject=safeSubject(topic);
        if(p.subject.empty())p.subject=safeSubject(subject);
    }
    return available(folder,p,ext);
}

inline fs::path derived(const fs::path& folder,int storage,const fs::path& input,
                        const wstring& suffix,const wstring& ext) {
    auto source=parse(input);
    auto p=source && storage!=2?*source:timestamp();
    if(storage==1)p.subject.clear();
    // Keep the original time and grouping, even after midnight. Do not grow
    // the filename indefinitely when a copy is edited or converted again.
    wstring sequence;
    if(p.extra.starts_with(L"_")){
        size_t end=p.extra.find(L'_',1);
        auto number=p.extra.substr(1,end==wstring::npos?end:end-1);
        if(!number.empty() && number.size()<=4 && number.find_first_not_of(L"0123456789")==wstring::npos)
            sequence=L"_"+number;
    }
    p.extra=sequence+suffix;
    return available(folder,p,ext);
}
} // namespace winknya::filing
