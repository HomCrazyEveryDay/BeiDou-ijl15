#pragma once
#include "MixedDyeResources.h"
#include "WeatherParticles.h"

// Read on the game thread once per map; the result owns only coordinates.
// CMapLoadable's resolved map Property is at +30, as used and exercised with
// installed IMG resources by VisitorsLabPlatforms.cpp/VisitorsLabPlatformsTest.
// The native CStaticFoothold endpoints (+0C/+10/+14/+18) have the same world
// coordinates as the original map's foothold/<layer>/<group>/<serial> fields.
// No native physics calls, live foothold pointers or extra hooks are needed.
namespace WeatherGround {
using Segment=WeatherParticles::GroundSegment;
using WeatherParticles::Rect;
// Share the simulation's whole-map budget. A normal dense viewport must not
// be mistaken for corrupt data or lose all collision geometry at 513 floors.
constexpr size_t MaxTerrain=WeatherParticles::System::GroundLimit;

inline bool MapRoot(void* field,void** result) {
    if(!field||!result)return false;
    __try {std::memcpy(result,static_cast<unsigned char*>(field)+0x30,sizeof(*result));return *result!=nullptr;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline int Serial(const std::wstring& key) {
    if(key.empty()||key.size()>9||key.find_first_not_of(L"0123456789")!=std::wstring::npos)return -1;
    int value=0;for(auto c:key)value=value*10+(c-L'0');return value;
}
inline MixedDyeResources::Object Child(void* property,const std::wstring& key) {
    using namespace MixedDyeResources;
    Value value;Get(property,key,&value.v);return Query(value.v,PropertyIID());
}
inline int Number(void* property,const wchar_t* key,bool optional=false) {
    using namespace MixedDyeResources;
    Value value;Get(property,key,&value.v);
    if(optional&&Empty(value.v))return 0;
    if(value.v.vt!=VT_I4)throw E_INVALIDARG;
    return value.v.lVal;
}
inline std::set<int> MovingSerials(void* root) {
    using namespace MixedDyeResources;
    std::set<int> serials;size_t visited=0;
    for(int layer=0;layer<8;++layer) {
        auto page=Child(root,std::to_wstring(layer));if(!page.p)continue;
        auto objects=Child(page.p,L"obj");if(!objects.p)continue;
        for(const auto& key:Names(objects.p)) {
            if(++visited>16384)throw E_INVALIDARG;
            auto object=Child(objects.p,key);if(!object.p)continue;
            // The existing moving-platform loader binds SN* only on objects
            // with both dynamic and move. A static cache must not retain their
            // starting endpoints; skip them instead of splashing in mid-air.
            if(!Number(object.p,L"dynamic",true)||!Number(object.p,L"move",true))continue;
            int count=Number(object.p,L"SN_count",true);
            if(count<0||count>256)throw E_INVALIDARG;
            for(int i=0;i<count;++i) {
                const auto name=L"SN"+std::to_wstring(i);
                const int serial=Number(object.p,name.c_str());
                if(serial<=0||serials.size()>=1024)throw E_INVALIDARG;
                serials.insert(serial);
            }
        }
    }
    return serials;
}
inline std::vector<Segment> LoadProperty(void* root) {
    using namespace MixedDyeResources;
    if(!root)throw E_POINTER;
    auto footholds=Child(root,L"foothold");if(!footholds.p)return {};
    const auto moving=MovingSerials(root);
    std::vector<Segment> terrain;size_t visited=0;
    for(const auto& layer:Names(footholds.p)) {
        if(Serial(layer)<0)continue;
        auto page=Child(footholds.p,layer);if(!page.p)throw E_INVALIDARG;
        for(const auto& group:Names(page.p)) {
            if(++visited>16384)throw E_INVALIDARG;
            if(Serial(group)<0)continue;
            auto chain=Child(page.p,group);if(!chain.p)throw E_INVALIDARG;
            for(const auto& key:Names(chain.p)) {
                if(++visited>16384)throw E_INVALIDARG;
                const int serial=Serial(key);if(serial<0||moving.count(serial))continue;
                auto entry=Child(chain.p,key);if(!entry.p)throw E_INVALIDARG;
                const int x1=Number(entry.p,L"x1"),y1=Number(entry.p,L"y1");
                const int x2=Number(entry.p,L"x2"),y2=Number(entry.p,L"y2");
                for(int n:{x1,y1,x2,y2})if(n< -1000000||n>1000000)throw E_INVALIDARG;
                // Native oriented surfaces: left-to-right is the upward
                // floor face; vertical walls and reverse/ceiling faces do not
                // receive falling particles. Keep each slope unchanged.
                if(x1>=x2)continue;
                if(terrain.size()>=MaxTerrain)throw E_INVALIDARG;
                terrain.push_back({float(x1),float(y1),float(x2),float(y2)});
            }
        }
    }
    std::sort(terrain.begin(),terrain.end(),[](const Segment& a,const Segment& b){return a.x1<b.x1;});
    return terrain;
}
inline std::vector<Segment> Load(void* field) {
    void* root=nullptr;if(!MapRoot(field,&root))throw E_POINTER;
    return LoadProperty(root);
}
inline std::vector<Segment> Select(const std::vector<Segment>& terrain,Rect view) {
    if(terrain.size()>MaxTerrain)throw E_INVALIDARG;
    if(!view.Valid())return {};
    std::vector<Segment> selected;
    // Reserve the common case, but retain every matching segment up to the
    // verified whole-map budget. The simulation spatial index bounds queries.
    selected.reserve((std::min)(terrain.size(),size_t(512)));
    for(const auto& s:terrain) {
        if(s.x2<view.left||s.x1>view.right||
            (std::max)(s.y1,s.y2)<view.top||(std::min)(s.y1,s.y2)>view.bottom)continue;
        selected.push_back(s);
    }
    return selected;
}
}
