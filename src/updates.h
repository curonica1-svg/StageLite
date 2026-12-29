#pragma once
#include "base.h"
#include <winhttp.h>

namespace updates {
constexpr UINT complete=WM_APP+26;
constexpr auto page=L"https://github.com/wangyk12345/StageLite/releases/latest";
constexpr int offline=-1,busy=-2,unknown=-3,noRelease=-4;
inline int parseVersion(const std::string& tag){
    size_t p=(!tag.empty()&&(tag[0]=='v'||tag[0]=='V'))?1:0;
    int result=0;
    for(int i=0;i<3;i++){
        if(i&&(p==tag.size()||tag[p++]!='.'))return unknown;
        int n=0;size_t start=p;
        while(p<tag.size()&&tag[p]>='0'&&tag[p]<='9'){
            if(p-start>=3)return unknown;
            n=10*n+tag[p++]-'0';
        }
        if(p==start||(p-start>1&&tag[start]=='0'))return unknown;
        result=1000*result+n;
    }
    return p==tag.size()?result:unknown;
}
inline int current(){
    const wstring s=versionText;
    return parseVersion(std::string(s.begin(),s.end()));
}
inline int releaseLocation(const wstring& location){
    // Never follow an arbitrary redirect or forward it to the browser.
    constexpr const wchar_t* prefixes[]={
        L"https://github.com/wangyk12345/StageLite/releases/tag/",
        L"/wangyk12345/StageLite/releases/tag/"};
    for(auto prefix:prefixes){
        size_t n=wcslen(prefix);
        if(_wcsnicmp(prefix,location.c_str(),n)!=0)continue;
        if(location.size()>n+12)return unknown;
        std::string tag;
        for(size_t i=n;i<location.size();++i){
            if(location[i]>127)return unknown;
            tag+=char(location[i]);
        }
        return parseVersion(tag);
    }
    return unknown;
}
inline wstring format(int v){
    return std::to_wstring(v/1000000)+L"."+std::to_wstring(v/1000%1000)+L"."+std::to_wstring(v%1000);
}
// Restrict input to the top-level tag_name of a GitHub release. Ignore
// quoted text in a release body, nested keys, and all download URLs.
inline int readTag(const std::string& data){
    auto next=[&](size_t i){return data.find_first_not_of(" \r\n\t",i);};
    size_t i=next(0);
    if(i==std::string::npos||data[i]!='{')return unknown;
    int depth=0,version=unknown;
    for(;i<data.size();i++){
        if(data[i]=='{'||data[i]=='['){depth++;continue;}
        if(data[i]=='}'||data[i]==']'){
            if(--depth==0)return data[i]=='}'&&next(i+1)==std::string::npos?version:unknown;
            continue;
        }
        if(data[i]!='"')continue;
        size_t start=++i;
        for(;i<data.size()&&data[i]!='"';i++)if(data[i]=='\\')i++;
        if(i>=data.size())return unknown;
        if(depth!=1||data.compare(start,i-start,"tag_name"))continue;
        size_t colon=next(i+1);
        if(colon==std::string::npos||data[colon]!=':')continue;
        size_t begin=next(colon+1);
        if(begin==std::string::npos||data[begin]!='"'||version!=unknown)return unknown;
        size_t end=data.find('"',begin+1);
        if(end==std::string::npos||end-begin>14)return unknown;
        version=parseVersion(data.substr(begin+1,end-begin-1));
        if(version<0)return unknown;
    }
    return unknown;
}
struct InternetHandle{
    HINTERNET h;
    ~InternetHandle(){if(h)WinHttpCloseHandle(h);}
};
inline int requestVersion(HINTERNET session,bool headersOnly){
    InternetHandle connection{WinHttpConnect(session,headersOnly?L"github.com":L"api.github.com",
                                              INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!connection.h)return offline;
    InternetHandle request{WinHttpOpenRequest(connection.h,headersOnly?L"HEAD":L"GET",
        headersOnly?L"/wangyk12345/StageLite/releases/latest":L"/repos/wangyk12345/StageLite/releases/latest",nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE)};
    if(!request.h)return offline;
    DWORD off=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!WinHttpSetOption(request.h,WINHTTP_OPTION_DISABLE_FEATURE,&off,sizeof off))return offline;
    auto accept=headersOnly?L"Accept: text/html\r\n":L"Accept: application/vnd.github+json\r\n";
    if(!WinHttpSendRequest(request.h,accept,DWORD(-1),nullptr,0,0,0)||
       !WinHttpReceiveResponse(request.h,nullptr))return offline;
    DWORD status=0,len=sizeof status;
    if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
         WINHTTP_HEADER_NAME_BY_INDEX,&status,&len,WINHTTP_NO_HEADER_INDEX))return offline;
    if(status==403||status==429)return busy;
    if(status==404)return noRelease;
    if(headersOnly){
        if(status<300||status>=400)return unknown;
        wchar_t location[512]{};DWORD bytes=sizeof location;
        if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,
                                location,&bytes,WINHTTP_NO_HEADER_INDEX))return unknown;
        return releaseLocation(location);
    }
    if(status!=200)return offline;
    std::string body;char buf[8192]{};
    for(;;){
        DWORD n=0;
        if(!WinHttpReadData(request.h,buf,sizeof buf,&n))return offline;
        if(!n)return readTag(body);
        if(body.size()+n>512*1024)return unknown;
        body.append(buf,n);
    }
}
inline int latest(){
    auto agent=wstring(L"StageLite/")+versionText;
    InternetHandle session{WinHttpOpen(agent.c_str(),WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if(!session.h||!WinHttpSetTimeouts(session.h,4500,4500,6000,7000))return offline;
    // HEAD normally resolves to the public tag with a zero-byte response.
    // Use the release API only if the page cannot be reached or interpreted.
    int v=requestVersion(session.h,true);
    if(v==unknown||v==offline)return requestVersion(session.h,false);
    return v;
}
inline DWORD WINAPI query(void* target){
    int version=latest();
    PostMessage((HWND)target,complete,0,LPARAM(version));return 0;
}
inline bool begin(HWND target){
    // This worker owns only its network handles. It never holds the UI object
    // or an HWND from another application. Nothing runs between checks.
    HANDLE t=CreateThread(nullptr,0,query,target,0,nullptr);
    if(!t)return false;
    CloseHandle(t);return true;
}
inline wstring result(int value){
    if(value==busy)return L"GitHub 暂时限制了请求，请稍后再试。";
    if(value==unknown)return L"未能识别发布版本，请查看 GitHub 发布页。";
    if(value==noRelease)return L"没有找到公开的正式发行版。";
    if(value<0)return L"无法连接 GitHub，请检查网络后重试。";
    if(value>current())return L"发现轻台 "+format(value)+L"，当前版本为 "+versionText+L"。";
    if(value==current())return wstring(L"当前版本 ")+versionText+L" 已是最新正式版。";
    return wstring(L"当前版本 ")+versionText+L" 高于 GitHub 最新正式版 "+format(value)+L"，无需更新。";
}
inline void show(HWND owner,int value){
    auto msg=result(value);
    if(value>=0&&value<=current()){MessageBox(owner,msg.c_str(),L"轻台 · 检查更新",MB_TOPMOST|MB_ICONINFORMATION);return;}
    msg+=L"\n\n打开轻台的 GitHub 发布页吗？";
    if(MessageBox(owner,msg.c_str(),L"轻台 · 检查更新",MB_TOPMOST|MB_YESNO|MB_ICONINFORMATION)==IDYES&&
       (INT_PTR)ShellExecute(owner,L"open",page,nullptr,nullptr,SW_SHOWNORMAL)<=32)
        MessageBox(owner,page,L"请在浏览器中打开",MB_TOPMOST|MB_ICONINFORMATION);
}
}
