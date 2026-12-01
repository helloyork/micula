#pragma once
#include <algorithm>
#include <vector>
#include <cstddef>

namespace micula::detail {
// One linear pass per text version, then constant-time forward lookups and
// logarithmic reverse lookups. Indices inside a surrogate pair round down.
struct Utf16Indices {
    std::vector<int> offsets{0};
    template<class String> void Build(const String &text){
        offsets.resize(text.size()+1);offsets[0]=0;
        for(std::size_t i=0;i<text.size();++i)
            offsets[i+1]=offsets[i]+(static_cast<unsigned long>(text[i])>0xffff?2:1);
    }
    int Utf16At(std::size_t at)const{return offsets[std::min(at,offsets.size()-1)];}
    std::size_t WideAt(int at)const{
        if(at<=0)return 0;
        return std::size_t(std::upper_bound(offsets.begin(),offsets.end(),at)-offsets.begin()-1);
    }
};
}
