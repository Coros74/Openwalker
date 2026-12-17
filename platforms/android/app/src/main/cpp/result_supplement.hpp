#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ow {
inline void appendReturnSupplement(std::string& json,const std::vector<std::uint8_t>& bytes){
    if(json.empty()||json.back()!='}'||bytes.empty())return;
    constexpr char hex[]="0123456789abcdef";
    json.pop_back();
    json+=",\"supplement\":\"";
    for(auto b:bytes){json+=hex[b>>4];json+=hex[b&15];}
    json+="\"}";
}
}
