#include "pwx/host/save_preview.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <sstream>
#include <vector>

using namespace pwx::host;
namespace {
std::vector<std::uint8_t> read(const char* path){
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
bool write(const char* path,const std::vector<std::uint8_t>& bytes){
    std::ofstream f(path,std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    return bool(f);
}
}
int main(int argc,char** argv){
    // Fictional test fixture only. Not exposed in production save adapter.
    if(argc==3&&std::string(argv[2])=="trainer-snapshot"){
        auto input=read(argv[1]);
        auto records=snapshotHgssTrainerRecords(input.data(),input.size());
        if(auto record=records.find("hgss:trainer-house",1)){
            constexpr char digits[]="0123456789abcdef";
            for(std::size_t i=0;i<record.size;++i)std::cout<<digits[record.bytes[i]>>4]<<digits[record.bytes[i]&15];
        }
        return std::cout?0:3;
    }
    if(argc!=7&&argc!=8&&argc!=9&&argc!=10&&argc!=20&&argc!=21)return 2;
    auto input=read(argv[1]);
    BoxSlot selected{static_cast<unsigned>(std::stoul(argv[2])),static_cast<unsigned>(std::stoul(argv[3]))};
    std::string error;
    auto staged=stageHgssDeparture(input.data(),input.size(),selected,static_cast<unsigned>(std::stoul(argv[4])),error);
    if(!staged){std::cerr<<error<<'\n';return 3;}
    if(!write(argv[5],staged->image))return 2;
    auto trainerCards=[&](const char* path,HgssRewards& r){
        auto cards=read(path);
        if(cards.empty()||cards.size()%HgssTrainerCard{}.size())return false;
        r.trainerCards.resize(cards.size()/HgssTrainerCard{}.size());
        for(unsigned i=0;i<r.trainerCards.size();++i)
            std::copy_n(cards.begin()+i*HgssTrainerCard{}.size(),HgssTrainerCard{}.size(),r.trainerCards[i].begin());
        return true;
    };
    if(argc==9||argc==10){
        const std::string mode=argv[7];
        auto prior=stageHgssReturn(staged->image.data(),staged->image.size(),staged->binding,{},error);
        if(!prior){std::cerr<<error<<'\n';return 4;}
        HgssEmptyRewards r{};
        if(argc==10&&!trainerCards(argv[9],r.rewards))return 2;
        r.rewards.steps=500;r.rewards.watts=9;r.rewards.items={17};
        r.rewards.encounterSeed=12;r.captureSeed=177;r.rewards.year=2026;r.rewards.month=12;r.rewards.day=16;
        if(mode=="joined"||mode=="invalid"||mode=="empty-oracle"){
            if(mode=="empty-oracle")r.rewards.items.clear();
            r.joined=true;r.joiningNatureStart=9;r.rewards.captures={0,1,2};
            r.rewards.natureStarts={1,3,5};
        }
        if(mode=="invalid")r.joined=false;
        auto fresh=prior->image;
        if(mode=="stale")fresh=input;
        if(mode=="occupied")fresh=staged->image;
        if(mode=="wrong")staged->binding.trainerIdentity[0]^=1;
        if(!write(argv[8],prior->image))return 2;
        auto result=stageHgssEmptyReturn(fresh.data(),fresh.size(),staged->binding,r,error);
        if(!result){std::cerr<<error<<'\n';return 4;}
        if(result->oldLevel||result->newLevel||result->xpAdded||result->companion.box||
            result->captures.size()!=(r.joined?4:0))return 5;
        return write(argv[6],result->image)?0:2;
    }
    if(argc==20||argc==21){
        auto list=[](const char* csv){
            std::vector<unsigned> nums;std::stringstream stream(csv);std::string part;
            while(std::getline(stream,part,','))if(!part.empty())nums.push_back(static_cast<unsigned>(std::stoul(part)));
            return nums;
        };
        auto number=[&](unsigned i){return static_cast<unsigned>(std::stoul(argv[i]));};
        HgssRewards r{};r.steps=number(7);r.watts=number(8);r.encounterSeed=number(9);
        r.year=number(10);r.month=number(11);r.day=number(12);r.uncappedXp=number(13)!=0;
        if(std::string(argv[14])!="-")r.friendshipRolls=number(14);
        r.items=list(argv[15]);r.friendGifts=list(argv[16]);r.captures=list(argv[17]);
        if(argc==21&&!trainerCards(argv[20],r))return 2;
        auto nature=list(argv[18]);if(nature.size()!=3)return 2;
        std::copy(nature.begin(),nature.end(),r.natureStarts.begin());
        auto source=std::string(argv[19])=="-"?staged->image:read(argv[19]);
        auto returned=stageHgssReturn(source.data(),source.size(),staged->binding,r,error);
        if(!returned){std::cerr<<error<<'\n';return 4;}
        return write(argv[6],returned->image)?0:2;
    }
    auto source=argc==8?read(argv[7]):staged->image;
    auto restored=stageHgssRecovery(source.data(),source.size(),staged->binding,error);
    if(!restored){std::cerr<<error<<'\n';return 4;}
    if(!write(argv[6],restored->image))return 2;
    auto c=staged->companion;
    std::cout<<c.display.species<<' '<<c.display.level<<' '<<c.type1<<' '<<c.type2<<' '<<c.heldItem<<' '<<c.friendship<<'\n';
}
