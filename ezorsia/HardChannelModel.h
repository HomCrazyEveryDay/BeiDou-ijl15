#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace HardChannelModel {
struct View {
    const char* data=nullptr;unsigned size=0;
    View()=default;
    View(const char* text):data(text),size(static_cast<unsigned>(std::strlen(text))){}
    View(const char* text,unsigned length):data(text),size(length){}
};
struct Channels {
    unsigned count=0;
    std::array<unsigned char,20> ids{};
    uint32_t hardSlots=0;
};
struct List { unsigned world=0; Channels channels; };
struct Reader {
    const unsigned char* p; unsigned n;
    bool Skip(unsigned size){if(size>n)return false;p+=size;n-=size;return true;}
    bool Byte(unsigned& out){if(!n)return false;out=*p;return Skip(1);}
    bool String(View& out){
        if(n<2)return false;
        unsigned size=p[0]|(p[1]<<8);Skip(2);
        if(size>n)return false;
        out={reinterpret_cast<const char*>(p),size};return Skip(size);
    }
};
inline bool EndsWith(View name,View suffix){
    return name.size>=suffix.size&&std::memcmp(name.data+name.size-suffix.size,suffix.data,suffix.size)==0;
}
inline bool HardName(View name){
    // Existing server i18n Environment.channelSuffix, in its two supported
    // locales. GBK is the game wire encoding; UTF-8 also supports diagnostics.
    return EndsWith(name," \xb8\xdf\xc4\xd1\xa1\xa4\xcd\xbb\xcf\xae")
        ||EndsWith(name," \xe9\xab\x98\xe9\x9a\xbe\xc2\xb7\xe7\xaa\x81\xe8\xa2\xad")
        ||EndsWith(name," Hard \xa1\xa4 Ambush")
        ||EndsWith(name," Hard \xc2\xb7 Ambush")
        ||EndsWith(name," Hard ? Ambush"); // en-US wire charset is US-ASCII.
}
inline bool Decode(const unsigned char* bytes,unsigned length,List& out){
    if(!bytes||length<7||bytes[4]!=0x0a||bytes[5]!=0)return false;
    Reader r{bytes+6,length-6};List result;View name;unsigned flag;
    if(!r.Byte(result.world)||result.world==255||!r.String(name)||!r.Byte(flag)
        ||!r.String(name)||!r.Skip(5)||!r.Byte(result.channels.count)||result.channels.count>20)return false;
    uint32_t seen=0;
    for(unsigned slot=0;slot<result.channels.count;++slot){
        unsigned ignored,id,adult;
        if(!r.String(name)||!r.Skip(4)||!r.Byte(ignored)||!r.Byte(id)||id>=20
            ||!r.Byte(adult)||adult>1||(seen&(1u<<id)))return false;
        seen|=1u<<id;result.channels.ids[slot]=static_cast<unsigned char>(id);
        if(HardName(name))result.channels.hardSlots|=1u<<slot;
    }
    // Standard server-list balloon entries follow the channel list.
    if(r.n<2)return false;
    unsigned balloons=r.p[0]|(r.p[1]<<8);r.Skip(2);
    if(balloons>256)return false;
    for(unsigned i=0;i<balloons;++i)if(!r.Skip(4)||!r.String(name))return false;
    if(r.n)return false;
    out=result;return true;
}
struct Rect {int x,y,w,h;};
inline Rect Cell(bool login,unsigned slot){
    return login?Rect{35+int(slot%4)*94,57+int(slot/4)*32,92,30}
        :Rect{9+int(slot%6)*70,67+int(slot/6)*21,68,20};
}
inline Rect Badge(bool login,unsigned slot){
    auto r=Cell(login,slot);
    // Native change-channel digits start at cell.x+8 and are at most 25px
    // wide (CH.10--CH.20). Reserve 3px before the compact ribbon at x+36.
    // Login repaints its whole background; its ribbon ends above the gauge.
    return login?Rect{r.x+52,r.y-3,40,20}:Rect{r.x+36,r.y+1,32,18};
}
}
