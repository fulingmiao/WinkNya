#pragma once
#include "base.hpp"

namespace qf {
// Titles are never inferred from a recording. The HTTP layer accepts only
// the connection settings, a short text provided by the user and a token.
wstring plainLine(std::wstring_view value,size_t limit);
bool validEndpoint(const wstring&);
wstring requestTitle(const AIOptions&,const wstring& token,const wstring& notes,std::stop_token cancel={});
void forget(wstring& value);
struct TitleSession {
    wstring token,notes,title;
    struct Reply {
        std::atomic<bool> ready{};
        wstring text,error;
    };
    std::shared_ptr<Reply> reply;
    std::jthread request;
    ~TitleSession(){cancel();}
    void cancel();
    void start(const AIOptions&);
};
} // namespace qf
