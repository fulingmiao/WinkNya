#include "storage_paths.hpp"

namespace qf {
namespace {
using winknya::filing::Parts;
using winknya::filing::modes;
using winknya::filing::category;
using winknya::filing::day;
using winknya::filing::timestamp;
using winknya::filing::parse;
using winknya::filing::available;
wstring modeOf(const Target& t,BoardSession board,bool png) {
    if(board!=BoardSession::Off)return modes[png?8:board==BoardSession::WithScreen?4:3];
    return modes[(png?5:0)+(t.mode==Mode::Area?2:t.mode==Mode::Window?1:0)];
}
wstring screenApp(RECT area) {
    // Prefer the top substantial application covering the centre of the captured
    // rectangle. No window or page title is needed for desktop/region recordings.
    struct Search {RECT area;DWORD pid;};
    Search result{area,0};
    EnumWindows([](HWND h,LPARAM data)->BOOL{
        auto& s=*reinterpret_cast<Search*>(data);
        DWORD pid=0,cloaked=0;
        if(!IsWindowVisible(h) || IsIconic(h) || h==GetShellWindow() ||
           !GetWindowThreadProcessId(h,&pid) || pid==GetCurrentProcessId() ||
           (GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TOOLWINDOW) ||
           (SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof cloaked)) && cloaked))return TRUE;
        RECT r{},overlap{};
        const auto& a=s.area;
        if(!GetWindowRect(h,&r) || !IntersectRect(&overlap,&a,&r) ||
           !PtInRect(&overlap,{a.left+width(a)/2,a.top+height(a)/2}) ||
           int64_t(width(overlap))*height(overlap)*2<int64_t(width(a))*height(a))return TRUE;
        s.pid=pid;
        return FALSE;
    },reinterpret_cast<LPARAM>(&result));
    if(!result.pid)return {};
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,result.pid);
    if(!process)return {};
    wchar_t exe[2048]{};
    DWORD n=DWORD(std::size(exe));
    bool ok=QueryFullProcessImageNameW(process,0,exe,&n)!=FALSE;
    CloseHandle(process);
    return ok?fs::path(exe).stem().wstring():wstring{};
}
wstring subjectOf(const Options& o,const Target& t,BoardSession board) {
    if(o.storage!=0)return {};
    auto topic=safeSubject(o.topic);
    if(!topic.empty())return topic;
    if(board!=BoardSession::Off) {
        auto name=safeSubject(t.handout);
        return name.empty()?L"自由书写":name;
    }
    if(t.mode==Mode::Window){
        auto title=safeSubject(t.title);
        return title.empty()?L"未命名窗口":title;
    }
    auto name=safeSubject(screenApp(t.mode==Mode::Area?t.area:t.screen));
    if(!name.empty())return name;
    auto device=safeSubject(t.title);
    if(device.empty())device=L"桌面";
    if(t.mode==Mode::Area)device+=L" "+to_wstring(width(t.area))+L"×"+to_wstring(height(t.area));
    return device;
}
Parts captureParts(const Options& o,const Target& t,BoardSession board,bool png,SYSTEMTIME time={}) {
    auto parts=timestamp(time);
    if(o.storage!=2)parts.mode=modeOf(t,board,png);
    parts.subject=subjectOf(o,t,board);
    return parts;
}
}
wstring safeSubject(const wstring& source,size_t limit) {
    return winknya::filing::safeSubject(source,limit);
}
fs::path pendingName(const fs::path& p) {
    return winknya::filing::pendingName(p);
}
fs::path newName(const fs::path& folder,bool png,bool trim) {
    auto p=timestamp();
    if(trim)p.extra=L"_剪辑";
    return available(folder,p,png?L".png":L".mp4");
}
fs::path recordingName(const Options& o,const Target& t,BoardSession board,bool png,SYSTEMTIME time) {
    return available(o.folder,captureParts(o,t,board,png,time),png?L".png":L".mp4");
}
fs::path recordingExample(const Options& o) {
    Target t;t.mode=Mode::Window;t.title=tr(L"视频剪辑课");
    return captureParts(o,t,BoardSession::Off,false).path({},L".mp4");
}
fs::path derivedName(const Options& o,const fs::path& input,const wstring& suffix,const wstring& ext) {
    return winknya::filing::derived(o.folder,o.storage,input,suffix,ext);
}
RecordingLabel recordingLabel(const fs::path& path) {
    auto p=parse(path);
    if(!p)return {path.stem().wstring(),{}};
    const wstring mode=tr(p->mode.c_str());
    auto title=p->subject.empty()?mode:p->subject+L"  ·  "+mode;
    if(!p->extra.empty()){
        wstring extra=p->extra.substr(1);
        if(i18n::current()!=1){
            auto label=[](const wstring& part)->wstring{
                if(part==L"动图")return tr(L"动图");
                if(part==L"剪辑")return tr(L"剪辑");
                if(part==L"截图")return tr(L"截图");
                if(part==L"镜头")return tr(L"镜头");
                if(part.size()>1 && part.size()<=4 && part.back()==L'帧' &&
                   part.find_first_not_of(L"0123456789")==part.size()-1)
                    return part.substr(0,part.size()-1)+tr(L" 帧/秒");
                return part;
            };
            wstring translated;
            for(size_t start=0;;){
                auto end=extra.find(L'_',start);
                translated+=label(extra.substr(start,end-start));
                if(end==wstring::npos)break;
                translated+=L"_";
                start=end+1;
            }
            extra=std::move(translated);
        }
        title+=L"  ·  "+extra;
    }
    const auto time=p->stamp.substr(p->stamp.size()-6);
    return {title,p->date+L"  "+time.substr(0,2)+L":"+time.substr(2,2)+L":"+time.substr(4,2)};
}
vector<fs::path> recent(const fs::path& root) {
    struct Entry {fs::path file;FILETIME written;};
    vector<Entry> entries;
    // Inspect only our named categories, at most one subject and a date.
    // Flat 1.x libraries remain valid. Avoid walking unrelated user folders.
    auto scan=[&](auto& self,const fs::path& where,int depth)->void{
        WIN32_FIND_DATAW item{};
        HANDLE find=FindFirstFileExW((where/L"*").c_str(),FindExInfoBasic,&item,FindExSearchNameMatch,nullptr,0);
        if(find==INVALID_HANDLE_VALUE)return;
        Finally end([&]{FindClose(find);});
        do {
            if(item.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)continue;
            wstring name=item.cFileName;
            if(name==L"." || name==L"..")continue;
            if(item.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){
                if(depth==0 && category(name))self(self,where/name,1);
                else if(depth==1 && safeSubject(name)==name)self(self,where/name,2);
                else if(depth==2 && day(name))self(self,where/name,3);
                continue;
            }
            if(depth==1 || (depth==2 && !day(where.filename().wstring())))continue;
            if(!name.starts_with(L"WinkNya_") && !name.starts_with(L"Frayvu_") && !name.starts_with(L"轻帧_"))continue;
            if(name.ends_with(L".partial.mp4") || name.ends_with(L".partial.png") || name.ends_with(L".partial.gif"))continue;
            if(name.ends_with(L".mp4") || name.ends_with(L".png") || name.ends_with(L".gif"))
                entries.push_back({where/name,item.ftLastWriteTime});
        }while(FindNextFileW(find,&item));
    };
    scan(scan,root,0);
    std::sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b){
        int cmp=CompareFileTime(&a.written,&b.written);
        return cmp?cmp>0:a.file>b.file;
    });
    vector<fs::path> paths;
    paths.reserve(entries.size());
    for(auto& entry:entries)paths.push_back(std::move(entry.file));
    return paths;
}
} // namespace qf
