#pragma once
#include "base.hpp"
#include <winhttp.h>

namespace qf {
// A request may talk only to its chosen endpoint. Never follow another
// server's redirect, reuse cookies or negotiate Windows credentials.
struct Http {
    HINTERNET handle;
    explicit Http(HINTERNET h):handle(h){
        if(!handle)fail(tr(L"连接失败，请检查接口地址和网络。"));
    }
    Http(const Http&)=delete;
    Http& operator=(const Http&)=delete;
    ~Http(){WinHttpCloseHandle(handle);}
    operator HINTERNET() const {return handle;}
    bool restrictRequest() const {
        DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        return WinHttpSetOption(handle,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof redirects) &&
               WinHttpSetOption(handle,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable);
    }
};
}
