#pragma once
#include <algorithm>
#include <climits>
#include <cstring>

namespace EnvironmentModel {
inline unsigned U16(const unsigned char* p){return p[0]|(p[1]<<8);}
inline int I32(const unsigned char* p){int n;std::memcpy(&n,p,4);return n;}
struct World {
    int map=0,channel=0,minute=720,msPerMinute=10000,sky=0,palette=0;
    unsigned tint=0x4a5a8c;
    bool outdoor=false,enabled=false,frozen=false,hard=false;
};
struct Rule {int damage=100,accuracy=100;};
struct Zone {int x=0,y=0;};
struct Warning {int map=0,sequence=0,delay=0,radius=110,count=0;Zone zones[3];};
inline bool Decode(const unsigned char* p,unsigned n,World& w) {
    if(n!=22||p[0]!=1||U16(p+6)>=1440||p[12]>8||p[13]>26
        ||p[18]>1||p[19]>1||p[20]>1||p[21]>1)return false;
    const int speed=I32(p+8);if(speed<1000||speed>420000||p[5]<1||p[5]>20)return false;
    w.map=I32(p+1);w.channel=p[5];w.minute=U16(p+6);w.msPerMinute=speed;
    w.sky=p[12];w.palette=p[13];w.tint=unsigned(I32(p+14))&0xffffff;
    w.outdoor=p[18]!=0;w.enabled=p[19]!=0;w.frozen=p[20]!=0;w.hard=p[21]!=0;return true;
}
inline bool Decode(const unsigned char* p,unsigned n,int& map,int& oid,Rule& r) {
    if(n!=13||p[0]!=1)return false;
    map=I32(p+1);oid=I32(p+5);r.damage=U16(p+9);r.accuracy=U16(p+11);
    return oid>0&&r.damage>=100&&r.damage<=1000&&r.accuracy>=100&&r.accuracy<=300;
}
inline bool Decode(const unsigned char* p,unsigned n,Warning& w) {
    if(n<14||p[0]!=1||p[13]>3||n!=14+p[13]*8)return false;
    w.map=I32(p+1);w.sequence=I32(p+5);w.delay=U16(p+9);w.radius=U16(p+11);w.count=p[13];
    if(w.delay<500||w.delay>10000||w.radius<30||w.radius>300)return false;
    for(int i=0;i<w.count;++i){w.zones[i].x=I32(p+14+i*8);w.zones[i].y=I32(p+18+i*8);}
    return true;
}
inline float Night(float minute) {
    if(minute<300||minute>=1140)return 1;
    if(minute<420)return (420-minute)/120;
    if(minute<1020)return 0;
    return (minute-1020)/120;
}
inline int Scale(int value,int percent) {
    if(value<=0||percent==100)return value; // native MISS/guard sentinels are never converted into hits
    return int((std::min)(static_cast<long long>(INT_MAX),(static_cast<long long>(value)*percent+50)/100));
}
inline unsigned Tint(unsigned original,unsigned rgb,float strength) {
    unsigned result=original&0xff000000;
    strength=(std::max)(0.f,(std::min)(1.f,strength));
    for(unsigned shift:{0u,8u,16u}) {
        float factor=1.f-strength+strength*((rgb>>shift)&255)/255.f;
        result|=unsigned(((original>>shift)&255)*factor+.5f)<<shift;
    }
    return result;
}
}
