#pragma once
#include "MonthlyShopModel.h"

namespace NpcBuyback {
struct Row {
    int id, quantity, price;
    std::vector<unsigned char> equip;
};
struct Page {
    bool enabled = false;
    int token = 0;
    unsigned total = 0;
    std::vector<Row> rows;
    bool showing() const { return enabled && token > 0; }
};

// Validate the entire v83 equip record before handing it to the native decoder.
// A cash serial adds eight bytes before the stats and its tail is eight bytes shorter.
inline bool ValidEquip(const unsigned char* data,size_t length,int id) {
    if(length<80 || length>512 || data[0]!=1 || data[5]>1)return false;
    MonthlyShopModel::Reader reader{data,length,1};
    if(reader.read(4)!=static_cast<unsigned>(id))return false;
    reader.pos=46+8*data[5];
    return length==80+reader.read(2);
}

// One or more 0x1018 parts precede the corresponding native 0x131 inventory.
// Token zero enables just the extra tab. A nonzero token binds an immutable set of rows.
inline bool Decode(const unsigned char* data, size_t size, Page& out) {
    try {
        MonthlyShopModel::Reader reader{data, size};
        if (!data || reader.read(1) != 2) return false;
        const int token = static_cast<int>(reader.read(4));
        const unsigned total = reader.read(2), first = reader.read(2);
        if (token<0 || (!token && total) || total>1270 || first>total || (total && reader.pos==size))return false;
        if (!first) {
            out={};
            out.token=token;
            out.total=total;
            out.rows.reserve(total);
        } else if (out.enabled || out.token!=token || out.total!=total || out.rows.size()!=first)return false;
        while (reader.pos<size) {
            if(out.rows.size()>=total)return false;
            Row row{static_cast<int>(reader.read(4)), static_cast<int>(reader.read(2)), static_cast<int>(reader.read(4)),{}};
            if (row.id < 1000000 || row.id >= 6000000 || row.quantity > 32767 || row.price < 0) return false;
            const unsigned length=reader.read(2);
            if(length>size-reader.pos || (row.id<2000000)!=(length!=0))return false;
            if(length){
                const auto record=data+reader.pos;
                if(!ValidEquip(record,length,row.id))return false;
                row.equip.assign(record,record+length);
                reader.pos+=length;
            }
            out.rows.push_back(std::move(row));
        }
        out.enabled=out.rows.size()==total;
        return true;
    } catch (...) { return false; }
}

enum Action { Open = 4, Back = 5, Redeem = 6 };
inline std::vector<unsigned char> Request(const Page& page, Action action, int index = -1) {
    using MonthlyShopModel::Put;
    std::vector<unsigned char> bytes;
    Put(bytes, 0x3d, 2);
    Put(bytes, action, 1);
    Put(bytes, page.token, 4);
    if (action == Redeem) Put(bytes, index, 2);
    return bytes;
}
}
