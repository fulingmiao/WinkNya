#include "compat.hpp"
#include <shellapi.h>

namespace {
bool modern(){
    OSVERSIONINFOEXW ver{};ver.dwOSVersionInfoSize=sizeof(ver);
    ver.dwBuildNumber=19041;
    return VerifyVersionInfoW(&ver,VER_BUILDNUMBER,
        VerSetConditionMask(0,VER_BUILDNUMBER,VER_GREATER_EQUAL))!=FALSE;
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){
    using namespace classic;
    lang::use(0);
    try{
        int n=0;
        auto args=CommandLineToArgvW(GetCommandLineW(),&n);
        bool manual=(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;
        wstring file;
        for(int i=1;i<n;++i){
            if(!_wcsicmp(args[i],L"--compat"))manual=true;
            else if(file.empty())file=args[i];
        }
        if(args)LocalFree(args);
        if(!manual && modern()){
            // Suppress the loader's missing-DLL dialog only during the probe.
            DWORD prior=0;
            SetThreadErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX,&prior);
            HMODULE studio=localLibrary(L"WinkNyaStudio.dll");
            SetThreadErrorMode(prior,nullptr);
            if(studio){
                auto start=std::bit_cast<winknya::StartStudio>(GetProcAddress(studio,"WinkNyaStudio13"));
                if(start){
                    int result=start(instance,show);
                    if(result!=winknya::useClassic)return result;
                }
                // Keep the failed module mapped until process teardown. WinRT
                // may still hold COM apartment callbacks into its runtime.
            }
        }
        return run(instance,show,file);
    }catch(...){MessageBoxW(nullptr,error().c_str(),L"WinkNya",MB_ICONERROR);return 1;}
}
