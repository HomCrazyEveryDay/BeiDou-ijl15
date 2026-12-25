#pragma once

namespace ChairCases {
static void __fastcall Set(void* user,void*,int id) {
    *reinterpret_cast<int*>(static_cast<BYTE*>(user)+kActiveChairOffset)=id;
}
static void __fastcall Refresh(void*,void*,int) {}
static void __fastcall Update(void*,void*) {}

inline void CheckJanuary(Factory factory,void* manager) {
    using namespace ModernChairResources;
    void** table=graphMethods;
    void* graphics=&table;
    g_chairGraphics=&graphics;
    g_chairResourceManager=&manager;
    g_setActivePortableChair=reinterpret_cast<SetActivePortableChair>(Set);
    g_refreshAvatar=reinterpret_cast<RefreshAvatar>(Refresh);
    g_userUpdate=reinterpret_cast<CUserUpdate>(Update);
    BYTE user[4][0x2b00]{};
    Layer owners[4]{};
    Object feet[4];
    auto move=[&](int i,int x,int y=-200){ChairMountPose::Move(feet[i].p,x,y);};
    for(int i=0;i<4;++i) {
        owners[i].table=layerMethods;
        feet[i].p=New(factory,L"Shape2D#Vector2D",VectorIID()).detach();
        move(i,1000+i*50);
        *reinterpret_cast<void**>(user[i]+0x11a4)=feet[i].p;
        *reinterpret_cast<void**>(user[i]+0x1150)=&owners[i];
        *reinterpret_cast<unsigned*>(user[i]+0x11a8)=100+i;
    }
    Layer rear{layerMethods},front{layerMethods},other{layerMethods};
    rear.flip=front.flip=other.flip=owners[0].flip=1;
    *reinterpret_cast<void**>(user[0]+0x26fc+0x14)=&rear;
    *reinterpret_cast<void**>(user[0]+0x26fc+0x20)=&front;
    *reinterpret_cast<void**>(user[0]+0x26fc+0x38)=&other;
    auto sit=[&](int i,int id){SetActivePortableChairHook(user[i],nullptr,id);};
    auto state=[&](int i)->ChairState& {return g_chairs.at(user[i]+0x88);};
    sit(0,NewYearEgg);
    const auto egg=state(0).settings;
    Require(egg.stand1 && egg.sitLeft && egg.weapon && egg.effect,"egg split info flags");
    Require(!rear.flip && !front.flip && !other.flip && owners[0].flip==1,"egg corrects native layers, not movement");
    int facing=0;
    Require(!EggPose(user[0]+0x88,egg,L"jump",&facing) && !facing,"non-chair actions unaffected");
    Require(EggPose(user[0]+0x88,egg,L"sit",&facing) && facing==1,"source stand1 and left facing on sit");
    rear.flip=1;CUserUpdateHook(user[0],nullptr);
    Require(!rear.flip,"layer rebuilt while sitting also unmirrored");
    sit(0,0);
    Require(g_chairs.empty(),"dismount drops pose");
    rear.flip=1;
    auto show=[&](int i)->ChairFireworks::Show& {
        Require(state(i).fireworks!=nullptr,"festival animation attached");
        return *state(i).fireworks;
    };
    auto tick=[&](int n) {
        for(int i=n-1;i>=0;--i)CUserUpdateHook(user[i],nullptr);
        g_lastRowUpdate=GetTickCount()-100;
        for(int i=0;i<n;++i)CUserUpdateHook(user[i],nullptr);
    };
    sit(0,Fireworks);tick(1);
    Require(rear.flip && state(0).settings.spacing.gap==60 && state(0).settings.spacing.spans==std::array<int,5>{35,61,121,201,301},"other chairs stay mirrored; CMS distance fields decoded");
    auto spark=static_cast<Layer*>(show(0).spark.p);
    Require(spark && spark->frames==14 && spark->delays[0]==1000 && spark->animations==1 && spark->flip==1 &&
            spark->z==3 && spark->origin==feet[0].p && !show(0).group.p,"solo spark only");
    for(int i=1;i<14;++i)Require(spark->delays[i]==180,"original spark timing");
    owners[0].flip=0;
    for(int n=2;n<=4;++n) {
        sit(n-1,Fireworks);tick(n);
        auto layer=static_cast<Layer*>(show(0).group.p);
        Require(layer && show(0).playing==n && !layer->flip && layer->frames==18 && Int(layer->origin,0x20)==1000+25*(n-1) &&
                Int(layer->origin,0x28)==-220 && live==n+1,"one centered row animation, original 18 frames per level");
        for(auto delay:layer->delays)Require(delay==200,"group animation timing");
        tick(n);
        Require(layer==show(0).group.p && spark==show(0).spark.p && !spark->flip,"stable playback across updates and facing");
    }
    move(3,1161);tick(4);
    Require(show(0).playing==3 && !show(3).group.p,"61px gap splits a row");
    move(3,1150);move(2,1100,-140);tick(4);
    Require(show(0).playing==2 && !show(2).group.p,"separate platforms do not join");
    move(2,1100);owners[1].visible=0;tick(4);
    Require(!show(1).spark.p && !show(0).group.p && show(2).playing==2,"hidden player cannot bridge a row");
    owners[1].visible=1;tick(4);
    Require(show(0).playing==4 && live==5,"visible row recovers");
    move(0,1200);tick(4);
    Require(!show(0).group.p && show(1).playing==4 && live==5,"leftmost owner changes with no duplicate show");
    move(0,1000);tick(4);
    Require(show(0).playing==4 && !show(1).group.p,"original row order restored");
    sit(3,0);sit(2,0);move(1,1034);tick(2);
    Require(!show(0).group.p && live==2,"overlapping seats stay solo");
    move(1,1035);tick(2);Require(show(0).playing==2,"first span boundary inclusive");
    move(1,1060);tick(2);Require(show(0).playing==2,"maxDX inclusive");
    Set(user[1],nullptr,0);CUserUpdateHook(user[1],nullptr);tick(1);
    Require(!show(0).group.p && live==1,"native cancellation releases both group and departing spark");
    sit(0,0);
    Require(live==0 && g_chairs.empty(),"all chair layers released");
    std::puts("PASS January chairs: egg pose and facing; solo 14 frames, levels 2/3/4 x 18 frames, row boundaries, visibility, dismount");
}
}
