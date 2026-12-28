#pragma once
#include "base.h"

// One process per user session, including the previous version. No process is
// forcibly stopped. A successful hand-off waits for the previous manager's
// normal window restoration and hotkey cleanup before taking ownership.
namespace instance {
constexpr auto name=L"Local\\StageLite.9D06E4C1";
constexpr auto control=L"StageLite.Background";
constexpr UINT inspect=WM_APP+72;
enum Field:WPARAM { Version=1,Enabled,ShelfMode,Angle,Rate,LeftCount,RightCount,DirectCount,Motion,Revision,OuterNear };
inline LRESULT ask(HWND host,Field field){
    DWORD_PTR answer=0;
    if(!host||!SendMessageTimeout(host,inspect,field,0,SMTO_BLOCK|SMTO_ABORTIFHUNG,1200,&answer))return 0;
    return LRESULT(answer);
}
inline bool knownPrevious(HANDLE process){
    wchar_t previous[2048]{},current[2048]{};
    DWORD n=2048;
    if(!QueryFullProcessImageName(process,0,previous,&n)||!GetModuleFileName(nullptr,current,2048))return false;
    auto slash=wcsrchr(current,L'\\');
    if(!slash)return false;
    slash[1]=0;
    for(auto exe:{L"StageLite.exe",L"StageLite-3D.exe",L"StageLite-2.1.exe"})
        if(_wcsicmp((wstring(current)+exe).c_str(),previous)==0)return true;
    return false;
}
struct Single {
    HANDLE handle=nullptr;
    ~Single(){if(handle)CloseHandle(handle);}
    bool acquire(const wchar_t* args,UINT showPanel){
        handle=CreateMutex(nullptr,FALSE,name);
        if(!handle)return false;
        if(GetLastError()!=ERROR_ALREADY_EXISTS)return true;
        CloseHandle(handle);handle=nullptr;
        HWND old=FindWindow(control,brand);
        if(!old)return false;
        DWORD pid=pidOf(old);
        auto major=ask(old,Version);
        if(major>2||(major==2&&ask(old,Revision)>=1)){
            AllowSetForegroundWindow(pid);PostMessage(old,showPanel,0,0);return false;
        }
        HANDLE process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        wstring requested=L"--upgrade="+std::to_wstring(pid);
        bool accepted=process&&args&&requested==args&&knownPrevious(process);
        if(!accepted&&process){
            accepted=MessageBox(nullptr,
                L"检测到旧版轻台正在运行。切换时会还原窗口并清空这次的临时分组，其他应用会保持打开。\n\n现在切换到立体版吗？",
                brand,MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)==IDYES;
        }
        if(!accepted){if(process)CloseHandle(process);return false;}
        bool closed=pidOf(old)==pid&&PostMessage(old,WM_CLOSE,0,0)&&
                    WaitForSingleObject(process,6000)==WAIT_OBJECT_0;
        CloseHandle(process);
        if(!closed){
            MessageBox(nullptr,L"旧版仍在运行。请先在旧版托盘菜单选择“退出并还原”，再启动新版。",brand,MB_OK|MB_ICONINFORMATION);
            return false;
        }
        DwmFlush();
        handle=CreateMutex(nullptr,FALSE,name);
        return handle&&GetLastError()!=ERROR_ALREADY_EXISTS;
    }
};
}
