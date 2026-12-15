#include "pwx/host/save_write_plan.hpp"

namespace pwx::host {
namespace {
constexpr std::size_t sector=0x40000,general=0xf628,storage=0xf700,
    storageSize=0x12310,footer=16;
}
std::optional<HgssWritePlan> makeHgssWritePlan(const std::vector<std::uint8_t>& before,
    const std::vector<std::uint8_t>& after,std::string& error){
    error.clear();
    if(before.size()!=kHgssSaveSize||after.size()!=kHgssSaveSize){
        error="Invalid raw game save size.";return std::nullopt;
    }
    std::optional<std::size_t> target;
    for(std::size_t i=0;i<before.size();++i){
        if(before[i]==after[i])continue;
        const auto s=i/sector,offset=i%sector;
        if((target&&*target!=s)||!(offset<general||(offset>=storage&&offset<storage+storageSize))){
            error="Staged save touched unrelated data.";return std::nullopt;
        }
        target=s;
    }
    if(!target){error="No native save transaction staged.";return std::nullopt;}
    const auto base=*target*sector;
    // Both inactive chunk bodies first, both footers last, preserving the
    // prior coherent active sector even if the new chunks are interrupted.
    return HgssWritePlan{base,{{{base,general-footer},{base+storage,storageSize-footer},
        {base+general-footer,footer},{base+storage+storageSize-footer,footer}}}};
}
bool compatibleHgssPartialWrite(const std::vector<std::uint8_t>& before,
    const std::vector<std::uint8_t>& after,const std::vector<std::uint8_t>& current){
    std::string error;
    if(current.size()!=kHgssSaveSize||!makeHgssWritePlan(before,after,error))return false;
    for(std::size_t i=0;i<current.size();++i)
        if(current[i]!=before[i]&&current[i]!=after[i])return false;
    return true;
}
}
