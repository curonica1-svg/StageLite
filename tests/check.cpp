#define STAGELITE_QA
#include "../src/main.cpp"
#include <psapi.h>
#include <cstdio>

// The controller in this binary has no access to manage arbitrary windows.
// All commands are confined to the dedicated fixture process.
namespace {
int failures=0;
int renderPanel(){
    Options prefs;
    Panel panel;
    panel.opt=&prefs;panel.windows=9;panel.sets=7;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    int rc=0;
    for(int n=0;n<4;n++){
        panel.dark=n%2==1;panel.enabled=n!=3;
        prefs.recent=true;prefs.together=n!=1;
        prefs.sides=n==1?Right:n==2?Left:Both;prefs.depth=n==1?3:n==2?1:2;
        prefs.speed=n==1?125:n==2?55:100;
        panel.dpi=(std::array<int,4>{120,120,192,96})[n];
        Surface s(scaled(Panel::W,panel.dpi),scaled(Panel::H,panel.dpi));
        panel.draw(s.dc,rect(0,0,s.w,s.h));GdiFlush();
        gp::Bitmap copy(s.w,s.h,s.w*4,PixelFormat32bppRGB,(BYTE*)s.pixels);
        auto name=L"build/panel-"+std::to_wstring(n)+L".png";
        auto status=copy.Save(name.c_str(),&png,nullptr);
        if(status!=gp::Ok){printf("PNG error %d\n",int(status));rc=1;}
    }
    return rc;
}
void check(bool test,const char* label){
    printf("%s  %s\n",test?"PASS":"FAIL",label);fflush(stdout);
    if(!test)failures++;
}
void pump(int ms){
    auto end=GetTickCount64()+ms;
    for(;;){
        MSG msg{};
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg); DispatchMessage(&msg);
        }
        auto now=GetTickCount64();
        if(now>=end)break;
        MsgWaitForMultipleObjects(0,nullptr,FALSE,DWORD(end-now),QS_ALLINPUT);
    }
}
constexpr wchar_t testClass[]=L"StageLite.Fixture";
LRESULT CALLBACK fixtureProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);
        RECT b{};GetClientRect(w,&b);
        int n=int((intptr_t)GetProp(w,L"FixtureNo"));
        HBRUSH bg=CreateSolidBrush(RGB(21+17*n,100+6*n,195-8*n));FillRect(dc,&b,bg);DeleteObject(bg);
        for(int j=0;j<5;j++){
            RECT line=rect(42,41+22*j,140+j*28,9);
            FillRect(dc,&line,(HBRUSH)GetStockObject(WHITE_BRUSH));
        }
        EndPaint(w,&ps);return 0;
    }
    if(msg==WM_APP+60){PostQuitMessage(0);return 0;}
    if(msg==WM_TIMER){PostQuitMessage(0);return 0;}
    return DefWindowProc(w,msg,wp,lp);
}
constexpr int N=10;
int fixtures(){
    registerType(testClass,fixtureProc);
    HWND windows[N]{};
    for(int k=N-1;k>=0;k--){
        auto title=L"StageLite fixture "+std::to_wstring(k+1);
        HWND w=CreateWindowEx(k==4?WS_EX_TOOLWINDOW:0,testClass,title.c_str(),WS_OVERLAPPEDWINDOW,
                           30+k*22,38+k*16,525+k*9,350+k*5,nullptr,nullptr,module,nullptr);
        if(!w)return 20;
        windows[k]=w;
        SetProp(w,L"FixtureNo",(HANDLE)(intptr_t)(k+1));
        SetProp(w,L"FixtureApp",(HANDLE)(intptr_t)(k==5?1:k+1));
        ShowWindow(w,k==3?SW_SHOWMINNOACTIVE:k==2?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        UpdateWindow(w);
    }
    SetTimer(windows[0],1,70000,nullptr);
    MSG msg{};while(GetMessage(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessage(&msg);}
    for(auto w:windows)if(IsWindow(w))DestroyWindow(w);
    return 0;
}
PROCESS_INFORMATION launch(const wstring& arg,const wstring& desktop){
    wchar_t path[1024]{};GetModuleFileName(nullptr,path,1024);
    wstring args=L"\""+wstring(path)+L"\" "+arg;
    wstring desk=desktop;
    STARTUPINFO si{};si.cb=sizeof si;
    si.lpDesktop=desk.empty()?nullptr:desk.data();
    PROCESS_INFORMATION pi{};
    if(!CreateProcess(path,args.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&si,&pi)){
        printf("CreateProcess failed: %lu\n",GetLastError());return {};
    }
    CloseHandle(pi.hThread);return pi;
}
uint64_t cpu(){
    FILETIME c{},e{},k{},u{};GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);
    return (uint64_t(k.dwHighDateTime)<<32)+k.dwLowDateTime+(uint64_t(u.dwHighDateTime)<<32)+u.dwLowDateTime;
}
void profile(Manager& app){
    auto start=GetTickCount64();auto time=cpu();
    pump(6500);
    auto wall=GetTickCount64()-start;auto ticks=cpu()-time;
    PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof mem;
    GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&mem,sizeof mem);
    printf("IDLE windows=%d cards=%zu elapsed=%llu ms cpu=%.4f ms per_core=%.5f%% working_set=%.2f MiB private=%.2f MiB GDI=%lu USER=%lu\n",
        app.panel.windows,app.rail.cards.size(),wall,ticks/10000.,ticks/(100.*wall),
        mem.WorkingSetSize/1048576.,mem.PrivateUsage/1048576.,
        GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS),GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS));
    check(ticks/(100.*wall)<1.0,"idle CPU below 1% of one core");
}
void policy(){
    Options opts;Panel panel;panel.opt=&opts;
    check(opts.sides==Both&&tiltAngle(opts.depth)==40,"new defaults use both edges at 40 degrees");
    bool hit=true;
    for(int i=0;i<3;i++){
        int x=176+60*i;
        hit&=panel.hit(x,240)==8&&panel.hit(x,284)==9&&
             panel.setting(8,x)==POSITION_FIRST+i&&panel.setting(9,x)==ANGLE_FIRST+i;
    }
    check(hit&&panel.hit(304,657)==7&&panel.hit(60,657)==6,"panel segments and footer hit targets");
    check(opts.outerNear&&panel.hit(180,330)==11&&panel.setting(11,180)==DIRECTION_FIRST&&
        panel.setting(11,285)==DIRECTION_FIRST+1,"outer edge is larger by default and both directions are selectable");
    bool rates=Panel::rateAt(-1)==50&&Panel::rateAt(700)==200;
    for(int v=50;v<=200;v+=5){
        opts.speed=v;rates&=Panel::rateAt(Panel::rateX(v))==v;
        rates&=std::abs(opts.duration(176)*v/100.-176.)<=1.01;
    }
    check(rates&&speedLabel(50)==L"0.5×"&&speedLabel(125)==L"1.25×"&&speedLabel(200)==L"2×",
          "31 speed settings round-trip through slider pixels and duration calculation");
    check(panel.hit(200,604)==10&&panel.hit(318,604)==10,"rate slider and reset target both active");
    opts.motion=false;check(panel.hit(200,604)==-1,"slider disabled with animation off");
    check(panel.setting(8,-1,-1)==POSITION_FIRST&&panel.setting(8,-1,1)==POSITION_FIRST+2,
          "keyboard changes side selection");
    for(auto edge:{Left,Right})for(int depth=1;depth<=3;depth++){
        Projection pr(172,126,edge,float(tiltAngle(depth)));
        auto m=pr.matrix(832,528);
        bool pass=(edge==Left?pr.at(0,0).Y<pr.at(1,0).Y:pr.at(0,0).Y>pr.at(1,0).Y);
        for(int x=0;x<=10;x++)for(int y=0;y<=6;y++){
            float u=x/10.f,v=y/6.f;auto p=pr.at(u,v);auto q=pr.uv(p.X,p.Y);
            float divisor=832*u*m._14+m._44;
            float sx=(832*u*m._11)/divisor,sy=(832*u*m._12+528*v*m._22+m._42)/divisor;
            pass&=std::abs(sx-p.X)<.001f&&std::abs(sy-p.Y)<.001f&&std::abs(q.X-u)<.0001f&&std::abs(q.Y-v)<.0001f;
        }
        check(pass&&pr.at(0,0).X<pr.at(1,0).X,"3D projection, upright content and inverse match");
    }
    bool validShapes=true;
    for(int dpi:{96,120,144,192,240})for(int depth=1;depth<=3;depth++)
        for(auto size:{SIZE{1024,640},SIZE{1366,728},SIZE{1920,1040},SIZE{2560,1400},SIZE{3840,2120}}){
            Screen s;s.dpi=dpi;s.work=rect(0,0,size.cx,size.cy);
            if(width(s.work)<s.px(768)||height(s.work)<s.px(510))continue;
            for(int count=1;count<=3;count++)for(int k=0;k<count;k++)for(float open:{0.f,.5f,1.f})
            for(double aspect:{.55,1.,1.6,2.6})for(auto mode:{Left,Both}){
                int w=s.lane(),h=s.pitch(mode),avail=max(s.px(44),min(s.thumb(),s.lane()-s.px(34)));
                auto a=pageShape(w,h,avail,dpi,count,k,aspect,Left,depth,open);
                auto b=pageShape(w,h,avail,dpi,count,k,aspect,Right,depth,open);
                validShapes&=a.box.left>=0&&a.box.top>=0&&a.box.right<=w&&a.box.bottom<=h&&
                    a.box.left+b.box.right==w&&a.box.right+b.box.left==w&&a.box.top==b.box.top;
            }
        }
    check(validShapes,"all three angles and both mirrored stacks stay in bounds across sizes and DPI");
    Options persisted;wchar_t dir[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,dir);
    persisted.path=wstring(dir)+L"\\build\\test-preferences.ini";
    persisted.sides=Right;persisted.depth=3;persisted.motion=false;persisted.speed=135;persisted.outerNear=false;persisted.save();
    Options loaded;loaded.path=persisted.path;loaded.readFile();
    check(loaded.sides==Right&&loaded.depth==3&&loaded.speed==135&&!loaded.motion&&!loaded.first&&!loaded.outerNear,
          "side, depth, direction and speed persist with existing settings");
    WritePrivateProfileString(L"Stage",L"OuterNear",nullptr,loaded.path.c_str());loaded.readFile();
    check(loaded.outerNear&&loaded.sides==Right&&loaded.speed==135&&!loaded.first,"2.0 migration reverses perspective without resetting speed or side");
    WritePrivateProfileString(L"Stage",L"Sides",L"9",loaded.path.c_str());
    WritePrivateProfileString(L"Stage",L"Depth",L"0",loaded.path.c_str());loaded.readFile();
    check(loaded.sides==Both&&loaded.depth==2&&loaded.first,"missing or invalid settings migrate safely");
    Model m;
    for(int k=1;k<=4;k++){
        Item i;i.hwnd=(HWND)intptr_t(k);i.app=k<=2?L"test":k==3?L"notes":L"editor";
        m.add(i,true);
    }
    m.select(&m.items[0]);
    check(m.group(m.active).size()==2&&m.recent().size()==2,"automatic by-application groups");
    m.merge(m.items[2].group,m.active);m.regroup(false);
    check(m.group(m.active).size()==3,"manual group survives policy changes");
    m.detach(&m.items[0]);
    check(m.group(m.active).size()==2&&m.focus!=m.items[0].hwnd,"detach promotes another member");
    m.items[3].available=false;
    check(m.recent().size()==1,"other desktops are excluded");
    Model balance;
    for(int k=1;k<=9;k++){
        Item i;i.hwnd=(HWND)intptr_t(k);balance.add(i,false);
    }
    balance.select(&balance.items[0]);
    auto lists=balance.partition(Both);
    check(lists[0].size()==4&&lists[1].size()==4,"balanced initial sides");
    auto source=balance.group(lists[1][1]).front();
    balance.select(source);auto now=balance.partition(Both);
    check(now[0]==lists[0]&&balance.items[0].side==Right,"switch reuses vacated side without moving the other column");
    balance.assign(balance.items[0].group,Left,true);balance.partition(Both);
    check(balance.items[0].side==Left&&balance.items[0].pinned,"pinned group survives rebalancing");
    for(int dpi:{96,120,144,192,240}){
        Screen s;s.dpi=dpi;s.work=rect(8,40,scaled(1440,dpi),scaled(900,dpi));
        s.full=rect(0,0,scaled(1440,dpi)+8,scaled(900,dpi)+40);
        auto area=s.area(true);auto r=centered(rect(-400,-500,4200,3300),area,true,true);auto p=s.toScreen(s.toWork(r));
        check(EqualRect(&p,&area)&&s.capacity()<=6&&s.pitch()*s.capacity()<=height(s.work),"scaled layout and work-area coordinate round trip");
        auto l=s.area(true,Left),rgt=s.area(true,Right),both=s.area(true,Both);
        check(l.left==both.left&&rgt.right==both.right&&width(l)==width(rgt)&&
            both.left-s.work.left==s.work.right-both.right&&width(both)<width(l),"work-area margins follow the selected sides");
    }
}
void testRails(Manager& app,HWND* f){
    auto& rail=app.rail;auto& s=app.frame;
    auto count=[&](Sides side){
        int n=0;
        for(auto& c:rail.cards)if(c->side==side)n++;
        return n;
    };
    auto anchored=[&](){
        if(rail.cards.empty())return false;
        for(auto& c:rail.cards){
            auto r=bounds(c->overlay);
            if(c->side==Left?r.left!=s.work.left:r.right!=s.work.right)return false;
            auto b=bounds(c->pages[0].view);auto local=c->pages[0].box;
            OffsetRect(&local,r.left,r.top);if(!EqualRect(&b,&local))return false;
        }
        return true;
    };
    auto toggle=[&](int command){SendMessage(app.host,MSG_PANEL,command,0);pump(390);};
    toggle(POSITION_FIRST+2);
    check(count(Left)==0&&count(Right)==s.capacity(Right)&&anchored(),"right-only anchors all native preview windows");
    auto first=bounds(f[0]);auto work=s.area(true,Right);
    check(abs(first.left+first.right-work.left-work.right)<=3,"right-only shifts foreground centre to the left");
    toggle(1);
    check(rail.cards.empty()&&IsWindowVisible(rail.edge[1])&&!IsWindowVisible(rail.edge[0])&&bounds(rail.edge[1]).right==s.work.right,
          "right-only hidden sensor uses right border");
    PostMessage(app.host,MSG_EDGE,Left,0);pump(75);
    check(rail.cards.empty(),"disabled edge cannot reveal cards");
    PostMessage(app.host,MSG_EDGE,Right,0);pump(210);
    check(count(Right)>0&&count(Left)==0,"right edge reveals previews");
    toggle(1);toggle(POSITION_FIRST+1);
    check(count(Left)==s.capacity(Both)&&count(Right)==s.capacity(Both)&&anchored(),"dual rails use independent physical edges");
    auto centeredWindow=bounds(f[0]);
    check(abs(centeredWindow.left+centeredWindow.right-s.work.left-s.work.right)<=3,
        "both sides recenter foreground window on the monitor");
    bool directions=!rail.cards.empty(),gesture=true;
    HWND transferItem=nullptr;
    for(auto& c:rail.cards){
        auto& pr=c->pages[0].shape.project;
        directions&=c->side==Left?pr.d0<pr.d1:pr.d1<pr.d0;
        POINT l{s.work.left+1,s.work.top+250},r{s.work.right-2,s.work.top+250};
        POINT mid{(s.work.right+s.work.left)/2,(s.work.bottom+s.work.top)/2};
        gesture&=c->actionAt(mid,true,false)==MSG_JOIN&&c->actionAt(mid,false,true)==MSG_JOIN&&
                 c->actionAt(mid,false,false)==MSG_PICK&&c->actionAt({s.work.left-1,0},true,false)==0;
        gesture&=c->actionAt(c->side==Left?l:r,true,false)==0&&
                 c->actionAt(c->side==Left?r:l,true,false)==MSG_TRANSFER;
        if(!transferItem&&c->side==Left)transferItem=c->lead;
    }
    check(directions,"left edge tallest on the left and right edge tallest on the right");
    toggle(DIRECTION_FIRST+1);
    bool inside=!rail.cards.empty();
    for(auto& c:rail.cards){
        const auto& p=c->pages[0].shape.project;
        inside&=c->side==Left?p.d0>p.d1:p.d0<p.d1;
    }
    check(inside&&anchored(),"invert direction without moving to a different edge");
    toggle(DIRECTION_FIRST);
    check(app.options.outerNear&&anchored(),"restore outer-near direction");
    check(gesture,"drag gesture distinguishes centre, opposite edge, origin and outside");
    if(transferItem){
        auto originalFocus=app.model.focus;
        SendMessage(app.host,MSG_TRANSFER,(WPARAM)transferItem,Right);pump(350);
        auto member=app.model.get(transferItem);
        check(member&&member->side==Right&&member->pinned&&IsIconic(transferItem)&&originalFocus==app.model.focus,
              "transfer pins to opposite side without changing stage");
        app.command(ACT_AUTO,transferItem);pump(350);
        check(!app.model.get(transferItem)->pinned,"return transferred group to automatic layout");
    }
    for(int setting:{0,2,1}){
        toggle(ANGLE_FIRST+setting);
        bool rotated=true;
        for(auto& c:rail.cards){
            auto pr=c->pages[0].shape.project;
            float k=Projection::depth(float(tiltAngle(setting+1)));
            rotated&=std::abs(max(pr.d0,pr.d1)-(1+k)/(1-k))<.001f;
        }
        check(rotated&&anchored(),"angle control updates perspective without changing edge");
    }
    if(!rail.cards.empty()){
        auto& c=rail.cards.back();
        c->enter();pump(230);
        check(c->open==1.f&&c->pages[0].shape.project.d0==1&&c->pages[0].shape.project.d1==1,
              "hover rotates selected thumbnail to front");
        c->leave();pump(250);
        check(c->open==0.f&&anchored(),"leave returns thumbnail to 3D");
    }
    toggle(1);
    check(IsWindowVisible(rail.edge[0])&&IsWindowVisible(rail.edge[1])&&rail.cards.empty(),
          "dual auto-hide leaves both edge targets and no active thumbnails");
    SendMessage(app.host,MSG_EDGE,Right,0);pump(185);
    check(count(Right)>0&&count(Left)==0&&IsWindowVisible(rail.edge[0]),"right reveal leaves left side hidden");
    SendMessage(app.host,MSG_EDGE,Left,0);pump(185);
    check(count(Left)>0&&count(Right)==0&&IsWindowVisible(rail.edge[1]),"left reveal leaves right side hidden");
    toggle(1);
    app.desk.position(*app.model.get(f[0]),rect(s.work.left,s.work.top+40,480,320));pump(300);app.redraw();
    check(count(Left)==0&&count(Right)>0&&IsWindowVisible(rail.edge[0]),"overlap on the left does not hide right previews");
    app.desk.position(*app.model.get(f[0]),rect(s.work.right-480,s.work.top+40,480,320));pump(300);app.redraw();
    check(count(Right)==0&&count(Left)>0&&IsWindowVisible(rail.edge[1]),"overlap on the right does not hide left previews");
    app.desk.position(*app.model.get(f[0]),centeredWindow);pump(360);app.redraw();pump(300);
    check(count(Left)>0&&count(Right)>0&&anchored(),"both rails return when unobscured");
    app.choose(f[2],false);pump(450);
    auto wide=bounds(f[2]);
    check(wide.left>=s.work.left+s.lane()-10&&wide.right<=s.work.right-s.lane()+10,
        "maximized app fits between both sides");
    toggle(POSITION_FIRST+2);
    check(width(bounds(f[2]))>width(wide),"auto-fit expands again after switching from two sides to one");
    toggle(POSITION_FIRST+1);
    app.choose(f[0],false);pump(420);
    check(rail.cards.size()==size_t(2*s.capacity(Both))&&anchored(),"stable dual layout after repeated settings changes");
}
void speedTests(Manager& app,HWND* f){
    auto& rail=app.rail;auto& panel=app.panel;
    panel.dpi=120;
    auto press=[&](int x,UINT msg){
        SendMessage(panel.window,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,
                    MAKELPARAM(scaled(x,120),scaled(604,120)));
    };
    press(Panel::speedStart,WM_LBUTTONDOWN);press(Panel::rateX(135),WM_MOUSEMOVE);
    check(panel.dragSpeed==135&&app.options.speed==100,"slider previews on drag without writing a preference per frame");
    press(Panel::rateX(135),WM_LBUTTONUP);pump(40);
    check(app.options.speed==135,"release commits a fractional speed");
    SendMessage(panel.window,WM_KEYDOWN,VK_RIGHT,0);pump(40);
    check(app.options.speed==140,"keyboard changes speed in 0.05x increments");
    press(312,WM_LBUTTONDOWN);press(312,WM_LBUTTONUP);pump(40);
    check(app.options.speed==100,"clicking speed label resets to 1x");
    for(int rate:{50,200,100}){
        SendMessage(app.host,MSG_PANEL,SPEED_BASE+rate,0);
        if(rail.cards.empty()){check(false,"missing cards during timing test");break;}
        auto& c=rail.cards.front();
        auto start=GetTickCount64();c->enter();
        while(GetTickCount64()-start<700&&c->open<1.f)pump(3);
        int hover=int(GetTickCount64()-start);
        c->leave();pump(450);
        app.choose(app.model.focus==f[0]?f[1]:f[0],false);
        bool began=app.flight.view!=nullptr;start=GetTickCount64();
        while(GetTickCount64()-start<750&&app.flight.view)pump(4);
        int travel=int(GetTickCount64()-start);
        printf("SPEED %d%% hover=%d ms switch=%d ms expected=%d/%d ms\n",rate,hover,travel,
               app.options.duration(175),app.options.duration(176));
        check(hover>=app.options.duration(175)-8&&hover<app.options.duration(175)+125,
              "measured hover time follows selected rate");
        check(GetSystemMetrics(SM_REMOTESESSION)||(began&&travel>=app.options.duration(176)-8&&travel<app.options.duration(176)+125),
              "measured switch time follows selected rate");
        pump(270);
    }
    if(app.model.focus!=f[0]){app.choose(f[0],false);pump(410);}
    check(instance::ask(app.host,instance::Version)==2&&instance::ask(app.host,instance::Rate)==100&&
          instance::ask(app.host,instance::ShelfMode)==Both,"running version reports active layout and speed");
}
int suite(const wstring& desk){
    policy();
    auto child=launch(L"--fixture",desk);
    if(!child.hProcess)return 3;
    fixturePid=child.dwProcessId;
    HWND f[N]{};
    for(int n=0;n<50;n++){
        pump(80);
        EnumWindows([](HWND w,LPARAM target)->BOOL{
            if(pidOf(w)==fixturePid){
                int k=int((intptr_t)GetProp(w,L"FixtureNo"))-1;
                if(k>=0&&k<N)((HWND*)target)[k]=w;
            }
            return TRUE;
        },(LPARAM)f);
        if(f[0]&&IsWindowVisible(f[0]))break;
    }
    if(!std::all_of(f,f+N,[](HWND w){return w&&IsWindow(w);})){
        printf("Fixture creation failed, error %lu\n",GetLastError());return 4;
    }
    pump(300);RECT original=bounds(f[0]),tools=bounds(f[4]),orig1=bounds(f[1]);
    check(IsIconic(f[3])&&IsZoomed(f[2]),"fixture has minimized and maximized windows");
    Manager app;app.start();app.options.together=false;app.options.sides=Left;app.setEnabled(true);pump(600);
    check(app.model.items.size()==N-1 && !app.model.get(f[4]),"tool windows excluded from inventory");
    check(app.hooks.size()>=5,"WinEvent subscriptions established");
    if(!app.model.get(f[0])||!app.model.get(f[1])){
        printf("Cannot proceed without fixture windows.\n");
        app.stop();PostMessage(f[0],WM_APP+60,0,0);CloseHandle(child.hProcess);return 5;
    }
    if(app.model.focus!=f[0])app.choose(f[0],false);
    pump(400);
    check(!IsIconic(f[0])&&IsIconic(f[1])&&IsIconic(f[2])&&IsIconic(f[3]),"select one while parking background windows");
    check(bounds(f[0]).left>=app.frame.lane()-16,"main window leaves room for thumbnails");
    auto count=app.rail.cards.size();
    check(count>0&&int(count)==app.frame.capacity(),"visible thumbnail count is capped by screen size");
    int dwm=0,direct=0;
    for(auto& c:app.rail.cards){
        if(c->pages[0].thumb)dwm++;
        if(c->pages[0].projected)direct++;
    }
    BOOL comp=FALSE;DwmIsCompositionEnabled(&comp);
    printf("DWM composition=%d thumbnails=%d/%zu, screen=%d x %d DPI=%d\n",comp,dwm,count,width(app.frame.work),height(app.frame.work),app.frame.dpi);
    check(!comp||dwm==int(count),"DWM registration for minimized sources");
    printf("3D pages=%d/%zu\n",direct,count);
    check(!app.rail.device.ready()||direct==int(count),"perspective visuals enabled on compatible systems");
    if(count){
        auto& c=app.rail.cards.front();
        c->enter();pump(510);
        check(c->hover && c->tip && IsWindowVisible(c->overlay),"hover title and composited icon overlay");
        c->leave();pump(220);
        PostMessage(app.host,MSG_WHEEL,1,Left);pump(250);
        check(app.rail.offset[0]==1,"wheel reveals overflow");
    }
    app.systemMotion=true;
    testRails(app,f);
    speedTests(app,f);
    SendMessage(app.host,MSG_PICK,(WPARAM)f[1],0);
    check(!comp||GetSystemMetrics(SM_REMOTESESSION)||app.flight.thumb,"DWM transition starts for a visible source");
    check(!app.rail.device.ready()||GetSystemMetrics(SM_REMOTESESSION)||app.flight.projected.thumb,
          "outgoing window rotates in 3D during transition");
    pump(390);
    check(!app.flight.thumb&&!app.flight.view,"transition resources released on completion");
    check(IsIconic(f[0])&&!IsIconic(f[1])&&app.model.focus==f[1],"switch using a rail command");
    SendMessage(app.host,MSG_JOIN,(WPARAM)f[0],MAKELPARAM(420,330));pump(390);
    check(!IsIconic(f[1])&&!IsIconic(f[0])&&app.model.group(app.model.active).size()==2,"drop into current stage");
    app.command(ACT_TILE);pump(370);
    RECT a=bounds(f[0]),b=bounds(f[1]),both{};
    check(!IntersectRect(&both,&a,&b),"tile two windows");
    app.choose(f[2],false);pump(400);app.choose(f[0],false);pump(390);
    auto anew=bounds(f[0]),bnew=bounds(f[1]);
    check(!IsIconic(f[1])&&EqualRect(&a,&anew)&&EqualRect(&b,&bnew),"group layout survives round trip");
    app.detach(f[0]);pump(390);
    check(IsIconic(f[0])&&!IsIconic(f[1])&&app.model.focus==f[1],"remove a window from a stage");
    app.command(ACT_DESKTOP);pump(370);
    check(!app.model.active&&IsIconic(f[1])&&!app.rail.cards.empty(),"show desktop leaves recent groups visible");
    app.command(ACT_DESKTOP);pump(380);
    check(app.model.active&&!IsIconic(f[1]),"return from desktop");
    app.option(1);pump(350);
    check(app.rail.cards.empty()&&IsWindowVisible(app.rail.edge[0])&&IsWindowVisible(app.rail.edge[1]),"auto-hide frees both columns of previews");
    PostMessage(app.host,MSG_EDGE,Left,0);pump(180);
    check(!app.rail.cards.empty(),"edge reveal");
    app.option(1);pump(370);
    app.option(3);pump(360);
    check(app.model.get(f[0])->group!=app.model.get(f[5])->group,"manual groups take priority over app grouping");
    registerType(testClass,fixtureProc);
    HWND full=CreateWindowEx(WS_EX_TOOLWINDOW,testClass,L"QA fullscreen",WS_POPUP,
              app.frame.full.left,app.frame.full.top,width(app.frame.full),height(app.frame.full),
              nullptr,nullptr,module,nullptr);
    check(full!=nullptr,"fullscreen fixture created in test controller");
    ShowWindow(full,SW_SHOWNOACTIVATE);app.updateForeground(full,false);
    check(app.desk.suspended&&app.rail.cards.empty()&&!IsWindowVisible(app.rail.edge[0])&&!IsWindowVisible(app.rail.edge[1]),"fullscreen releases previews and both edge sensors");
    DestroyWindow(full);app.updateForeground(f[1],false);pump(390);
    check(!app.desk.suspended&&!app.rail.cards.empty(),"rail returns after leaving fullscreen");
    ShowWindowAsync(f[7],SW_SHOWNOACTIVATE);pump(20);app.updateForeground(f[7],false);pump(370);
    check(app.model.focus==f[7]&&IsIconic(f[1]),"focus change from outside the rail selects the new group");
    app.option(5);pump(290);
    if(!app.rail.cards.empty()){
        auto& c=app.rail.cards.front();c->enter();
        check(c->open==1&&c->motion==false,"motion off opens immediately");c->leave();
    }
    auto beforeGdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    auto beforeUser=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
    for(int k=0;k<24;k++){
        app.choose(f[k%2],false);pump(65);
    }
    pump(700);
    auto afterGdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    auto afterUser=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
    printf("SWITCH x24 GDI %lu->%lu USER %lu->%lu\n",beforeGdi,afterGdi,beforeUser,afterUser);
    check(afterGdi<=beforeGdi+5&&afterUser<=beforeUser+6,"no accumulating UI handles after rapid switching");
    app.option(5);pump(420);
    profile(app);
    app.setEnabled(false);pump(600);
    a=bounds(f[0]);b=bounds(f[1]);auto toolNow=bounds(f[4]);
    check(EqualRect(&a,&original)&&EqualRect(&b,&orig1),"restore original positions and dimensions");
    check(!IsIconic(f[2])&&IsZoomed(f[2]),"restore maximized state");
    check(IsIconic(f[3]),"do not restore windows minimized before launch");
    check(EqualRect(&tools,&toolNow)&&!IsIconic(f[4]),"tool window remains untouched");
    check(!app.moveHook&&app.hooks.empty()&&app.rail.cards.empty(),"pause releases event hooks and thumbnail windows");
    app.setEnabled(true);pump(430);app.choose(f[0],false);app.setEnabled(false);pump(390);
    check(!IsIconic(f[1])&&!IsIconic(f[2])&&!IsIconic(f[0])&&!app.flight.view,"pause during an asynchronous switch restores visible windows");
    app.options.together=true;app.setEnabled(true);pump(500);
    check(app.model.get(f[0])->group==app.model.get(f[5])->group,"same executable grouped automatically");
    app.choose(f[1],false);pump(380);
    ShowWindowAsync(f[1],SW_SHOWMINNOACTIVE);pump(430);
    check(IsIconic(f[1])&&!app.model.get(f[1])->parked,"manual minimization stays distinct");
    PostMessage(f[8],WM_CLOSE,0,0);
    for(int k=0;k<25&&app.model.get(f[8]);k++)pump(55);
    if(app.model.get(f[8]))printf("Destroyed valid=%d hooks=%zu busy=%d pending=%d moving=%d suspended=%d\n",
        IsWindow(f[8]),app.hooks.size(),app.rail.busy(),app.syncPending,app.desk.inMove,app.desk.suspended);
    check(!app.model.get(f[8]),"destroyed windows removed by event notification");
    app.stop();pump(400);
    check(IsIconic(f[1])&&IsIconic(f[3]),"exit keeps user-minimized windows minimized");
    PostMessage(f[0],WM_APP+60,0,0);WaitForSingleObject(child.hProcess,1600);CloseHandle(child.hProcess);
    printf("RESULT failures=%d\n",failures);
    return failures?1:0;
}
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    wstring mode=argc>1?argv[1]:L"";
    if(mode==L"--running"){
        HWND w=FindWindow(instance::control,brand);
        if(!w){puts("No StageLite instance");return 1;}
        printf("revision=%lld outerNear=%lld\n",instance::ask(w,instance::Revision),instance::ask(w,instance::OuterNear));
        printf("StageLite pid=%lu version=%lld enabled=%lld sides=%lld angle=%lld speed=%lld%% motion=%lld left=%lld right=%lld 3D=%lld\n",
               pidOf(w),instance::ask(w,instance::Version),instance::ask(w,instance::Enabled),
               instance::ask(w,instance::ShelfMode),instance::ask(w,instance::Angle),instance::ask(w,instance::Rate),
               instance::ask(w,instance::Motion),instance::ask(w,instance::LeftCount),instance::ask(w,instance::RightCount),
               instance::ask(w,instance::DirectCount));
        return instance::ask(w,instance::Version)==2?0:2;
    }
    if(mode.empty()){
        wstring name=L"StageLiteQA_"+std::to_wstring(GetCurrentProcessId());
        HDESK desktop=CreateDesktop(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        if(!desktop){printf("Cannot create isolated test desktop: %lu\n",GetLastError());return 10;}
        auto child=launch(L"--suite "+name,name);if(!child.hProcess){CloseDesktop(desktop);return 11;}
        WaitForSingleObject(child.hProcess,90000);
        DWORD code=0;GetExitCodeProcess(child.hProcess,&code);
        CloseHandle(child.hProcess);CloseDesktop(desktop);return (int)code;
    }
    if(mode==L"--policy"){policy();return failures;}
    module=GetModuleHandle(nullptr);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    gp::GdiplusStartupInput init;ULONG_PTR token=0;gp::GdiplusStartup(&token,&init,nullptr);
    INITCOMMONCONTROLSEX controls{sizeof controls,ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);
    int status=0;
    if(mode==L"--render")status=renderPanel();
    else if(mode==L"--fixture")status=fixtures();
    else if(mode==L"--suite"&&argc==3)status=suite(argv[2]);
    else if(mode==L"--panel"){
        Manager a;a.start();a.setEnabled(true);
        // Make the normally transient tray popup independently targetable in QA.
        SetWindowLongPtr(a.panel.window,GWLP_HWNDPARENT,0);
        SetWindowLongPtr(a.panel.window,GWL_EXSTYLE,WS_EX_APPWINDOW|WS_EX_TOPMOST);
        a.panel.open(a.frame,true);
        for(int t=0;t<1200&&IsWindowVisible(a.panel.window);t++)pump(100);
        a.stop();
    }
    gp::GdiplusShutdown(token);CoUninitialize();return status;
}
