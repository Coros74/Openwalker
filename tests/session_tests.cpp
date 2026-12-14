#include "pwx/session.hpp"
#include "local_profile.hpp"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <fstream>
#include <sstream>
namespace {
void check(bool yes,const char* msg) { if(!yes){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);} }
std::string readFile(const char* path) { std::ifstream f(path,std::ios::binary); std::ostringstream b;b<<f.rdbuf();return b.str(); }
struct Files {
    std::string base="pwx-session-test";
    Files(){cleanup();}
    ~Files(){cleanup();}
    void cleanup(){
        for(const auto* ext:{".a",".b",".session.json",".session.json.tmp",".incoming.json"})
            std::remove((base+ext).c_str());
    }
};
void write(const std::string& path,std::string_view data) {
    std::ofstream file(path,std::ios::binary);
    file.write(data.data(),static_cast<std::streamsize>(data.size()));
    check(static_cast<bool>(file),"test file write");
}
}
int main(int argc,char** argv) {
    using namespace pwx;
    using namespace pwx::platform;
    check(argc==2,"example session path provided");
    const auto example=readFile(argv[1]);
    std::string error;
    auto session=parseWalkSession(example,error);
    check(session!=nullptr,error.c_str());
    auto view=session->view();
    auto builtin=parseWalkSession(makeDemoSessionJson("example","route",view.route,
        view.encounters,placeholderBackground(4)),error);
    check(builtin!=nullptr,"built-in artwork session parses");
    const auto b=builtin->view().sprites;
    check(b.small[0].valid() && b.wildSmall[2][0].valid() &&
        b.joiningLarge[1].valid(),"complete built-in pack before override");
    for(std::size_t i=0;i<32*24;++i)
        check(b.route.pixels[i]==placeholderBackground(4).pixels[i],"host-selected default background serialized");
    check(session->catalog()=="example.custom" && session->speciesNamespace()=="example.creatures" &&
          session->routeId()=="moonlit-meadow" && view.route.name=="MOONLIT MEADOW" &&
          view.trainerName=="ISAAC" && view.walkingPokemon && view.companion.species==50005 &&
          view.friendship==91,"arbitrary content and companion identity");
    check(view.sprites.valid() && view.sprites.wildSmall[2][0].valid() &&
          view.sprites.joiningLarge[1].valid() && view.sprites.small[1].valid(),"all required artwork views");
    check(view.encounters[2].species==50005 && view.encounters[2].moves[0]==60005 &&
          view.route.itemName(60001)=="MEADOW TOKEN","opaque unknown species, move and item IDs work");
    WalkerGame game(view);
    Framebuffer fb;
    game.draw(fb);
    check(game.trainerName()=="ISAAC" && game.companion().species==50005,"walker uses session metadata");
    // Compare supplied route + companion artwork exactly at visible pixels.
    check(fb.at(0,47)==view.sprites.route.pixels[23*32],"route tile supplied");
    const auto image=view.sprites.pokemon[0];
    bool match=false;
    for(int y=0;y<48 && !match;++y) for(int x=0;x<64;++x) {
        auto shade=image.pixels[y*64+x];
        if(shade==Shade::Mid && fb.at(32+x,y)==shade){match=true;break;}
    }
    check(match,"custom companion sprite displayed");
    game.addSteps(367); game.seedRandom(1);
    game.press(Button::Right); game.press(Button::Right); game.press(Button::Confirm);
    check(game.screen()==Screen::Dowsing,"unknown catalog dowsing");
    game.press(Button::Left); game.press(Button::Confirm); game.tick(kDowsingRevealMs);
    game.press(Button::Confirm);
    check(game.inventory().count()==1 && game.inventory().at(0)==60001,"unknown item awarded");
    game.seedRandom(9); game.press(Button::Right);game.press(Button::Confirm);game.tick(157);
    check(game.radar().visiblePatch()==1,"deterministic radar patch");
    game.press(Button::Right);game.press(Button::Confirm);game.tick(500);
    check(game.screen()==Screen::Battle && game.battle().opponent().species==50005,"custom encounter battle");
    game.tick(kBattleIntroMs);game.draw(fb);
    match=false;
    auto wild=view.sprites.wildSmall[2][game.pokemonFrame()];
    for(int y=0;y<24 && !match;++y) for(int x=0;x<32;++x) {
        const auto shade=wild.pixels[y*32+x];
        const auto dx=view.encounters[2].fixedFacing?x:31-x;
        if(shade==Shade::Light && fb.at(8+dx,y)==shade){match=true;break;}
    }
    check(match,"wild custom sprite rendered");
    game.press(Button::Confirm);game.press(Button::Confirm);game.tick(2250);game.press(Button::Confirm);
    check(game.captures().count()==1 && game.captures().slots()[0].species==50005,"custom capture exact metadata");
    const auto replace=[&](std::string text,std::string_view before,std::string_view after) {
        const auto at=text.find(before); check(at!=std::string::npos,"fixture mutation");
        text.replace(at,before.size(),after); return text;
    };
    check(!parseWalkSession(example+"{}",error),"trailing JSON rejected");
    check(!parseWalkSession(replace(example,"\"schema\":1","\"schema\":2"),error),"unknown schema rejected");
    check(!parseWalkSession(replace(example,"\"schema\":1","\"schema\":1,\"schema\":1"),error),"duplicate keys rejected");
    check(!parseWalkSession(replace(example,"\"species\":50000","\"species\":65536"),error),"ID bounds");
    check(!parseWalkSession(replace(example,"\"chance\":100","\"chance\":99"),error),"mandatory item fallback");
    check(!parseWalkSession("[[[[[[[[[[[[[[[[[[[[0]]]]]]]]]]]]]]]]]]]]",error),"depth bound");
    check(!parseWalkSession(std::string(kMaxSessionBytes+1,' '),error),"file size bound");
    auto corrupted=example;
    const auto artAt=corrupted.find("\"art\":\""); check(artAt!=std::string::npos,"art fixture");
    corrupted[artAt+7]='X';
    check(!parseWalkSession(corrupted,error),"malformed raster rejected");
    // Remove the companion without removing the selected route or its Group C
    // artwork, matching the original empty-walker cache behavior.
    auto empty=example;
    auto pos=empty.find("\"companion\":"); auto end=empty.find(",\"encounters\":",pos);
    check(pos!=std::string::npos && end!=std::string::npos,"example shape");
    empty.replace(pos,end-pos,"\"companion\":null");
    auto emptySession=parseWalkSession(empty,error);
    check(emptySession && !emptySession->view().walkingPokemon &&
          emptySession->view().sprites.joiningLarge[0].valid(),"last route and auto-join artwork retained when empty");
    WalkerGame noComp(emptySession->view()); noComp.addSteps(300);
    noComp.press(Button::Right);noComp.press(Button::Confirm);
    check(noComp.menuMessage()==MenuMessage::NoPokemon,"radar requires companion");
    WalkerGame autoJoin(emptySession->view());
    autoJoin.addSteps(300);
    for(unsigned seed=0;;++seed) {WalkerRandom r(seed);if(r.next()%100<40){autoJoin.seedRandom(seed);break;}}
    autoJoin.tick(kWakeDisplayMs);autoJoin.tick(kWakeHoldMs,true);
    check(autoJoin.socialOffer()==SocialEvent::Join,"empty external session eligible for group C");
    autoJoin.press(Button::Left);autoJoin.press(Button::Confirm);autoJoin.press(Button::Confirm);
    check(autoJoin.companionState().generated && autoJoin.companion().species==50005 &&
          autoJoin.friendship()==70,"unknown generated species not dependent on HGSS");
    WalkerGame joinedAgain(emptySession->view());
    check(joinedAgain.restore(*autoJoin.checkpoint()),"generated identity restores with retained art");
    joinedAgain.draw(fb);
    auto joinedSprite=view.sprites.joiningLarge[0];match=false;
    for(int y=0;y<48;++y) for(int x=0;x<64;++x) {
        const auto shade=joinedSprite.pixels[y*64+x];
        if(shade!=Shade::Transparent && shade!=Shade::Background && fb.at(32+x,y)==shade) match=true;
    }
    check(match,"generated group C large art drawn after restart");


    Files files;
    const auto input=files.base+".incoming.json";
    write(input,example);
    LocalProfile profile; ProfileStore store(files.base);
    check(store.load(profile)==LoadProfile::Missing,"fresh local profile");
    auto retained=prepareSession(profile,false,files.base.c_str(),input.c_str(),false,"",error);
    check(retained && profile.sessionFingerprint==session->fingerprint(),"cache exact session");
    profile.walker=*game.checkpoint();
    check(store.save(profile),"save custom checkpoint");
    // Host file disappears; walker retains all chosen records/images.
    std::remove(input.c_str());
    LocalProfile reopened; ProfileStore reader(files.base);
    check(reader.load(reopened)==LoadProfile::Loaded,"load custom profile");
    auto offline=prepareSession(reopened,true,files.base.c_str(),nullptr,false,"",error);
    check(offline && offline->fingerprint()==session->fingerprint(),"offline cached session");
    WalkerGame resumed(offline->view());
    check(resumed.restore(reopened.walker) && resumed.inventory().at(0)==60001 &&
          resumed.captures().slots()[0].species==50005,"offline restore exact collection");
    write(files.base+".session.json",replace(example,"MOONLIT MEADOW","OTHER MEADOW"));
    check(!prepareSession(reopened,true,files.base.c_str(),nullptr,false,"",error),"refuse mismatched cached session");
    std::cout<<"Generation-agnostic JSON, sprite and offline session tests passed\n";
}
