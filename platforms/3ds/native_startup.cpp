#include "native_startup.hpp"
#include <cstdio>
#include <cerrno>

namespace pwx::platform {
namespace {
bool exactDemo(const WalkSession& session){
    const auto v=session.view();
    if(session.transfer()||session.catalog()!="hgss"||v.trainerName!="DEMO"||
       v.companion.species!=1||v.companion.name!="DEMO POKEMON"||!v.walkingPokemon)return false;
    // The first native session builds (before the placeholder art pack)
    // wrote no route art. view() supplies default art for those documents,
    // so regenerating with view().sprites.route alone never matches them.
    // Keep byte-for-byte matching for both historical forms: a nickname or
    // trainer label alone is not evidence that a session is disposable.
    return session.document()==makeDemoSessionJson(session.catalog(),session.routeId(),
        v.route,v.encounters,v.sprites.route) ||
        session.document()==makeDemoSessionJson(session.catalog(),session.routeId(),
        v.route,v.encounters,{});
}
std::unique_ptr<WalkSession> readIncoming(const std::string& path,std::string& error){
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f){if(errno!=ENOENT)error="Incoming session unreadable; files preserved.";return {};}
    std::string text;
    char chunk[4096];
    bool ok=true;
    for(;;){
        auto n=std::fread(chunk,1,sizeof(chunk),f);
        if(text.size()+n>kMaxSessionBytes){ok=false;break;}
        text.append(chunk,n);
        if(n<sizeof(chunk)){ok=!std::ferror(f);break;}
    }
    std::fclose(f);
    if(!ok){error="Incoming session unreadable; files preserved.";return {};}
    return parseWalkSession(text,error);
}
}
SessionView unregisteredNativeView() noexcept{
    SessionView v{};
    v.trainerName="NOT LINKED";
    v.route.name="NO ROUTE";
    v.speciesNamespace="unregistered";
    v.walkingPokemon=false;v.friendship=0;
    return v;
}
bool nativeProfileDataPresent(const std::string& base){
    return profileDataPresent(base)||profileDataPresent(base+".idle")||profileDataPresent(base+".linked");
}
std::unique_ptr<NativeStartup> openNativeWalker(const std::string& base,
    const std::string& incoming,LocalProfile fresh,std::string_view legacyDemo,std::string& error){
    error.clear();
    auto fail=[&](const char* why)->std::unique_ptr<NativeStartup>{error=why;return {};};
    auto result=std::make_unique<NativeStartup>();
    auto load=[&](const std::string& p){
        result->profile=fresh;
        result->store=std::make_unique<ProfileStore>(p);
        return result->store->load(result->profile);
    };
    const auto old=load(base);
    if(old==LoadProfile::Invalid)return fail("Walker profile damaged; files preserved.");
    bool demo=false;
    const bool cached=profileFilePresent(base+".session.json");
    if(old==LoadProfile::Loaded && !result->profile.sessionFingerprint && !cached){
        // Old prototype files predate session binding. Do not create a new
        // cache for them or overwrite them with idle state.
        demo=true;
    }else if(old==LoadProfile::Loaded || cached){
        result->session=prepareSession(result->profile,old==LoadProfile::Loaded,base.c_str(),
            nullptr,true,legacyDemo,error);
        if(!result->session)return {};
        demo=exactDemo(*result->session);
        if(!demo){
            if(profileDataPresent(base+".linked"))
                return fail("Multiple retained sessions; files preserved.");
            return result;
        }
    }
    const auto oldSettings=result->profile.walker.settings;
    result->session.reset();
    const auto linked=base+".linked";
    const bool hasLinked=profileDataPresent(linked);
    if(hasLinked){
        const auto state=load(linked);
        if(state==LoadProfile::Invalid)return fail("Retained linked profile damaged; files preserved.");
        result->session=prepareSession(result->profile,state==LoadProfile::Loaded,linked.c_str(),
            nullptr,true,{},error);
        if(!result->session)return {};
        if(exactDemo(*result->session))return fail("Unexpected demo in linked profile; files preserved.");
        return result;
    }
    // A genuine explicit imported package can still be opened, including
    // when upgrading a device with stranded prototype files. The old data
    // remains intact, and a separate linked profile is retained in that case.
    if(profileFilePresent(incoming)){
        auto supplied=readIncoming(incoming,error);
        if(!supplied)return {};
        if(!exactDemo(*supplied)){
            const auto target=demo?linked:base;
            if(load(target)!=LoadProfile::Missing)return fail("Incoming session would replace a retained profile.");
            result->session=prepareSession(result->profile,false,target.c_str(),incoming.c_str(),false,{},error);
            if(!result->session)return {};
            return result;
        }
    }
    const auto idleBase=base+".idle";
    if(profileFilePresent(idleBase+".session.json"))
        return fail("Unexpected idle session cache; files preserved.");
    const auto idle=load(idleBase);
    if(idle==LoadProfile::Invalid)return fail("Idle walker profile damaged; files preserved.");
    if(idle==LoadProfile::Missing){
        result->profile.walker.walkingPokemon=false;
        if(demo)result->profile.walker.settings=oldSettings;
    }else if(result->profile.sessionFingerprint || result->profile.walker.walkingPokemon)
        return fail("Idle profile unexpectedly contains a walk; files preserved.");
    return result;
}
}
