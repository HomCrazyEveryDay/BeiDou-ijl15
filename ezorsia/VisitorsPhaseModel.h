#pragma once
#include <cstdint>
#include <cstring>
#include <map>

namespace VisitorsPhaseModel {
constexpr uint32_t Map = 502030001;
struct Snapshot {
    uint32_t generation=0,sequence=0,localId=0;
    unsigned phase=0,alpha=255,danger=0,remaining=0;
    bool cleared=false;
    std::map<uint32_t,unsigned> players;
};
inline uint32_t U32(const unsigned char* p) {uint32_t n;std::memcpy(&n,p,4);return n;}
inline bool Decode(const unsigned char* p,size_t size,Snapshot& out) {
    // Payload after opcode: version/map/generation/sequence/local/phase/alpha/
    // danger/remaining/cleared/count, then (character:u32,phase:u8).
    if(!p || size<26 || p[0]!=1 || U32(p+1)!=Map || p[17]>1 || p[18]!=80 || p[19]>2 || p[24]>1)return false;
    const unsigned count=p[25];
    if(!count || count>64 || size!=26+count*5 || U32(p+20)>4000)return false;
    Snapshot next;next.generation=U32(p+5);next.sequence=U32(p+9);next.localId=U32(p+13);
    next.phase=p[17];next.alpha=p[18];next.danger=p[19];next.remaining=U32(p+20);next.cleared=p[24]!=0;
    if(!next.generation || !next.sequence || !next.localId)return false;
    for(unsigned i=0;i<count;++i) {
        const uint32_t id=U32(p+26+i*5);const unsigned phase=p[30+i*5];
        if(!id || phase>1 || !next.players.emplace(id,phase).second)return false;
    }
    const auto self=next.players.find(next.localId);
    if(self==next.players.end() || self->second!=next.phase)return false;
    out=std::move(next);return true;
}
inline unsigned Limit(unsigned color,unsigned alpha) {
    return (color&0xffffff)|((color>>24)<alpha?(color&0xff000000):(alpha<<24));
}
}
