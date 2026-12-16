#pragma once
#include <optional>
#include <string_view>

namespace pwx::platform {
// Keep the suffix as text: only ASCII digits are allowed, and a long slot
// number need not fit into an integer. An empty suffix denotes plain .sav.
inline std::optional<std::string_view> nativeSaveSlot(std::string_view path) {
    if(path.find('\0')!=std::string_view::npos)return std::nullopt;
    const auto separator=path.find_last_of("/\\");
    const auto name=separator==std::string_view::npos?path:path.substr(separator+1);
    const auto dot=name.find_last_of('.');
    if(dot==std::string_view::npos || dot==0 || name.size()-dot<4)return std::nullopt;
    if((name[dot+1]!='s'&&name[dot+1]!='S') ||
       (name[dot+2]!='a'&&name[dot+2]!='A') ||
       (name[dot+3]!='v'&&name[dot+3]!='V'))return std::nullopt;
    const auto slot=name.substr(dot+4);
    for(char c:slot)if(c<'0'||c>'9')return std::nullopt;
    return slot;
}
} // namespace pwx::platform
