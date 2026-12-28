#include "../src/rail.h"
#include <d3d11.h>
#include <winstring.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <cstdio>
namespace capture=ABI::Windows::Graphics::Capture;
namespace direct=ABI::Windows::Graphics::DirectX;
namespace graphic=ABI::Windows::Graphics;
using Access=Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
using Close=ABI::Windows::Foundation::IClosable;
namespace {
void dispatch(int ms){
    auto end=GetTickCount64()+ms;
    do{
        MSG msg{};
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}
        auto now=GetTickCount64();if(now>=end)break;
        MsgWaitForMultipleObjects(0,nullptr,FALSE,DWORD(end-now),QS_ALLINPUT);
    }while(true);
}
template<class T>
HRESULT factory(const wchar_t* name,ComPtr<T>& out){
    HSTRING str{};HRESULT hr=WindowsCreateString(name,(UINT32)wcslen(name),&str);
    if(SUCCEEDED(hr))hr=RoGetActivationFactory(str,IID_PPV_ARGS(out.GetAddressOf()));
    WindowsDeleteString(str);return hr;
}
template<class T>
void finish(ComPtr<T>& object){
    ComPtr<Close> close;
    if(object&&SUCCEEDED(object.As(&close)))close->Close();
    object.Reset();
}
#define CHECK_HR(op) do {HRESULT hr_=(op);if(FAILED(hr_)){printf("error at %d: %08lx\n",__LINE__,hr_);return false;}} while(0)
struct Pixels {
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<direct::Direct3D11::IDirect3DDevice> bridge;
    ComPtr<IGraphicsCaptureItemInterop> interop;
    ComPtr<capture::IDirect3D11CaptureFramePoolStatics2> poolFactory;
    ComPtr<capture::IDirect3D11CaptureFramePool> pool;
    ComPtr<capture::IGraphicsCaptureSession> session;
    ComPtr<capture::IDirect3D11CaptureFrame> frame;
    ~Pixels(){stop();}
    void stop(){finish(frame);finish(session);finish(pool);}
    bool init(){
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> wrapped;
        CHECK_HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                  nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,&context));
        CHECK_HR(d3d.As(&dxgi));
        CHECK_HR(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),&wrapped));
        CHECK_HR(wrapped.As(&bridge));
        CHECK_HR(factory(L"Windows.Graphics.Capture.GraphicsCaptureItem",interop));
        CHECK_HR(factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool",poolFactory));
        return true;
    }
    // The test reads back only the thumbnail host created in this process.
    // It never opens a capture item for another app or for a display.
    bool take(HWND host,const wchar_t* filename,vector<DWORD>& data,int& w,int& h){
        if(pidOf(host)!=GetCurrentProcessId()||classOf(host)!=cardType)return false;
        ComPtr<capture::IGraphicsCaptureItem> item;
        CHECK_HR(interop->CreateForWindow(host,IID_PPV_ARGS(item.GetAddressOf())));
        graphic::SizeInt32 size{};
        CHECK_HR(item->get_Size(&size));
        printf("CaptureItem %dx%d\n",size.Width,size.Height);
        if(size.Width<=0||size.Height<=0){
            size.Width=width(bounds(host));size.Height=height(bounds(host));
        }
        CHECK_HR(poolFactory->CreateFreeThreaded(bridge.Get(),direct::DirectXPixelFormat_B8G8R8A8UIntNormalized,
                                                2,size,&pool));
        CHECK_HR(pool->CreateCaptureSession(item.Get(),&session));
        CHECK_HR(session->StartCapture());
        for(int i=0;i<70&&!frame;i++){dispatch(16);CHECK_HR(pool->TryGetNextFrame(&frame));}
        if(!frame){printf("No frame available\n");stop();return false;}
        ComPtr<direct::Direct3D11::IDirect3DSurface> surface;
        ComPtr<Access> access;ComPtr<ID3D11Texture2D> gpu,cpu;
        CHECK_HR(frame->get_Surface(&surface));CHECK_HR(surface.As(&access));
        CHECK_HR(access->GetInterface(IID_PPV_ARGS(gpu.GetAddressOf())));
        D3D11_TEXTURE2D_DESC desc{};gpu->GetDesc(&desc);
        desc.BindFlags=desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        CHECK_HR(d3d->CreateTexture2D(&desc,nullptr,&cpu));context->CopyResource(cpu.Get(),gpu.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        CHECK_HR(context->Map(cpu.Get(),0,D3D11_MAP_READ,0,&mapped));
        w=int(desc.Width);h=int(desc.Height);
        data.resize(w*h);
        for(int row=0;row<h;row++)
            memcpy(data.data()+row*w,(BYTE*)mapped.pData+mapped.RowPitch*row,w*4);
        context->Unmap(cpu.Get(),0);stop();
        gp::Bitmap copy(w,h,w*4,PixelFormat32bppARGB,(BYTE*)data.data());
        const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        return copy.Save(filename,&png,nullptr)==gp::Ok;
    }
};
LRESULT CALLBACK grid(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    if(msg!=WM_PAINT)return DefWindowProc(win,msg,wp,lp);
    PAINTSTRUCT ps{};auto dc=BeginPaint(win,&ps);
    RECT r{};GetClientRect(win,&r);
    for(int i=0;i<6;i++)for(int j=0;j<4;j++){
        auto cell=rect(i*width(r)/6,j*height(r)/4,(i+1)*width(r)/6-i*width(r)/6,(j+1)*height(r)/4-j*height(r)/4);
        auto brush=CreateSolidBrush(RGB(250-i*38,65+j*48,40+i*40));
        FillRect(dc,&cell,brush);DeleteObject(brush);
        FrameRect(dc,&cell,(HBRUSH)GetStockObject(WHITE_BRUSH));
        wchar_t letter[2]={wchar_t(L'A'+i),0};
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        DrawText(dc,letter,1,&cell,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
    }
    EndPaint(win,&ps);return 0;
}
int run(){
    registerType(L"StageLite.Grid",grid);
    registerType(cardType,DefWindowProc);
    DWORD ex=WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE;
    auto source=CreateWindowEx(ex,L"StageLite.Grid",L"StageLite grid",WS_POPUP|WS_MINIMIZEBOX,
                               288,104,600,400,nullptr,nullptr,module,nullptr);
    if(!source)return 12;
    excludeFromPeek(source);
    ShowWindow(source,SW_SHOWNOACTIVATE);UpdateWindow(source);
    dispatch(130);
    ShowWindow(source,SW_SHOWMINNOACTIVE);dispatch(320);
    PerspectiveDevice d;Page page;
    PageShape shape{{0,0,180,166},Projection(180,166,Left,40),12};
    Pixels pixels;
    if(!pixels.init())return 14;
    int failed=0;
    for(int i=0;i<4;i++){
        if(i==3){page.release();d.reset();d.checked=true;}
        shape.project=Projection(180,166,i==0||i==3?Left:Right,i==2?0.f:40.f);
        page.configure(d,nullptr,nullptr,source,shape,0);
        HWND view=page.view;
        if(!view||!page.thumb)return 13;
        printf("direct=%d status=%08lx texture=%dx%d source=%ldx%ld bands=%zu\n",page.projected,
               page.shared.status,page.shared.tw,page.shared.th,page.native.cx,page.native.cy,page.strips.size());
        SetWindowPos(view,HWND_TOPMOST,310,80,180,166,SWP_SHOWWINDOW|SWP_NOACTIVATE);
        if(d.dcomp)d.dcomp->WaitForCommitCompletion();
        DwmFlush();dispatch(140);
        vector<DWORD> data;int w=0,h=0;
        auto name=L"build/grid-"+std::to_wstring(i)+L".png";
        for(int trial=0;trial<3;trial++){
            if(!pixels.take(view,name.c_str(),data,w,h))return 16;
            if((data[w*h/2+w/2]>>24)==255)break;
            dispatch(100);
        }
        printf("frame=%d (%dx%d) samples=%08lx %08lx %08lx\n",i,w,h,data[w*h/2+w/7],data[w*h/2+w/2],data[w*h/2+w*6/7]);
        int matched=0;
        for(int x=0;x<6;x++)for(int y=0;y<4;y++){
            auto p=shape.project.at((x+.30f)/6,(y+.27f)/4);
            auto pixel=data[(int)p.Y*w+int(p.X)];
            if((pixel>>24)>225&&abs(int((pixel>>16)&255)-(250-x*38))<24&&
               abs(int((pixel>>8)&255)-(65+y*48))<24&&abs(int(pixel&255)-(40+x*40))<24)matched++;
        }
        printf("%s: %d/24 projected cell colors\n",matched==24?"PASS":"FAIL",matched);
        if(matched!=24)failed++;
        if(i<3){
            bool l=(data[14*w+12]>>24)>190,r=(data[14*w+w-13]>>24)>190;
            bool outline=(i==0?l&&!r:i==1?!l&&r:l&&r);
            if(!outline)failed++;
            printf("%s: perspective edge orientation\n",outline?"PASS":"FAIL");
        }
    }
    page.release();DestroyWindow(source);
    return failed;
}
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc!=2||wcscmp(argv[1],L"--preview")){
        puts("Run with --preview to briefly show a generated grid and validate this program's own thumbnails.");
        return 0;
    }
    module=GetModuleHandle(nullptr);
    RoInitialize(RO_INIT_MULTITHREADED);
    gp::GdiplusStartupInput init;ULONG_PTR token=0;gp::GdiplusStartup(&token,&init,nullptr);
    int status=run();gp::GdiplusShutdown(token);RoUninitialize();
    return status;
}
