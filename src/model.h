#pragma once
#include "base.h"

using Group=unsigned long long;
using Icon=std::shared_ptr<HICON__>;
struct Item {
    HWND hwnd{};
    DWORD pid{};
    wstring app,title;
    Icon icon;
    Group group=0;
    uint64_t when=0;
    WINDOWPLACEMENT original{};
    RECT last{};
    bool available=true;  // belongs to the current virtual desktop
    bool manual=false;    // user explicitly assigned a group
    bool optedIn=false;   // explicit approval of this HWND only
    bool previewOnly=false; // no automatic window operations across integrity levels
    bool dismissed=false; // still tracked for restore, omitted only from the shelf
    bool parked=false;    // minimized by us, never inferred from IsIconic alone
    bool fitted=false;
    bool changed=false;
    bool maximized=false;
    bool autoMax=false;
    Sides side=0;
    bool pinned=false;
    bool valid() const {return IsWindow(hwnd) && pidOf(hwnd)==pid;}
};
struct Model {
    vector<Item> items;
    Group active=0,counter=0;
    uint64_t clock=0;
    HWND focus=nullptr;
    Item* get(HWND w){
        for(auto& i:items)if(i.hwnd==w)return &i;
        return nullptr;
    }
    vector<Item*> ordered(){
        vector<Item*> v;
        for(auto& i:items)if(i.available&&!i.dismissed)v.push_back(&i);
        std::stable_sort(v.begin(),v.end(),[](Item* a,Item* b){return a->when>b->when;});
        return v;
    }
    vector<Item*> group(Group key){
        auto v=ordered();
        v.erase(std::remove_if(v.begin(),v.end(),[key](Item* i){return i->group!=key;}),v.end());
        return v;
    }
    vector<Group> recent(){
        vector<Group> v;
        for(auto i:ordered())if(i->group!=active&&std::find(v.begin(),v.end(),i->group)==v.end())
            v.push_back(i->group);
        return v;
    }
    // Windows hides owned windows while their owner is minimized, and the
    // taskbar lists them under the owner's button. An owned window and its
    // tracked owner therefore must always share a stage, independent of
    // app grouping or manual sets.
    Item* ownerItem(HWND w){
        int depth=0;
        for(HWND o=GetWindow(w,GW_OWNER);o&&depth<32;o=GetWindow(o,GW_OWNER),++depth)
            if(auto m=get(o);m&&m->available)return m;
        return nullptr;
    }
    Item* familyRoot(Item* i){
        for(int depth=0;depth<32;++depth){
            auto o=ownerItem(i->hwnd);
            if(!o||o==i)break;
            i=o;
        }
        return i;
    }
    vector<Item*> family(Item* i){
        vector<Item*> v;auto r=familyRoot(i);
        for(auto& m:items)if(m.available&&familyRoot(&m)==r)v.push_back(&m);
        return v;
    }
    static bool ownedBy(HWND w,HWND owner){
        int depth=0;
        for(HWND o=GetWindow(w,GW_OWNER);o&&depth<32;o=GetWindow(o,GW_OWNER),++depth)
            if(o==owner)return true;
        return false;
    }
    Group familyGroup(const Item& add){
        if(add.previewOnly)return 0;
        if(auto o=ownerItem(add.hwnd);o&&o->group&&!o->previewOnly)return o->group;
        // An owner discovered after its owned windows joins them.
        for(auto& i:items)
            if(&i!=&add&&i.available&&i.group&&!i.previewOnly&&ownedBy(i.hwnd,add.hwnd))return i.group;
        return 0;
    }
    Group newGroup(const Item& add,bool together){
        if(auto g=familyGroup(add))return g;
        if(together && !add.app.empty()&&!add.previewOnly)
            for(auto& i:items)
                if(&i!=&add && i.available && i.group && !i.manual && !i.previewOnly&&i.app==add.app)return i.group;
        return ++counter;
    }
    void add(Item i,bool together){
        i.group=newGroup(i,together);
        for(auto& member:items)if(member.group==i.group){
            i.side=member.side;i.pinned=member.pinned;break;
        }
        i.when=++clock;items.push_back(std::move(i));
    }
    void assign(Group id,Sides side,bool pin=false){
        for(auto& i:items)if(i.group==id){i.side=side;i.pinned=pin;}
    }
    // Grouping can combine unrelated apps. Dismiss the front app on this
    // card only. All HWNDs stay tracked, so a rescan cannot recreate the card.
    bool dismiss(HWND lead){
        auto target=get(lead);
        if(!target||!target->available||target->dismissed||target->group==active)return false;
        auto members=group(target->group);
        if(members.empty()||members.front()!=target)return false;
        for(auto i:members)if(i==target||(!target->app.empty()&&i->app==target->app))
            i->dismissed=true;
        return true;
    }
    void returnApp(Item& target){
        for(auto& i:items)if(i.available&&i.group==target.group&&
            (&i==&target||(!target.app.empty()&&i.app==target.app)))i.dismissed=false;
    }
    void select(Item* i){
        // When a window is taken off a shelf, the outgoing group takes the
        // vacant slot. Pinned groups always retain their own edge.
        auto prior=get(focus);
        if(i&&prior&&i->group!=active&&i->side&&!prior->pinned)assign(active,i->side);
        active=i?i->group:0;focus=i?i->hwnd:nullptr;
        if(i)i->when=++clock;
    }
    using Lists=std::array<vector<Group>,2>;
    Lists partition(Sides sides){
        Lists lists;
        auto keys=recent();
        if(sides!=Both){
            lists[sideIndex(sides)]=std::move(keys);return lists;
        }
        int load[2]{};
        vector<Item*> leaders;
        for(auto id:keys){
            auto item=group(id).front();
            leaders.push_back(item);
            if(item->side)++load[sideIndex(item->side)];
        }
        for(auto item:leaders)if(!item->side){
            Sides slot=load[0]<=load[1]?Left:Right;
            assign(item->group,slot);++load[sideIndex(slot)];
        }
        // Only move an unpinned group when a close/open leaves an imbalance.
        for(auto it=leaders.rbegin();it!=leaders.rend()&&std::abs(load[0]-load[1])>1;++it){
            auto item=*it;
            Sides heavy=load[0]>load[1]?Left:Right;
            if(item->side!=heavy||item->pinned)continue;
            assign(item->group,otherSide(heavy));
            --load[sideIndex(heavy)];++load[sideIndex(item->side)];
        }
        for(auto item:leaders)lists[sideIndex(item->side)].push_back(item->group);
        return lists;
    }
    void regroup(bool together){
        // Automatic grouping never destroys a manually constructed work set.
        for(auto& i:items)if(i.available&&!i.manual)i.group=0;
        for(auto& i:items)if(i.available&&!i.manual)i.group=newGroup(i,together);
        for(auto& i:items)if(i.available&&!i.previewOnly){
            auto r=familyRoot(&i);
            if(r!=&i&&!r->previewOnly)i.group=r->group;
        }
        for(auto i:ordered()){
            auto list=group(i->group);
            if(list.empty()||list.front()!=i)continue;
            auto pin=std::find_if(list.begin(),list.end(),[](Item* v){return v->pinned;});
            auto lead=pin==list.end()?i:*pin;
            assign(i->group,lead->side,lead->pinned);
        }
        if(auto i=get(focus))active=i->group;
    }
    void merge(Group from,Group to){
        if(!from||!to||from==to)return;
        for(auto& i:items)if(i.previewOnly&&(i.group==from||i.group==to))return;
        auto keep=group(to);if(keep.empty())return;
        auto side=keep.front()->side;bool pinned=keep.front()->pinned;
        for(auto& i:items)if(i.available&&(i.group==from||i.group==to)){
            i.manual=true;i.group=to;i.side=side;i.pinned=pinned;
        }
        if(active==from)active=to;
    }
    void detach(Item* i){
        if(!i||group(i->group).size()<2)return;
        // Move the whole owner family. Splitting it would leave the owned
        // windows hidden as soon as the owner is parked.
        auto members=family(i);
        if(group(i->group).size()<=members.size())return;
        Group id=++counter;bool focused=false;
        for(auto m:members){
            m->manual=true;m->group=id;m->pinned=false;m->side=0;
            focused|=m->hwnd==focus;
        }
        i->when=++clock;
        if(focused) {
            auto rest=group(active);
            select(rest.empty()?nullptr:rest.front());
        }
    }
    void split(Group id){
        auto members=group(id);
        for(auto i:members)if(familyRoot(i)==i){i->group=++counter;i->manual=true;}
        for(auto i:members)if(auto r=familyRoot(i);r!=i){i->group=r->group;i->manual=true;}
        if(auto i=get(focus))active=i->group;
    }
};

inline RECT centered(RECT src,RECT area,bool maximized,bool resize,int offset=0){
    int w=width(src), h=height(src);
    if(maximized&&resize){ w=width(area);h=height(area); }
    if(resize){ w=min(w,width(area));h=min(h,height(area)); }
    int x=area.left+max(0,(width(area)-w)/2+offset);
    int y=area.top+max(0,(height(area)-h)/2+offset);
    return rect(min(x,int(area.right)-w),max(int(area.top),min(y,int(area.bottom)-h)),w,h);
}
inline RECT nearDrop(RECT s,RECT area,POINT p){
    int w=width(s),h=height(s);
    int x=clamp(int(p.x)-w/2,int(area.left),max(int(area.left),int(area.right)-w));
    int y=clamp(int(p.y)-h/2,int(area.top),max(int(area.top),int(area.bottom)-h));
    return rect(x,y,w,h);
}
