// Preset adapter for the recovered AGPL-3.0 Flanger reconstruction.
#pragma once
#include "NativeFlanger/Flanger.h"
#include "FLPresetImport.h"
namespace skellflang::flangerpreset {
using State=skelly::flangerfx::State;
inline bool valid(const State& s) noexcept {for(size_t i=0;i<s.size();++i)if(s[i]<0||s[i]>skelly::flangerfx::rawMax[i])return false;return true;}
inline bool decodeRaw(const void* bytes,size_t n,State& out) noexcept {
    if(!bytes||n!=52)return false;
    const auto* p=static_cast<const std::uint8_t*>(bytes);
    if(flpreset::le32(p)>1)return false;
    State s{};for(size_t i=0;i<s.size();++i){const auto v=flpreset::le32(p+4+4*i);if(v>std::uint32_t(skelly::flangerfx::rawMax[i]))return false;s[i]=int(v);}out=s;return true;
}
inline flpreset::Error decodeFST(const void* data,size_t n,State& out) noexcept {
    flpreset::View v;const auto status=flpreset::extract(data,n,flpreset::Kind::flanger,v);
    if(status!=flpreset::Error::none)return status;
    return decodeRaw(v.data,v.size,out)?flpreset::Error::none:flpreset::Error::invalidState;
}
}
