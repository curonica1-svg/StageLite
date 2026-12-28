#pragma once
#include "model.h"

#ifdef STAGELITE_QA
inline DWORD fixturePid=0;
#endif

inline Icon iconFor(HWND w,const wstring& path){
    HICON icon=nullptr;
    DWORD_PTR result=0;
    if(SendMessageTimeout(w,WM_GETICON,ICON_BIG,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,35,&result))
        icon=(HICON)result;
    if(!icon)icon=(HICON)GetClassLongPtr(w,GCLP_HICON);
    HICON copy=icon?CopyIcon(icon):nullptr;
    if(!copy && !path.empty() && path.find(L":\\")!=wstring::npos){
        SHFILEINFO info{};
        if(SHGetFileInfo(path.c_str(),0,&info,sizeof info,SHGFI_ICON|SHGFI_LARGEICON))
            copy=info.hIcon;
    }
    if(!copy)copy=CopyIcon(LoadIcon(nullptr,IDI_APPLICATION));
    return Icon(copy,[](HICON h){if(h)DestroyIcon(h);});
}
inline DWORD integrity(HANDLE process){
    HANDLE token=nullptr;
    if(!OpenProcessToken(process,TOKEN_QUERY,&token))return 0;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buf[256]{};DWORD n=0,rid=0;
    if(GetTokenInformation(token,TokenIntegrityLevel,buf,sizeof buf,&n)){
        auto sid=((TOKEN_MANDATORY_LABEL*)buf)->Label.Sid;
        rid=*GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
    }
    CloseHandle(token);return rid;
}
inline wstring appFor(HWND w,DWORD pid){
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!p)return {};
    static DWORD own=integrity(GetCurrentProcess());
    DWORD level=integrity(p);
    wchar_t buffer[2048]{}; DWORD count=2048;
    bool got=level && level<=own && QueryFullProcessImageName(p,0,buffer,&count);
    CloseHandle(p);
    if(!got)return {};
    CharLowerBuff(buffer,count);
    wstring path=buffer;
    auto name=path.substr(path.find_last_of(L"\\")+1);
    for(auto s:{L"startmenuexperiencehost.exe",L"shellexperiencehost.exe",L"searchhost.exe",
                L"textinputhost.exe",L"widgetservice.exe",L"widgets.exe",L"lockapp.exe",
                L"systemsettingsadminflows.exe",L"tabtip.exe",L"snippingtooloverlay.exe"})
        if(name==s)return {};
    if(name==L"applicationframehost.exe" || name==L"dllhost.exe" || name==L"rundll32.exe")
        return path+L"#"+std::to_wstring((uintptr_t)w);
#ifdef STAGELITE_QA
    path+=L"#"+std::to_wstring((uintptr_t)GetProp(w,L"FixtureApp"));
#endif
    return path;
}
inline bool shellDesktop(HWND w){
    if(!w)return false;
    auto name=classOf(w);
    return w==GetShellWindow() || name==L"Progman" || name==L"WorkerW";
}
inline bool eligibleBasics(HWND w){
    auto ex=GetWindowLongPtr(w,GWL_EXSTYLE);
    auto style=GetWindowLongPtr(w,GWL_STYLE);
    if(ex&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST))return false;
    if((style&WS_CHILD)||!(style&WS_MINIMIZEBOX))return false;
    if((style&WS_CAPTION)!=WS_CAPTION && !(style&WS_THICKFRAME) && !(ex&WS_EX_APPWINDOW))return false;
    if(GetWindow(w,GW_OWNER) && !(ex&WS_EX_APPWINDOW))return false;
    auto name=classOf(w);
    for(auto s:{L"Progman",L"WorkerW",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"#32770",
                L"Windows.UI.Core.CoreWindow",L"TaskManagerWindow",
                L"MultitaskingViewFrame",L"ApplicationManager_ImmersiveShellWindow",L"tooltips_class32"})
        if(name==s)return false;
    return true;
}
inline bool coversDisplay(HWND w,const Screen& s){
    if(!w||!IsWindowVisible(w)||IsIconic(w)||IsZoomed(w)||shellDesktop(w))return false;
    auto r=bounds(w);auto a=s.full;
    return r.left<=a.left && r.top<=a.top && r.right>=a.right && r.bottom>=a.bottom;
}

struct Desktop {
    Screen screen;
    Model model;
    bool suspended=false;
    bool inMove=false;
    bool permitted(HWND w)const{
#ifdef STAGELITE_QA
        return fixturePid!=0&&pidOf(w)==fixturePid;
#else
        return pidOf(w)!=GetCurrentProcessId();
#endif
    }
    bool local(HWND w)const{
        return MonitorFromWindow(w,MONITOR_DEFAULTTONULL)==screen.monitor;
    }
    bool discover(HWND w,bool together){
        if(!permitted(w)||!IsWindowVisible(w)||!local(w)||cloaked(w)||!eligibleBasics(w))return false;
        Item i;
        i.hwnd=w;i.pid=pidOf(w);i.title=titleOf(w);
        if(i.title.empty())return false;
        i.original=placement(w);
        i.last=IsIconic(w)?screen.toScreen(i.original.rcNormalPosition):bounds(w);
        if(width(i.last)<screen.px(128)||height(i.last)<screen.px(70))return false;
        i.app=appFor(w,i.pid);if(i.app.empty())return false;
        i.icon=iconFor(w,i.app);
        i.maximized=IsZoomed(w) || (IsIconic(w)&&(i.original.flags&WPF_RESTORETOMAXIMIZED));
        model.add(std::move(i),together);return true;
    }
    // Restoring a background window must not steal focus from the foreground app.
    void restore(Item& i,bool geometry){
        HWND w=i.hwnd;
        if(!i.valid()||!IsWindowVisible(w))return;
        bool iconic=IsIconic(w)!=FALSE;
        if(geometry&&i.changed && local(w)){
            auto p=i.original;
            p.flags=WPF_ASYNCWINDOWPLACEMENT;
            bool maximized=p.showCmd==SW_SHOWMAXIMIZED ||
                ((i.original.flags&WPF_RESTORETOMAXIMIZED)!=0);
            if(iconic&&!i.parked){
                p.showCmd=SW_SHOWMINNOACTIVE;
                if(maximized)p.flags|=WPF_RESTORETOMAXIMIZED;
            }else p.showCmd=maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE;
            SetWindowPlacement(w,&p);
        }else if(i.parked){
            ShowWindowAsync(w,i.maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        }
        i.parked=false;
        if(geometry){i.changed=false;i.fitted=false;i.autoMax=false;}
    }
    void release(){
        HWND prior=GetForegroundWindow();
        auto v=model.ordered();
        for(auto& i:model.items)if(!i.available)restore(i,true);
        for(auto it=v.rbegin();it!=v.rend();++it)restore(**it,true);
        if(prior&&IsWindowVisible(prior)&&!IsIconic(prior)&&model.get(prior))
            SetForegroundWindow(prior);
        model={};suspended=false;inMove=false;
    }
    void scan(bool together){
        auto& v=model.items;
        v.erase(std::remove_if(v.begin(),v.end(),[&](Item& i){
            if(!i.valid()||!IsWindowVisible(i.hwnd))return true;
            if(!local(i.hwnd)){
                if(i.parked)restore(i,false);
                return true;
            }
            i.available=!cloaked(i.hwnd);
            if(!i.available)return false;
            if(!eligibleBasics(i.hwnd)){
                if(i.parked)restore(i,false);
                return true;
            }
            if(!IsIconic(i.hwnd)){
                i.parked=false;
                i.last=bounds(i.hwnd);
                i.maximized=IsZoomed(i.hwnd);
            }
            wstring title=titleOf(i.hwnd);if(!title.empty())i.title=title;
            return false;
        }),v.end());
        vector<HWND> windows;
        EnumWindows([](HWND w,LPARAM data)->BOOL{
            if(IsWindowVisible(w))((vector<HWND>*)data)->push_back(w);
            return TRUE;
        },(LPARAM)&windows);
        for(auto it=windows.rbegin();it!=windows.rend();++it){
            if(!model.get(*it))discover(*it,together);
        }
        auto current=model.get(model.focus);
        if(!current||!current->available){
            auto list=model.group(model.active);
            model.select(list.empty()?nullptr:list.front());
        }
    }
    Item* foreground(HWND w){
        Item* i=model.get(w);
        if(!i)i=model.get(root(w));
        return i&&i->available&&!IsIconic(i->hwnd)?i:nullptr;
    }
    Item* visibleFirst(){
        for(auto i:model.ordered())if(!IsIconic(i->hwnd))return i;
        return nullptr;
    }
    void park(Item& i){
        HWND w=i.hwnd;
        if(i.parked||!i.available||!i.valid()||IsIconic(w)||!IsWindowEnabled(w)||!IsWindowVisible(w))return;
        if((GetWindowLongPtr(w,GWL_EXSTYLE)&WS_EX_TOPMOST)||coversDisplay(w,screen))return;
        if(IsHungAppWindow(w))return;
        i.maximized=IsZoomed(w);i.last=bounds(w);
        // Keep taskbar and Alt+Tab entries, even if our process is terminated.
        i.parked=ShowWindowAsync(w,SW_SHOWMINNOACTIVE)!=FALSE;
    }
    void position(Item& i,RECT target){
        if(!i.valid()||!IsWindowEnabled(i.hwnd)||IsHungAppWindow(i.hwnd))return;
        auto p=placement(i.hwnd);
        p.flags=WPF_ASYNCWINDOWPLACEMENT;p.showCmd=SW_SHOWNOACTIVATE;
        p.rcNormalPosition=screen.toWork(target);
        if(SetWindowPlacement(i.hwnd,&p)){
            i.changed=true;i.parked=false;i.last=target;i.maximized=false;
        }
    }
    void reveal(Item& i,Options& options,int depth,bool explicitPick,POINT* drop=nullptr){
        HWND w=i.hwnd;
        if(!i.valid()||!IsWindowVisible(w))return;
        bool minimized=IsIconic(w);
        if(minimized&&!i.parked&&!explicitPick)return;
        bool fresh=!i.fitted && options.fit;
        if((fresh||drop)&&IsWindowEnabled(w)){
            bool sizable=(GetWindowLongPtr(w,GWL_STYLE)&WS_THICKFRAME)!=0;
            auto area=screen.area(options.recent,options.sides);
            i.autoMax=(i.autoMax||i.maximized)&&sizable&&!drop;
            RECT target=centered(i.last,area,i.autoMax,sizable,screen.px(depth*18));
            if(drop) {
                if(sizable && width(target)>width(area)*.8)
                    target.right=target.left+int(width(area)*.65);
                target=nearDrop(target,area,*drop);
            }
            if(!EqualRect(&i.last,&target)||i.maximized||minimized)position(i,target);
            i.fitted=true;
        }else if(minimized||i.parked){
            ShowWindowAsync(w,i.maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        }
        i.parked=false;
    }
    void arrange(Options& options,bool explicitPick=false,POINT* drop=nullptr){
        if(suspended||inMove)return;
        auto members=model.group(model.active);
        for(auto& i:model.items)if(i.group!=model.active)park(i);
        int n=0;
        for(auto it=members.rbegin();it!=members.rend();++it){
            auto& i=**it;
            reveal(i,options,n++%4,explicitPick,(i.hwnd==model.focus)?drop:nullptr);
        }
        if(explicitPick&&model.focus){
            auto w=model.focus;
            if(IsWindowEnabled(w))SetForegroundWindow(w);
            else if(auto popup=GetLastActivePopup(w))SetForegroundWindow(popup);
        }
    }
    Sides overlap() {
        Sides covered=0;
        for(auto i:model.group(model.active)){
            if(IsIconic(i->hwnd))continue;
            if(IsZoomed(i->hwnd))return Both;
            auto r=bounds(i->hwnd);
            if(r.left<screen.work.left+screen.lane()-screen.px(14))covered|=Left;
            if(r.right>screen.work.right-screen.lane()+screen.px(14))covered|=Right;
        }
        return covered;
    }
    void tile(const Options& opts){
        auto v=model.group(model.active);int n=int(v.size());if(n<2)return;
        auto r=screen.area(opts.recent,opts.sides);int gap=screen.px(10);
        int cols=(int)std::ceil(std::sqrt(double(n))),rows=(n+cols-1)/cols;
        int h=(height(r)-(rows-1)*gap)/rows;
        for(int k=0;k<n;k++){
            int columns=min(cols,n-k/cols*cols);
            int w=(width(r)-(columns-1)*gap)/columns;
            auto box=rect(r.left+(k%cols)*(w+gap),r.top+(k/cols)*(h+gap),w,h);
            if(!(GetWindowLongPtr(v[k]->hwnd,GWL_STYLE)&WS_THICKFRAME))box=centered(v[k]->last,box,false,false);
            position(*v[k],box);v[k]->fitted=true;v[k]->autoMax=false;
        }
    }
};
