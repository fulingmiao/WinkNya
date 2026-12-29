#include "routes.hpp"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <tlhelp32.h>
#include <map>
#include <set>
namespace qf {
namespace {
bool sameFile(const wstring& a,const wstring& b) {
    return !a.empty() && !b.empty() && CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
}
}
bool processAudioSupported() {
    OSVERSIONINFOEXW ver{};ver.dwOSVersionInfoSize=sizeof ver;ver.dwBuildNumber=20348;
    return VerifyVersionInfoW(&ver,VER_BUILDNUMBER,VerSetConditionMask(0,VER_BUILDNUMBER,VER_GREATER_EQUAL))!=FALSE;
}
vector<DWORD> activeAudioPids() {
    std::set<DWORD> pids;
    com_ptr<IMMDeviceEnumerator> e;
    com_ptr<IMMDeviceCollection> devices;
    UINT n=0;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(e.put()))) ||
       FAILED(e->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,devices.put())) || FAILED(devices->GetCount(&n)))return {};
    for(UINT i=0;i<n;i++){
        com_ptr<IMMDevice> d;
        com_ptr<IAudioSessionManager2> manager;
        com_ptr<IAudioSessionEnumerator> list;
        int count=0;
        if(FAILED(devices->Item(i,d.put())) ||
           FAILED(d->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,manager.put_void())) ||
           FAILED(manager->GetSessionEnumerator(list.put())) || !list || FAILED(list->GetCount(&count)))continue;
        for(int j=0;j<count;++j){
            com_ptr<IAudioSessionControl> s;
            AudioSessionState state{};
            if(FAILED(list->GetSession(j,s.put())) || !s || FAILED(s->GetState(&state)) || state!=AudioSessionStateActive)continue;
            auto a=s.try_as<IAudioSessionControl2>(); DWORD id{};
            if(a && a->IsSystemSoundsSession()!=S_OK && SUCCEEDED(a->GetProcessId(&id)) && id)pids.insert(id);
        }
    }
    return {pids.begin(),pids.end()};
}
AppSource audioIdentity(DWORD pid){
    winrt::handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid));
    if(!h || WaitForSingleObject(h.get(),0)!=WAIT_TIMEOUT)return {};
    wchar_t file[4096]{};DWORD len=DWORD(std::size(file));
    FILETIME t{},end{},kernel{},user{};
    if(!GetProcessTimes(h.get(),&t,&end,&kernel,&user) || !QueryFullProcessImageNameW(h.get(),0,file,&len))return {};
    return {wstring(file,len),pid,(uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime};
}
wstring sourceName(const AppSource& app) {return fs::path(app.path).filename().wstring();}
wstring processName(DWORD pid){return sourceName(audioIdentity(pid));}
namespace {
struct ProcessTree {
    std::map<DWORD,DWORD> parents;
    std::map<DWORD,AppSource> inspected;
    ProcessTree(){
        winrt::handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
        PROCESSENTRY32W pe{};pe.dwSize=sizeof pe;
        if(snap && Process32FirstW(snap.get(),&pe))do {
            parents[pe.th32ProcessID]=pe.th32ParentProcessID;
        }while(Process32NextW(snap.get(),&pe));
    }
    const AppSource* parentOf(const AppSource& child){
        auto it=parents.find(child.pid);
        if(it==parents.end() || !it->second || it->second==child.pid)return nullptr;
        auto [entry,fresh]=inspected.try_emplace(it->second);
        if(fresh)entry->second=audioIdentity(it->second);
        auto& root=entry->second;
        if(!root.pid || root.born>child.born)return nullptr;
        return &root;
    }
    const AppSource* sameParent(const AppSource& child){
        auto p=parentOf(child);
        return p && sameFile(p->path,child.path)?p:nullptr;
    }
};
}
vector<AppSource> audioWindowParents(const vector<AppSource>& children){
    if(children.empty())return {};
    ProcessTree tree;
    vector<AppSource> result;
    std::set<DWORD> seen;
    for(auto& child:children){
        auto active=audioIdentity(child.pid);
        if(!active.pid || active.born!=child.born || !sameFile(active.path,child.path))continue;
        auto p=tree.sameParent(active);
        for(int depth=0;p && depth<15 && seen.insert(p->pid).second;++depth){
            result.push_back(*p);
            p=tree.sameParent(*p);
        }
    }
    return result;
}
vector<SoundProgram> soundPrograms(){
    ProcessTree tree;
    auto active=activeAudioPids();
    vector<DWORD> candidates=active;
    for(auto& t:windows())candidates.push_back(t.pid);
    vector<SoundProgram> result;
    std::set<DWORD> seen;
    for(DWORD pid:candidates){
        if(!pid || pid==GetCurrentProcessId())continue;
        auto app=audioIdentity(pid);
        if(!app.pid)continue;
        // Unify browser renderers under their own executable, never under
        // a shell, service host or a launcher with a different image.
        for(int i=0;i<15;++i){
            auto root=tree.sameParent(app);
            if(!root)break;
            app=*root;
        }
        if(app.pid==GetCurrentProcessId() || !seen.insert(app.pid).second)continue;
        wstring name=sourceName(app);
        // Windows includes the entire process tree. A launcher and the
        // game it started would otherwise capture the game twice.
        vector<DWORD> lineage;
        for(auto p=tree.parentOf(app);p && lineage.size()<64;p=tree.parentOf(*p)){
            if(std::find(lineage.begin(),lineage.end(),p->pid)!=lineage.end())break;
            lineage.push_back(p->pid);
        }
        result.push_back({std::move(app),name,std::find(active.begin(),active.end(),pid)!=active.end(),std::move(lineage)});
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){
        if(a.active!=b.active)return a.active;
        return a.name==b.name?a.source.pid<b.source.pid:a.name<b.name;
    });
    return result;
}
bool overlaps(const SoundProgram& a,const SoundProgram& b){
    auto includes=[](const SoundProgram& root,const SoundProgram& candidate){
        auto& ids=candidate.parents;
        return std::find(ids.begin(),ids.end(),root.source.pid)!=ids.end();
    };
    return a.source.pid==b.source.pid || includes(a,b) || includes(b,a);
}
wstring soundModeLabel(AudioMode mode){
    switch(mode){
    case AudioMode::Only:return tr(L"只录选定应用");
    case AudioMode::Exclude:return tr(L"排除选定应用");
    default:return tr(L"全部系统声音");
    }
}
vector<AppSource> resolvePrograms(const AudioRoutes& routes,const vector<SoundProgram>& programs){
    auto selected=routes.mode==AudioMode::Only?routes.include:vector<AppSource>{routes.omit};
    auto unavailable=tr(L"应用已退出或存在多个实例，请重新选择声源。");
    if(selected.empty() || selected.size()>maxAppSources || selected.front().path.empty())fail(tr(L"请先选择应用。"));
    vector<const SoundProgram*> included;
    for(auto& wanted:selected){
        const SoundProgram* match=nullptr;
        for(auto& item:programs){
            auto& p=item.source;
            if(!sameFile(wanted.path,p.path))continue;
            if(wanted.pid && (p.pid!=wanted.pid || p.born!=wanted.born))continue;
            if(match)fail(unavailable);
            match=&item;
        }
        if(!match || !match->source.pid)fail(unavailable);
        for(auto prior:included)if(overlaps(*prior,*match))
            fail(tr(L"两个声源包含同一应用，请只保留一个。"));
        included.push_back(match);
        wanted.pid=match->source.pid;wanted.born=match->source.born;
    }
    return selected;
}
} // namespace qf
