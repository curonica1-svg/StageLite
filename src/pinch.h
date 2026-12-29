#pragma once
#include "base.h"

// Two-finger recognition is local to the thumbnail under the cursor. No
// global hook, raw HID polling or capture of input sent to other applications.
struct Pinch {
    using Register=BOOL(WINAPI*)(HWND,BOOL);
    using Frame=BOOL(WINAPI*)(UINT32,UINT32*,POINTER_TOUCH_INFO*);
    struct Api {
        HMODULE lib=GetModuleHandle(L"user32.dll");
        Register enable=(Register)(void*)GetProcAddress(lib,"RegisterTouchpadCapableWindow");
        Frame frame=(Frame)(void*)GetProcAddress(lib,"GetPointerFrameTouchpadInfo");
    };
    static const Api& api(){static const Api a{};return a;}
    static bool enable(HWND w,bool on){
        if(!w)return false;
        bool registered=api().enable&&api().frame&&api().enable(w,on);
        GESTURECONFIG zoom{GID_ZOOM,on?GC_ZOOM:0u,on?0u:GC_ZOOM};
        SetGestureConfig(w,0,1,&zoom,sizeof zoom);
        return registered;
    }
    static HWND hit(){
#ifdef STAGELITE_QA
        // The isolated test desktop cannot own the user's physical pointer.
        if(fixtureHit)return fixtureHit;
#endif
        return WindowFromPoint(mouse());
    }
#ifdef STAGELITE_QA
    static inline HWND fixtureHit=nullptr;
#endif
    double initial=0;
    POINT center{};
    UINT32 first=0,second=0;
    bool done=false;
    int wheelTotal=0;
    ULONGLONG wheelAt=0,frameAt=0;
    void reset(){initial=0;first=second=0;done=false;}
    bool scale(double distance,bool begin,POINT midpoint={},bool checkMotion=false){
        if(distance<=0){reset();return false;}
        if(begin||initial<=0){
            initial=distance;center=midpoint;done=false;return false;
        }
        if(done)return false;
        // Ignore pinch-out then release, and translations with a small change
        // in finger spacing. A deliberate inward movement fires only once.
        if(distance>=initial*1.15){done=true;return false;}
        if(distance>initial*.78)return false;
        if(checkMotion){
            double drift=std::hypot(double(midpoint.x-center.x),double(midpoint.y-center.y));
            if(initial<450||initial-distance<240||drift>initial*.45)return false;
        }
        done=true;return true;
    }
    bool contacts(const POINTER_TOUCH_INFO* fingers,UINT32 count){
        if(count!=2){reset();return false;}
        auto a=fingers[0].pointerInfo,b=fingers[1].pointerInfo;
        if(a.pointerId>b.pointerId)std::swap(a,b);
        if(a.pointerType!=PT_TOUCHPAD||b.pointerType!=PT_TOUCHPAD||
           !((a.pointerFlags&b.pointerFlags)&POINTER_FLAG_INCONTACT)||
           ((a.pointerFlags|b.pointerFlags)&(POINTER_FLAG_UP|POINTER_FLAG_CANCELED))){
            reset();return false;
        }
        bool begin=a.pointerId!=first||b.pointerId!=second;
        first=a.pointerId;second=b.pointerId;
        auto p=a.ptHimetricLocation,q=b.ptHimetricLocation;
        return scale(std::hypot(double(p.x-q.x),double(p.y-q.y)),begin,
                     {(p.x+q.x)/2,(p.y+q.y)/2},true);
    }
    bool pointer(UINT32 id){
        POINTER_INPUT_TYPE type{};
        if(!api().frame||!GetPointerType(id,&type)||type!=PT_TOUCHPAD)return false;
        POINTER_TOUCH_INFO fingers[5]{};UINT32 count=5;
        if(!api().frame(id,&count,fingers)){reset();return false;}
        frameAt=GetTickCount64();
        return contacts(fingers,count);
    }
    bool wheel(int delta,ULONGLONG now){
        // DefWindowProc can also convert a native pinch to Ctrl+Wheel.
        if(frameAt&&now-frameAt<320)return false;
        if(now-wheelAt>350||delta>=0)wheelTotal=0;
        wheelAt=now;
        if(delta>=0)return false;
        wheelTotal+=delta;
        if(wheelTotal>-WHEEL_DELTA)return false;
        wheelTotal=0;return true;
    }
};
struct PinchGuard{
    ULONGLONG until=0;
    bool accept(ULONGLONG now){
        // A held gesture must never flow through to the next card that
        // slides into the same screen position.
        bool ok=now>=until;
        until=now+750;
        return ok;
    }
};
