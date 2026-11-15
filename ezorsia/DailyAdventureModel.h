#pragma once
#include <array>
#include <string>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace DailyAdventureModel {
constexpr unsigned Magic=0x4144,Receive=0x1017,Send=0x1009;
constexpr int PanelHeight=344,ButtonWidth=102,ButtonHeight=32,ButtonBottom=10,ClaimX=48,CloseX=162;
struct Snapshot {
    int token=0,map=0,channel=0,day=0,flags=0,sky=0,minute=0;
    std::array<int,5> rates{{100,100,100,100,100}}; // HP, damage, accuracy, EXP, drop/meso
    int warning=3500,reward=2430033,quantity=1;
    std::array<std::string,8> text; // map, weather, Beijing time, title, hint, two notes, status
    bool Open()const{return (flags&1)!=0;}
    bool Claimed()const{return (flags&2)!=0;}
    bool Night()const{return (flags&4)!=0;}
    bool Hard()const{return (flags&8)!=0;}
    int Height()const{return PanelHeight;}
};
struct Reader {
    const unsigned char* p;unsigned left;
    unsigned Number(unsigned size){if(size>left)throw std::out_of_range("daily packet");unsigned v=0;for(unsigned i=0;i<size;++i)v|=unsigned(p[i])<<(8*i);p+=size;left-=size;return v;}
    std::string Text(){unsigned n=Number(2);if(n>256||n>left)throw std::out_of_range("daily text");std::string s(reinterpret_cast<const char*>(p),n);p+=n;left-=n;if(s.find('\0')!=s.npos)throw std::out_of_range("daily nul");return s;}
};
inline bool Decode(const unsigned char* data,unsigned length,Snapshot& out){
    if(!data||length<6||data[4]!=0x17||data[5]!=0x10)return false;
    try {
        Reader r{data+6,length-6};if(r.Number(2)!=Magic||r.Number(1)!=1)return false;
        Snapshot s;s.token=int(r.Number(4));s.map=int(r.Number(4));s.channel=int(r.Number(1));s.day=int(r.Number(4));
        s.flags=int(r.Number(1));s.sky=int(r.Number(1));s.minute=int(r.Number(2));
        for(auto& rate:s.rates)rate=int(r.Number(2));
        s.warning=int(r.Number(2));s.reward=int(r.Number(4));s.quantity=int(r.Number(2));
        for(auto& text:s.text)text=r.Text();
        if(r.left||s.token<=0||s.map<0||s.channel<1||s.channel>20||s.day<0||s.day>100000
            ||s.flags>127||s.sky>8||s.minute>=1440||s.warning<500||s.warning>10000
            ||s.reward!=2430033||s.quantity!=1)return false;
        for(int rate:s.rates)if(rate<100||rate>10000)return false;
        out=std::move(s);return true;
    }catch(...){return false;}
}
inline std::array<unsigned char,14> Request(unsigned action,int map,int token){
    std::array<unsigned char,14> p{{0x09,0x10,0x44,0x41,1,static_cast<unsigned char>(action)}};
    for(unsigned i=0;i<4;++i){p[6+i]=static_cast<unsigned char>(unsigned(map)>>(i*8));p[10+i]=static_cast<unsigned char>(unsigned(token)>>(i*8));}return p;
}
inline int Hit(int x,int y,int height,bool claimable){
    const int top=height-ButtonBottom-ButtonHeight;
    if(y<top||y>=top+ButtonHeight)return 0;
    if(x>=ClaimX&&x<ClaimX+ButtonWidth&&claimable)return 1;
    if(x>=CloseX&&x<CloseX+ButtonWidth)return 2;
    return 0;
}
}
