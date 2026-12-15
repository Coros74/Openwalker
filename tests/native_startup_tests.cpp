#include "native_startup.hpp"
#include "pwx/hgss/routes.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>

namespace fs=std::filesystem;
using namespace pwx;
using namespace pwx::platform;
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
std::string bytes(const std::string& path){
    std::ifstream f(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
void write(const std::string& path,const std::string& data){
    std::ofstream f(path,std::ios::binary);
    f.write(data.data(),static_cast<std::streamsize>(data.size()));check(bool(f),"fixture write");
}
void save(NativeStartup& start,WalkerGame& game){
    start.profile.walker=*game.checkpoint();
    check(start.store->save(start.profile),"native profile checkpoint");
}
}
int main(){
    const fs::path dir="pwx-native-startup-fixtures";
    fs::remove_all(dir);fs::create_directory(dir);
    const auto base=(dir/"walker").string(),incoming=(dir/"incoming-session.json").string();
    LocalProfile fresh;fresh.seed=1234;fresh.walker.rng=47;
    std::string error;
    auto start=openNativeWalker(base,incoming,fresh,{},error);
    check(start&&start->unregistered(),"first boot unregistered");
    auto view=start->view();
    check(!view.walkingPokemon&&!view.route.validItems()&&!validEncounters(view.encounters)&&
        view.trainerName=="NOT LINKED","no synthetic route trainer or Pokemon");
    WalkerGame idle(view);
    check(idle.restore(start->profile.walker),"fresh idle restore");
    idle.observeTime({1,8,0});idle.addSteps(1200);idle.tick(32);
    check(!idle.walkingPokemon()&&idle.captures().count()==0&&idle.inventory().count()==0&&
        idle.walkState().steps==1200&&idle.walkState().watts==60,"idle pedometer no fake wild encounter");
    save(*start,idle);
    check(!profileDataPresent(base)&&nativeProfileDataPresent(base),"idle persisted separately");
    start=openNativeWalker(base,incoming,fresh,{},error);
    check(start&&start->unregistered()&&start->profile.walker.walk.steps==1200,"idle persists");
    const auto& course=*hgss::course(0);
    const auto encounters=hgss::selectEncounters(course,fresh.seed);
    const auto art=placeholderBackground(course.backgroundId);
    const auto demo=makeDemoSessionJson("hgss","0",course.route(),encounters,art);
    // Seed an exact historical demo with fake gains and a user setting.
    const std::string demoBase=(dir/"demo").string();
    LocalProfile prior=fresh;
    ProfileStore priorStore(demoBase);
    check(priorStore.load(prior)==LoadProfile::Missing,"old demo setup");
    auto oldSession=prepareSession(prior,false,demoBase.c_str(),nullptr,true,demo,error);
    check(bool(oldSession),"old demo retained session");
    WalkerGame oldGame(oldSession->view());oldGame.addSteps(10000);
    prior.walker=*oldGame.checkpoint();prior.walker.settings.contrast=8;
    check(priorStore.save(prior),"old demo profile saved");
    const auto oldProfile=bytes(demoBase+".a"),oldDocument=bytes(demoBase+".session.json");
    start=openNativeWalker(demoBase,incoming,fresh,{},error);
    check(start&&start->unregistered()&&!start->profile.walker.walkingPokemon&&
        start->profile.walker.walk.totalSteps==0&&start->profile.walker.settings.contrast==8,
        "old demo hidden, only settings migrate");
    check(bytes(demoBase+".a")==oldProfile&&bytes(demoBase+".session.json")==oldDocument,
        "legacy demo preserved byte for byte");
    // First-generation native sessions did not serialize any route art.
    // The renderer nevertheless supplies its built-in route image.
    const auto earlyDemoBase=(dir/"demo-no-art").string();
    const auto earlyDemo=makeDemoSessionJson("hgss","0",course.route(),encounters,{});
    LocalProfile early=fresh;
    ProfileStore earlyStore(earlyDemoBase);
    check(earlyStore.load(early)==LoadProfile::Missing,"early demo setup");
    auto earlySession=prepareSession(early,false,earlyDemoBase.c_str(),nullptr,true,earlyDemo,error);
    check(earlySession&&earlySession->view().sprites.route.valid(),"old demo without explicit route art");
    WalkerGame earlyGame(earlySession->view());earlyGame.addSteps(2345);
    early.walker=*earlyGame.checkpoint();early.walker.settings.contrast=7;
    check(earlyStore.save(early),"early demo checkpoint");
    const auto earlyCheckpoint=bytes(earlyDemoBase+".a");
    write(earlyDemoBase+".assets.0","separate imported asset catalog");
    start=openNativeWalker(earlyDemoBase,incoming,fresh,{},error);
    check(start&&start->unregistered()&&start->profile.walker.settings.contrast==7&&
        start->profile.walker.walk.totalSteps==0,"early demo retires while settings migrate");
    check(bytes(earlyDemoBase+".a")==earlyCheckpoint&&
        bytes(earlyDemoBase+".session.json")==earlyDemo&&
        bytes(earlyDemoBase+".assets.0")=="separate imported asset catalog",
        "early demo and imported assets remain byte-identical");
    // A customized/manual document with the same labels is not a stock demo.
    auto customized=earlyDemo;
    customized.pop_back();customized+=",\"species_namespace\":\"custom\"}";
    const auto customBase=(dir/"custom-demo-labels").string();
    write(customBase+".session.json",customized);
    start=openNativeWalker(customBase,incoming,fresh,{},error);
    check(start&&!start->unregistered()&&start->session->document()==customized,
        "do not retire a customized session based on demo labels alone");
    const std::string legacyBase=(dir/"legacy").string();
    ProfileStore legacyStore(legacyBase);
    LocalProfile legacy=fresh;
    check(legacyStore.load(legacy)==LoadProfile::Missing&&legacyStore.save(legacy),"legacy pre-session profile setup");
    start=openNativeWalker(legacyBase,incoming,fresh,{},error);
    check(start&&start->unregistered()&&!profileFilePresent(legacyBase+".session.json"),"legacy demo not resurrected");
    // Import a real activated session on a device with a retained demo.
    Encounter mon{81,"MAGNEMITE",12};
    auto real=makeSelectedSessionJson("hgss","0","ISAAC",mon,70,course.route(),encounters,art);
    real.pop_back();real+=",\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\",\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}}";
    write(incoming,real);
    start=openNativeWalker(demoBase,incoming,fresh,{},error);
    check(start&&!start->unregistered()&&start->session->transfer()&&start->view().companion.species==81,
        "genuine manual session takes precedence over retired demo");
    WalkerGame genuine(start->view());check(genuine.restore(start->profile.walker),"linked restore");
    genuine.addSteps(100);save(*start,genuine);
    check(bytes(demoBase+".a")==oldProfile&&bytes(demoBase+".session.json")==oldDocument,
        "old demo still untouched");
    start=openNativeWalker(demoBase,incoming,fresh,{},error);
    check(start&&start->session->document()==real&&start->profile.walker.walk.steps==100,"genuine bound walk exact restart");
    // A fresh device with a real session still uses the ordinary profile.
    start=openNativeWalker(base,incoming,fresh,{},error);
    check(start&&!start->unregistered()&&start->session->document()==real,"idle does not block genuine incoming");
    WalkerGame linked(start->view());check(linked.restore(start->profile.walker),"valid ordinary real session");
    save(*start,linked);
    start=openNativeWalker(base,incoming,fresh,{},error);
    check(start&&start->session->document()==real,"ordinary linked session preserved");
    write((dir/"broken.a").string(),"bad");
    check(!openNativeWalker((dir/"broken").string(),incoming,fresh,{},error),"damaged profile fails closed");
    fs::remove_all(dir);std::cout<<"Native first boot, idle steps, demo retirement, linked session and corruption safeguards passed.\n";
}
