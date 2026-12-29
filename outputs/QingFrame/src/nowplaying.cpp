#include "widgets.hpp"
#include "routes.hpp"
#include "title_ai.hpp"
#include "http.hpp"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <condition_variable>
namespace qf {
namespace {
namespace media=winrt::Windows::Media::Control;
using Sessions=media::GlobalSystemMediaTransportControlsSessionManager;
using Session=media::GlobalSystemMediaTransportControlsSession;
using AsyncStatus=winrt::Windows::Foundation::AsyncStatus;
wstring lower(wstring value){
    CharLowerBuffW(value.data(),DWORD(value.size()));
    return value;
}
template<typename T>
auto bounded(T operation,Tick deadline,std::stop_token stop){
    // A stalled media provider must not make closing the preview or the
    // recording wait for the full timeout. All sessions share one budget.
    if(operation.Status()==AsyncStatus::Started){
        auto ready=std::make_shared<winrt::handle>(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        if(!*ready)winrt::throw_last_error();
        // WinRT permits a single completion handler. The provider may finish
        // after cancellation, so the handler keeps only the event alive.
        operation.Completed([ready](auto&&,auto&&){SetEvent(ready->get());});
        std::stop_callback interrupt(stop,[ready]{SetEvent(ready->get());});
        DWORD timeout=DWORD(std::max<Tick>(0,(deadline-clockNow()+ms-1)/ms));
        if(WaitForSingleObject(ready->get(),timeout)!=WAIT_OBJECT_0 || stop.stop_requested()){
            operation.Cancel();
            throw winrt::hresult_canceled();
        }
    }
    return operation.GetResults();
}
int sessionPlayer(const Session& s)try{
    return s?musicClient(wstring(s.SourceAppUserModelId())):MusicAuto;
}catch(const winrt::hresult_error&){return MusicAuto;}
bool allowed(int source,int id){
    return source==SystemMusic || (id!=MusicAuto && (source==MusicAuto || source==id));
}
NowPlaying inspect(const Session& session,int id,unsigned& inactive,Tick deadline,std::stop_token stop)try{
    if(!session)return {};
    auto info=session.GetPlaybackInfo();
    if(!info || info.PlaybackStatus()!=media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing){
        if(id)inactive|=1u<<id;
        return {};
    }
    if(stop.stop_requested() || clockNow()>=deadline)return {};
    auto properties=bounded(session.TryGetMediaPropertiesAsync(),deadline,stop);
    if(!properties)return {};
    return {plainLine(properties.Title(),96),plainLine(properties.Artist(),64)};
}catch(const winrt::hresult_error&){
    // A single session can disappear between enumeration and metadata read.
    return {};
}
// Optional Widdit/now-playing-service API. The built-in and automatic
// modes never probe a port. No player name, API key or user content is sent.
NowPlaying localSong(INTERNET_PORT port){
    try{
        Tick limit=clockNow()+750*ms;
        Http session(WinHttpOpen(L"WinkNya/1",WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
        DWORD tries=1;
        if(!WinHttpSetTimeouts(session,250,250,250,350) ||
           !WinHttpSetOption(session,WINHTTP_OPTION_CONNECT_RETRIES,&tries,sizeof tries))return {};
        Http server(WinHttpConnect(session,L"127.0.0.1",port,0));
        Http req(WinHttpOpenRequest(server,L"GET",L"/api/query",nullptr,WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_REFRESH));
        if(!req.restrictRequest() ||
           !WinHttpSendRequest(req,L"Accept: application/json\r\n",DWORD(-1),nullptr,0,0,0) ||
           !WinHttpReceiveResponse(req,nullptr))return {};
        DWORD status{},size=sizeof status;
        if(!WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&status,&size,nullptr) || status!=200)return {};
        std::string reply;
        for(;;){
            char data[4096];DWORD count{};
            if(clockNow()>limit || !WinHttpReadData(req,data,sizeof data,&count))return {};
            if(!count)break;
            if(reply.size()+count>65536)return {};
            reply.append(data,count);
        }
        auto json=winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(reply));
        auto player=json.GetNamedObject(L"player");
        if(!player.GetNamedBoolean(L"hasSong") || player.GetNamedBoolean(L"isPaused"))return {};
        auto track=json.GetNamedObject(L"track");
        if(track.GetNamedBoolean(L"isAdvertisement",false))return {};
        auto title=plainLine(track.GetNamedString(L"title"),96);
        if(!title.empty())return {title,plainLine(track.GetNamedString(L"author",L""),64)};
    }catch(...){}
    return {};
}
NowPlaying readCaptions(const vector<AppSource>& sources){
    if(sources.empty())return {};
    struct Lookup {
        const vector<AppSource>& sources;
        NowPlaying song;
    } search{sources,{}};
    EnumWindows([](HWND h,LPARAM data)->BOOL{
        auto& match=*reinterpret_cast<Lookup*>(data);
        DWORD pid{};
        GetWindowThreadProcessId(h,&pid);
        auto owner=std::find_if(match.sources.begin(),match.sources.end(),[&](auto& app){return app.pid==pid;});
        if(owner==match.sources.end() || GetWindow(h,GW_OWNER))return TRUE;
        if(audioIdentity(pid).born!=owner->born)return TRUE;
        wchar_t buffer[300]{};GetWindowTextW(h,buffer,int(std::size(buffer)));
        match.song=windowMetadata(musicClient(sourceName(*owner)),buffer);
        return match.song?FALSE:TRUE;
    },LPARAM(&search));
    return search.song;
}
// Some clients render audio in a child while keeping the caption on the
// parent. Do not enumerate other windows by name, even for a known player.
struct CaptionCache {
    vector<AppSource> last,parents;
    Tick retry{};
    const vector<AppSource>& forChildren(vector<AppSource> active){
        auto same=[](const AppSource& a,const AppSource& b){return a.pid==b.pid && a.born==b.born && a.path==b.path;};
        if(clockNow()>=retry || !std::equal(active.begin(),active.end(),last.begin(),last.end(),same)){
            parents=audioWindowParents(active);
            last=std::move(active);
            retry=clockNow()+10*sec;
        }
        return parents;
    }
};
NowPlaying windowSong(int player,unsigned inactive,CaptionCache& cache,const vector<DWORD>& pids){
    vector<AppSource> active;
    for(auto pid:pids){
        auto app=audioIdentity(pid);
        auto name=lower(sourceName(app));
        if(name!=L"kugou.exe" && name!=L"cloudmusic.exe" && name!=L"qqmusic.exe")continue;
        auto id=musicClient(name);
        if(id && !(inactive&(1u<<id)) && (!player || player==id))active.push_back(std::move(app));
    }
    if(active.empty())return {};
    if(auto song=readCaptions(active))return song;
    return readCaptions(cache.forChildren(std::move(active)));
}
// Event subscriptions belong to the reader thread. Their handlers only wake
// the reader, never call back into WinRT or touch the recorder or its UI.
struct MediaEvents {
    struct Watch {
        Session source{nullptr};
        Session::MediaPropertiesChanged_revoker metadata;
        Session::PlaybackInfoChanged_revoker playback;
    };
    Sessions manager{nullptr};
    Sessions::SessionsChanged_revoker list;
    Sessions::CurrentSessionChanged_revoker current;
    vector<Watch> watched;
    std::shared_ptr<std::atomic<bool>> refresh=std::make_shared<std::atomic<bool>>(true);
    void subscribe(const Sessions& sessions,int player,const std::function<void()>& wake){
        if(manager!=sessions){
            manager=sessions;
            auto change=[dirty=refresh,wake](auto&&,auto&&){*dirty=true;wake();};
            *refresh=true;
            try{
                list=sessions.SessionsChanged(winrt::auto_revoke,change);
                current=sessions.CurrentSessionChanged(winrt::auto_revoke,change);
            }catch(...){/* optional notifications, timed reads still work */}
        }
        if(!refresh->exchange(false))return;
        watched.clear();
        auto add=[&](const Session& session){
            if(!session)return;
            try{
                if(player!=SystemMusic && !allowed(player,sessionPlayer(session)))return;
                auto changed=[wake](auto&&,auto&&){wake();};
                watched.push_back({session,session.MediaPropertiesChanged(winrt::auto_revoke,changed),
                    session.PlaybackInfoChanged(winrt::auto_revoke,changed)});
            }catch(...){}
        };
        if(player==SystemMusic)add(sessions.GetCurrentSession());
        else for(auto const& s:sessions.GetSessions())add(s);
    }
};
struct SongReader {
    Sessions sessions{nullptr};
    MediaEvents events;
    CaptionCache captions;
    int preferred{MusicAuto};
    NowPlaying query(int player,const std::function<void()>& wake,std::stop_token stop);
};
NowPlaying SongReader::query(int player,const std::function<void()>& wake,std::stop_token stop){
    unsigned inactive=0;
    auto deadline=clockNow()+850*ms;
    auto read=[&](const Session& s,int id){
        auto song=inspect(s,id,inactive,deadline,stop);
        if(song)preferred=id;
        return song;
    };
    try{
        if(!sessions)sessions=bounded(Sessions::RequestAsync(),deadline,stop);
        if(sessions){
            events.subscribe(sessions,player,wake);
            // Prefer the session selected by Windows, but keep the source
            // filter. A browser is eligible only in explicit System mode.
            auto current=sessions.GetCurrentSession();
            if(player==SystemMusic)return read(current,MusicAuto);
            auto id=sessionPlayer(current);
            if(allowed(player,id)){
                if(auto song=read(current,id))return song;
            }
            // A browser can become current while two music clients are
            // playing. Prefer the last client, not the enumeration order.
            // Re-read its live status each time and never retain a title.
            vector<std::pair<int,Session>> others;
            for(auto const& session:sessions.GetSessions()){
                if(stop.stop_requested())return {};
                if(session==current)continue;
                auto source=sessionPlayer(session);
                if(!allowed(player,source))continue;
                if(preferred && preferred!=source)others.emplace_back(source,session);
                else if(auto song=read(session,source))return song;
            }
            for(auto& [source,session]:others){
                if(stop.stop_requested())return {};
                if(auto song=read(session,source))return song;
            }
        }
    }catch(...){sessions=nullptr;}
    // A paused player can keep both its title and its WASAPI stream alive.
    // Its explicit playback state takes precedence over window-title guesses.
    if(stop.stop_requested() || player==SystemMusic || (player && (inactive&(1u<<player))))return {};
    return windowSong(player,inactive,captions,activeAudioPids());
}
} // namespace
#ifdef QF_TEST
NowPlaying testServiceSong(unsigned short port){return localSong(port);}
NowPlaying testWindowSong(DWORD pid,int source,unsigned paused){
    static thread_local CaptionCache cache;
    return windowSong(source,paused,cache,{pid});
}
#endif
NowPlaying windowMetadata(int player,wstring title){
    if((player!=KuGou && player!=QQMusic && player!=CloudMusic) ||
        title.empty() || title.size()>256 || title.find(L"桌面歌词")!=wstring::npos)return {};
    if(player==KuGou){
        // A scrolling caption is a rotation, sometimes even splitting
        // the brand itself. Locate a complete marker in two consecutive copies.
        constexpr std::wstring_view brand=L"酷狗音乐";
        auto cycle=title+title;
        auto pos=cycle.find(brand);
        if(pos<title.size() && title.size()>brand.size())
            title=cycle.substr(pos+brand.size(),title.size()-brand.size());
    }
    title=plainLine(title,256);
    if(title.starts_with(L"- "))title.erase(0,2);
    if(title.ends_with(L" -"))title.resize(title.size()-2);
    if(player!=KuGou){
        auto suffix=title.rfind(L" - ");
        if(suffix!=wstring::npos && musicClient(title.substr(suffix+3))==player)title.resize(suffix);
    }
    // Keep the separator inside "Title - Live - Artist". KuGou puts the
    // artist first, so the rest of its caption belongs to the track.
    auto split=player==KuGou?title.find(L" - "):title.rfind(L" - ");
    if(split==wstring::npos)return {};
    auto left=title.substr(0,split),right=title.substr(split+3);
    if(player==KuGou)std::swap(left,right);
    auto song=plainLine(left,96),artist=plainLine(right,64);
    if(song.empty() || artist.empty() || musicClient(song) || musicClient(artist))return {};
    return {song,artist};
}
int musicClient(wstring app){
    app=lower(std::move(app));
    std::wstring_view id=app;
    // Desktop AUMIDs may contain a known folder GUID and a relative path.
    // A folder name or a substring in an unrelated executable is not an ID.
    auto slash=id.find_last_of(L"\\/");
    if(slash!=id.npos)id.remove_prefix(slash+1);
    if(id.ends_with(L".exe"))id.remove_suffix(4);
    else if(slash!=id.npos)return MusicAuto;
    else if(auto bang=id.find(L'!');bang!=id.npos){
        id=id.substr(0,bang);
        if(auto publisher=id.rfind(L'_');publisher!=id.npos)id=id.substr(0,publisher);
    }
    if(id==L"kugou" || id==L"kugoumusic" || id==L"kugou.kugoumusic" || id==L"酷狗" || id==L"酷狗音乐")return KuGou;
    if(id==L"cloudmusic" || id==L"neteasemusic" || id==L"netease.cloudmusic" ||
       id==L"com.netease.cloudmusic" || id==L"网易云音乐")return CloudMusic;
    if(id==L"qqmusic" || id==L"tencent.qqmusic" || id==L"com.tencent.qqmusic" || id==L"qq音乐")return QQMusic;
    return MusicAuto;
}
struct SongWatcher::Signal {
    std::mutex guard;
    std::condition_variable_any wake;
    bool suspended{};
    unsigned revision{},activity{};
    NowPlaying playing;
};
SongWatcher::SongWatcher(int player,unsigned short servicePort):signal(std::make_shared<Signal>()){
    if(player==ManualMusic)return;
    reader=std::jthread([state=signal,player,servicePort](std::stop_token stop){
        try{
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            Finally release([]{winrt::uninit_apartment();});
            SongReader music;
            auto notify=[weak=std::weak_ptr<Signal>(state)]{
                if(auto s=weak.lock()){
                    {std::lock_guard lock(s->guard);++s->activity;}
                    s->wake.notify_one();
                }
            };
            std::unique_lock waiting(state->guard);
            auto& wake=state->wake;
            while(wake.wait(waiting,stop,[&]{return !state->suspended;}) && !stop.stop_requested()){
                const auto start=state->revision,change=state->activity;
                waiting.unlock();
                auto now=player==ServiceMusic?localSong(servicePort):music.query(player,notify,stop);
                waiting.lock();
                // Discard an in-flight reply if the recording was paused
                // between sending the query and receiving its result.
                if(start!=state->revision)continue;
                if(change==state->activity)state->playing=std::move(now);
                bool event=wake.wait_for(waiting,stop,std::chrono::milliseconds(900),[&]{
                    return start!=state->revision || change!=state->activity;
                });
                // A track change often reports title, artist and playback in
                // separate notifications. Coalesce the burst on the worker.
                if(event && state->revision==start)
                    wake.wait_for(waiting,stop,std::chrono::milliseconds(55),[&]{return start!=state->revision;});
            }
        }catch(...){}
    });
}
void SongWatcher::suspend(bool paused){
    {
        std::lock_guard lock(signal->guard);
        if(signal->suspended==paused)return;
        signal->suspended=paused;++signal->revision;signal->playing={};
    }
    signal->wake.notify_all();
}
NowPlaying SongWatcher::current(){std::lock_guard lock(signal->guard);return signal->playing;}

bool validPet(HWND window,DWORD pid){
    DWORD owner{};
    if(!window || !pid || !GetWindowThreadProcessId(window,&owner) || owner!=pid ||
       !IsWindowVisible(window) || IsIconic(window))return false;
#ifdef QF_TEST
    wchar_t cls[64]{};
    return pid==GetCurrentProcessId() && GetClassNameW(window,cls,64) && wcscmp(cls,L"QingFrame.Colors")==0;
#else
    auto name=lower(processName(pid));
    std::erase_if(name,[](wchar_t c){return c==L'-' || c==L' ' || c==L'_';});
    return name==L"bongocat.exe" || name==L"bongocatmver.exe" || name==L"bongocatm.exe" ||
           name==L"bongocatui.exe" || name==L"bongocat2.exe";
#endif
}
vector<PetChoice> petChoices(){
    vector<PetChoice> choices;
    EnumWindows([](HWND h,LPARAM data)->BOOL{
        if(!IsWindowVisible(h) || IsIconic(h))return TRUE;
        RECT r{};GetWindowRect(h,&r);
        if(width(r)<20 || height(r)<16)return TRUE;
        DWORD pid{};GetWindowThreadProcessId(h,&pid);
        if(!validPet(h,pid))return TRUE;
        wchar_t title[160]{};GetWindowTextW(h,title,int(std::size(title)));
        auto name=plainLine(title,64);
        if(name.empty())name=processName(pid);
        auto label=name+L"  ·  "+to_wstring(pid)+L"  ·  "+to_wstring(width(r))+L"×"+to_wstring(height(r));
        reinterpret_cast<vector<PetChoice>*>(data)->push_back({h,pid,std::move(label)});
        return TRUE;
    },LPARAM(&choices));
    return choices;
}
} // namespace qf
