#include "pwx/hgss/routes.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
namespace {
void check(bool yes,const char* what) { if(!yes){std::cerr<<"FAIL: "<<what<<"\n";std::exit(1);} }
class ConstantRandom final : public pwx::RandomSource {
public:
    explicit ConstantRandom(std::uint32_t value):value_(value){}
    std::uint32_t next() noexcept override { ++draws; return value_; }
    unsigned draws=0;
private:
    std::uint32_t value_;
};

// Independent regression digests from original 191 factual bytes per course.
// Ignore only the trailing padding byte. Reconstruct the canonical numeric
// record from typed gameplay data, not the compiler's memory layout.
constexpr std::array<std::uint32_t,27> expected{
    0xb18a585fu,0x46889cfdu,0x92d09eb0u,0x77e1d768u,0x67e7f946u,0x01613be6u,
    0x4d315bbbu,0xae2840d8u,0x0990387du,0x9e8677a8u,0xaa8d3833u,0xf85a203du,
    0xd6d91e7bu,0xc0efe904u,0x6cef5b1au,0x03cedd84u,0xcd577b79u,0xa763f108u,
    0x2f1db3e6u,0xc49244ceu,0x4284d986u,0xb97d0266u,0xf42ded7eu,0xc9559437u,
    0x6bff516du,0x71d1c427u,0x485fc2f9u
};
std::uint32_t fingerprint(const pwx::hgss::Course& c) {
    std::uint32_t h=2166136261u;
    const auto feed=[&h](std::uint32_t value,unsigned n){
        for(unsigned i=0;i<n;++i) { h=(h^(value&255u))*16777619u; value>>=8; }
    };
    feed(c.unlockWatts,4); feed(c.backgroundId,4);
    for(const auto& e:c.encounters) {
        feed(e.species,2); feed(e.level,2); feed(e.heldItem,2);
        feed(e.form,1); feed(e.gender,1);
        for(auto m:e.moves) feed(m,2);
        feed(e.minimumSteps,2); feed(e.chance,2);
    }
    for(const auto& it:c.items) { feed(it.id,2); feed(it.minimumSteps,2); feed(it.chance,2); }
    for(auto t:c.favoredTypes) feed(t,1);
    return h;
}
}
int main() {
    using namespace pwx;
    using namespace pwx::hgss;
    check(courses().size()==27 && course(27)==nullptr && course(1000)==nullptr,"catalog bounds");
    for(std::size_t i=0;i<courses().size();++i) {
        const auto& c=courses()[i];
        check(course(i)==&c && c.id==i && !c.name.empty(),"stable course IDs");
        check(c.route().validItems(),"all course item tables valid");
        if(fingerprint(c)!=expected[i]) { std::cerr<<"Wrong numeric record for "<<c.name<<"\n"; return 1; }
        for(const auto& e:c.encounters)
            check(e.species && e.level && e.chance<=100 && !e.name.empty(),"complete encounter metadata");
        for(const auto& it:c.items)
            check(c.route().itemName(it.id)==it.name,"item name lookup");
        check(c.items.back().minimumSteps==0 && c.items.back().chance==100 &&
              c.encounters[4].minimumSteps==0 && c.encounters[4].chance==100 &&
              c.encounters[5].minimumSteps==0 && c.encounters[5].chance==100,"guaranteed fallback");
        ConstantRandom missItem(99u*8);
        check(chooseRouteItem(c.route(),0,missItem)==c.items.back().id,"zero-step item fallback");
        for(auto t:c.favoredTypes) {
            for(std::uint32_t seed:{0u,1u,86399u,0xFFFFFFFFu}) {
                const auto normal=selectEncounters(c,seed);
                const auto bonus1=selectEncounters(c,seed,t);
                const auto bonus2=selectEncounters(c,seed,255,t);
                check(validEncounters(normal) && validEncounters(bonus1),"session records valid");
                std::uint32_t state=seed;
                for(std::size_t g=0;g<3;++g) {
                    state=state*UINT32_C(1103515245)+24691u;
                    const auto& e=c.encounters[g*2+((state/65536u)%2u)];
                    check(normal[g].species==e.species && normal[g].moves==e.moves &&
                          normal[g].heldItem==e.heldItem && normal[g].form==e.form &&
                          normal[g].level==e.level && normal[g].gender==e.gender &&
                          normal[g].minimumSteps==e.minimumSteps,"one exact entry from each group");
                    check(bonus1[g].minimumSteps==e.minimumSteps*75/100 &&
                          bonus2[g].minimumSteps==bonus1[g].minimumSteps &&
                          bonus1[g].species==e.species && bonus2[g].moves==e.moves,"either type reduces gates once");
                }
                ConstantRandom missEncounter(99);
                check(chooseEncounter(normal,0,missEncounter)==2 && missEncounter.draws==1,"zero-step encounter fallback");
            }
        }
        const auto expectedKind=i<2?UnlockKind::Initial:i<8?UnlockKind::Watts:i<20?UnlockKind::NationalDexWatts:UnlockKind::External;
        check(c.unlockKind==expectedKind,"unlock classification");
    }
    check(nextWattUnlock(0,0,false)==0 && nextWattUnlock(1,0,false)==1,"initial courses");
    check(!nextWattUnlock(3,49,false) && nextWattUnlock(3,50,false)==2,"exclusive gate boundary");
    std::uint32_t mask=3;
    for(unsigned i=2;i<8;++i) {
        check(nextWattUnlock(mask,999999,false)==i,"pre-dex one-at-a-time increasing order");
        mask|=1u<<i;
    }
    check(!nextWattUnlock(mask,999999,false),"pre-National Dex limit");
    for(unsigned i=8;i<20;++i) {
        check(!nextWattUnlock(mask,courses()[i].unlockWatts-1,true) &&
               nextWattUnlock(mask,courses()[i].unlockWatts,true)==i,"Post-Dex cumulative watt boundary");
        mask|=1u<<i;
    }
    check(!nextWattUnlock(mask,999999,true),"external courses never unlocked by watts");
    const auto& yellow=*course(22);
    check(yellow.name=="YELLOW FOREST" && yellow.encounters[0].species==25 &&
          yellow.encounters[5].species==25 && yellow.encounters[0].moves!=yellow.encounters[1].moves,
          "special Yellow Forest Pikachu entries retain different moves");
    check(course(1)->name=="NOISY FOREST" && course(19)->unlockWatts==100000 &&
          course(26)->name=="AMITY MEADOW","spot check named course metadata");
    std::cout<<"All 27 HGSS course records, selection and unlock tests passed\n";
}
