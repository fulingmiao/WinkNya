#include "widgets.hpp"
#include "routes.hpp"
#include "title_ai.hpp"
#include "http.hpp"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <condition_variable>
#include <map>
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
auto bounded(T operation){
    auto status=operation.wait_for(std::chrono::milliseconds(850));
    if(status==AsyncStatus::Started)operation.Cancel();
    if(status!=AsyncStatus::Completed)throw winrt::hresult_canceled();
    return operation.GetResults();
}
NowPlaying inspect(const Session& session,int player,unsigned& inactive){
    if(!session)return {};
    int id=musicClient(wstring(session.SourceAppUserModelId()));
    if(player!=SystemMusic && (!id || (player && player!=id)))return {};
    auto info=session.GetPlaybackInfo();
    if(!info || info.PlaybackStatus()!=media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing){
        if(id)inactive|=1u<<id;
        return {};
    }
    auto properties=bounded(session.TryGetMediaPropertiesAsync());
    if(!properties)return {};
    return {plainLine(properties.Title(),96),plainLine(properties.Artist(),64)};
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
// Fallback only for an audio-producing, known music client. Never infer
// track names from other programs, web pages or the focused document.
NowPlaying windowSong(int player,unsigned inactive){
    struct Search {std::map<DWORD,int> permitted;NowPlaying song;} search;
    for(auto pid:activeAudioPids()){
        auto name=lower(processName(pid));
        if(name!=L"kugou.exe" && name!=L"cloudmusic.exe" && name!=L"qqmusic.exe")continue;
        auto id=musicClient(name);
        if(id && !(inactive&(1u<<id)) && (!player || player==id))search.permitted.emplace(pid,id);
    }
    if(search.permitted.empty())return {};
    EnumWindows([](HWND h,LPARAM data)->BOOL{
        auto& match=*reinterpret_cast<Search*>(data);
        DWORD pid{};
        GetWindowThreadProcessId(h,&pid);
        if(!match.permitted.contains(pid) || GetWindow(h,GW_OWNER))return TRUE;
        wchar_t buffer[300]{};GetWindowTextW(h,buffer,int(std::size(buffer)));
        match.song=windowMetadata(match.permitted.at(pid),buffer);
        return match.song?FALSE:TRUE;
    },LPARAM(&search));
    return search.song;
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
            if(player!=SystemMusic){
                int id=musicClient(wstring(session.SourceAppUserModelId()));
                if(!id || (player && id!=player))return;
            }
            auto changed=[wake](auto&&,auto&&){wake();};
            try{
                watched.push_back({session,session.MediaPropertiesChanged(winrt::auto_revoke,changed),
                    session.PlaybackInfoChanged(winrt::auto_revoke,changed)});
            }catch(...){}
        };
        if(player==SystemMusic)add(sessions.GetCurrentSession());
        else for(auto const& s:sessions.GetSessions())add(s);
    }
};
NowPlaying querySong(Sessions& sessions,int player,MediaEvents& events,const std::function<void()>& wake){
    unsigned inactive=0;
    try{
        if(!sessions)sessions=bounded(Sessions::RequestAsync());
        if(sessions){
            events.subscribe(sessions,player,wake);
            if(player==SystemMusic)return inspect(sessions.GetCurrentSession(),player,inactive);
            for(auto const& session:sessions.GetSessions()){
                if(auto item=inspect(session,player,inactive))return item;
            }
        }
    }catch(...){sessions=nullptr;}
    // A paused player can keep both its title and its WASAPI stream alive.
    // Its explicit playback state takes precedence over window-title guesses.
    if(player==SystemMusic || (player && (inactive&(1u<<player))))return {};
    return windowSong(player,inactive);
}
} // namespace
#ifdef QF_TEST
NowPlaying testServiceSong(unsigned short port){return localSong(port);}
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
    auto split=title.find(L" - ");
    if(split==wstring::npos)return {};
    auto left=title.substr(0,split),right=title.substr(split+3);
    if(player==KuGou)std::swap(left,right);
    auto song=plainLine(left,96),artist=plainLine(right,64);
    if(song.empty() || artist.empty() || musicClient(song) || musicClient(artist))return {};
    return {song,artist};
}
int musicClient(wstring app){
    app=lower(app);
    if(app.find(L"kugou")!=wstring::npos || app.find(L"酷狗")!=wstring::npos)return KuGou;
    if(app.find(L"cloudmusic")!=wstring::npos || app.find(L"neteasemusic")!=wstring::npos || app.find(L"网易云音乐")!=wstring::npos)return CloudMusic;
    if(app.find(L"qqmusic")!=wstring::npos || app.find(L"qq音乐")!=wstring::npos)return QQMusic;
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
            Sessions sessions{nullptr};
            MediaEvents events;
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
                auto now=player==ServiceMusic?localSong(servicePort):querySong(sessions,player,events,notify);
                waiting.lock();
                // Discard an in-flight reply if the recording was paused
                // between sending the query and receiving its result.
                if(start!=state->revision)continue;
                state->playing=std::move(now);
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
