#include "title_ai.hpp"
#include "http.hpp"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace qf {
void forget(wstring& value){
    if(!value.empty())SecureZeroMemory(value.data(),value.size()*sizeof(wchar_t));
    value.clear();
}
wstring plainLine(std::wstring_view value,size_t limit){
    wstring line;bool space=false;
    for(wchar_t c:value){
        if(c<=32 || c==0x7f || c==0x2028 || c==0x2029){space=!line.empty();continue;}
        if((c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069))continue;
        if(line.size()+size_t(space)>=limit)break;
        if(space)line+=L' ';
        space=false;
        if(c>=0xdc00 && c<=0xdfff && (line.empty() || line.back()<0xd800 || line.back()>0xdbff))continue;
        if((c<0xdc00 || c>0xdfff) && !line.empty() && line.back()>=0xd800 && line.back()<=0xdbff)
            line.pop_back();
        line+=c;
    }
    if(!line.empty() && line.back()>=0xd800 && line.back()<=0xdbff)line.pop_back();
    if(!line.empty() && line.back()==L' ')line.pop_back();
    return line;
}
namespace {
struct Endpoint {
    wstring host,path;
    INTERNET_PORT port{};
    bool secure{},local{};
    explicit Endpoint(const wstring& s){
        if(s.empty() || s.size()>1024 || s.find_first_of(L"@?#\\")!=wstring::npos ||
           std::any_of(s.begin(),s.end(),[](wchar_t c){return c<=32 || c==127;}))return;
        URL_COMPONENTS u{};u.dwStructSize=sizeof u;
        u.dwHostNameLength=u.dwUrlPathLength=u.dwUserNameLength=u.dwPasswordLength=u.dwExtraInfoLength=DWORD(-1);
        if(!WinHttpCrackUrl(s.c_str(),DWORD(s.size()),0,&u) || !u.dwHostNameLength ||
           u.dwUserNameLength || u.dwPasswordLength || u.dwExtraInfoLength || !u.nPort)return;
        secure=u.nScheme==INTERNET_SCHEME_HTTPS;
        auto server=wstring(u.lpszHostName,u.dwHostNameLength);
        local=server==L"127.0.0.1" || server==L"[::1]" || server==L"::1" || _wcsicmp(server.c_str(),L"localhost")==0;
        if(!secure && !(local && u.nScheme==INTERNET_SCHEME_HTTP))return;
        if(u.dwUrlPathLength)path.assign(u.lpszUrlPath,u.dwUrlPathLength);
        while(!path.empty() && path.back()==L'/')path.pop_back();
        if(path.empty())path=L"/v1";
        if(!path.ends_with(L"/chat/completions"))path+=L"/chat/completions";
        if(path.front()!=L'/')return;
        host=std::move(server);port=u.nPort;
    }
};
}
bool validEndpoint(const wstring& url){return !Endpoint(url).host.empty();}
wstring requestTitle(const AIOptions& ai,const wstring& token,const wstring& notes,std::stop_token cancel){
    using namespace winrt::Windows::Data::Json;
    if(!ai.enabled || ai.model.empty() || ai.model.size()>160 || notes.size()>2000 || plainLine(notes,2000).empty())
        fail(tr(L"请开启 AI 并填写地址、模型和文字。"));
    Endpoint url(ai.endpoint);
    if(url.host.empty())fail(tr(L"请使用 HTTPS 地址，本机可用 HTTP。"));
    if(token.size()>1024 || std::any_of(token.begin(),token.end(),[](wchar_t c){return c<=32 || c>126;}))
        fail(tr(L"请检查 API 密钥。"));
    JsonObject body;
    body.Insert(L"model",JsonValue::CreateStringValue(ai.model));
    JsonArray messages;
    auto add=[&](const wchar_t* role,const wstring& text){
        JsonObject m;
        m.Insert(L"role",JsonValue::CreateStringValue(role));
        m.Insert(L"content",JsonValue::CreateStringValue(text));
        messages.Append(m);
    };
    add(L"system",L"Suggest one concise video title in the language of the text. Output only the title on one line, up to 42 characters.");
    add(L"user",notes);
    body.Insert(L"messages",messages);
    auto payload=winrt::to_string(body.Stringify());
    auto network=tr(L"连接失败，请检查接口地址和网络。");
    auto check=[&](BOOL success){if(!success || cancel.stop_requested())fail(network);};
    Tick deadline=clockNow()+35*sec;
    Http session(WinHttpOpen(L"WinkNya/1",url.local?WINHTTP_ACCESS_TYPE_NO_PROXY:WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    check(WinHttpSetTimeouts(session,4000,5000,6000,20000));
    Http server(WinHttpConnect(session,url.host.c_str(),url.port,0));
    Http req(WinHttpOpenRequest(server,L"POST",url.path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
        url.secure?WINHTTP_FLAG_SECURE:0));
    check(req.restrictRequest());
    wstring headers=L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    Finally wipe([&]{forget(headers);});
    if(!token.empty()){
        headers+=L"Authorization: Bearer ";headers+=token;headers+=L"\r\n";
    }
    check(TRUE);
    check(WinHttpSendRequest(req,headers.c_str(),DWORD(headers.size()),payload.data(),DWORD(payload.size()),DWORD(payload.size()),0));
    check(WinHttpReceiveResponse(req,nullptr));
    DWORD status{},bytes=sizeof status;
    check(WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&bytes,nullptr));
    if(status<200 || status>=300)fail(wstring(L"HTTP ")+to_wstring(status)+L" · "+tr(L"请检查接口地址、模型和密钥。"));
    std::string reply;
    for(;;){
        char packet[8192];DWORD received=0;
        check(clockNow()<deadline);
        check(WinHttpReadData(req,packet,sizeof packet,&received));
        if(!received)break;
        if(reply.size()+received>256*1024)fail(tr(L"未收到有效标题。"));
        reply.append(packet,received);
    }
    try{
        auto obj=JsonObject::Parse(winrt::to_hstring(reply));
        auto content=obj.GetNamedArray(L"choices").GetObjectAt(0).GetNamedObject(L"message").GetNamedString(L"content");
        auto clean=plainLine(content,120);
        if(!clean.empty())return clean;
    }catch(...){}
    fail(tr(L"未收到有效标题。"));
}
void TitleSession::start(const AIOptions& ai){
    if(reply && !reply->ready)return;
    reply=std::make_shared<Reply>();
    title.clear();
    request=std::jthread([out=reply,ai,credential=token,input=notes](std::stop_token stop) mutable {
        Finally cleanup([&]{forget(credential);forget(input);out->ready=true;});
        try{
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            Finally uninit([]{winrt::uninit_apartment();});
            out->text=requestTitle(ai,credential,input,stop);
        }catch(...){out->error=describe();}
    });
}
void TitleSession::cancel(){
    request.request_stop();
    forget(token);forget(notes);title.clear();
    if(reply && reply->ready)reply.reset();
}
} // namespace qf
