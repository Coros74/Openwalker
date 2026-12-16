#include "pwx/session.hpp"
#include "local_profile.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <sstream>

using namespace pwx;
void check(bool ok,const char* msg) {
    if(!ok) { std::cerr<<"FAIL: "<<msg<<'\n'; std::exit(1); }
}
std::string read(const char* path) {
    std::ifstream file(path,std::ios::binary);
    std::ostringstream out;out<<file.rdbuf();return out.str();
}
int main(int argc,char** argv) {
    std::string error;
    if(argc==3 && std::string(argv[1])=="--save-captures") {
        // Test-only: place deterministic earned fixture state in a real
        // desktop checkpoint, then exercise the ordinary desktop exporter.
        platform::LocalProfile profile;
        platform::ProfileStore store(argv[2]);
        check(store.load(profile)==platform::LoadProfile::Loaded,"desktop profile exists");
        auto s=platform::prepareSession(profile,true,argv[2],nullptr,false,"",error);
        check(s && s->transfer(),"desktop profile session");
        check(profile.walker.walk.totalSteps==0 && profile.walker.walk.watts==0,"fresh session starts at zero");
        auto game=std::make_unique<WalkerGame>(s->view());
        check(game->restore(profile.walker),"restore desktop profile");
        game->addSteps(12000);
        auto checkpoint=game->checkpoint();
        check(checkpoint.has_value(),"checkpoint");
        checkpoint->items[0]=s->view().route.items[0].id;
        checkpoint->peer.identity[0]=1;
        checkpoint->peer.gifts[0]=s->view().route.items[1].id;
        checkpoint->captures={0,1,2};
        check(game->restore(*checkpoint),"valid settled rewards");
        profile.walker=*checkpoint;
        check(store.save(profile),"save real desktop checkpoint");
        return 0;
    }
    // Test-only bridge through which the Python fixture emits a real host
    // activation, and the C++ core emits its actual settled return result.
    if(argc==3 && (std::string(argv[1])=="--emit-zero" || std::string(argv[1])=="--emit-reward" || std::string(argv[1])=="--emit-captures")) {
        auto s=parseWalkSession(read(argv[2]),error);
        check(s && s->transfer(),error.c_str());
        auto g=std::make_unique<WalkerGame>(s->view());
        const bool captures=std::string(argv[1])=="--emit-captures";
        const bool reward=std::string(argv[1])=="--emit-reward" || captures;
        if(reward) g->addSteps(captures?12000:8000);
        auto checkpoint=g->checkpoint();
        check(checkpoint.has_value(),"checkpoint");
        if(reward) {
            // Select known route rewards in a generated fixture checkpoint.
            check(s->view().route.itemCount>=2,"route items");
            checkpoint->items[0]=s->view().route.items[0].id;
            checkpoint->peer.identity[0]=1; // synthetic local peer identity
            checkpoint->peer.gifts[0]=s->view().route.items[1].id;
            if(captures) checkpoint->captures={0,1,2};
        }
        auto result=makeWalkReturnResult(*s,*checkpoint,s->fingerprint(),error);
        check(result.has_value(),error.c_str());
        std::cout<<*result<<'\n'; return 0;
    }
    check(argc==2,"test session filename");
    std::string doc=read(argv[1]);
    auto demo=parseWalkSession(doc,error);
    check(demo!=nullptr,"demo parse");
    auto g=std::make_unique<WalkerGame>(demo->view());
    check(!makeWalkReturnResult(*demo,*g->checkpoint(),demo->fingerprint(),error),"demo cannot return");
    // Demo users can preview the same flow but it cannot offer a real
    // return request, even after choosing a destination.
    auto openReturn=[](WalkerGame& game) {
        game.press(Button::Confirm); game.press(Button::Confirm);
        check(game.screen()==Screen::ConnectMenu && !game.returnDestination(),"Connect offers both actions");
        game.press(Button::Right); game.press(Button::Confirm);
        check(game.screen()==Screen::ReturnMenu && !game.returnDestination(),"choose return destination");
    };
    openReturn(*g);
    g->press(Button::Confirm);
    check(g->screen()==Screen::ReturnPending && !g->returnDestination(),"demo has no return intent");
    g->press(Button::Confirm);
    check(g->screen()==Screen::ReturnMenu && g->walkingPokemon(),"cancel keeps demo companion");
    auto receiver=std::make_unique<WalkerGame>(demo->view());
    receiver->setReceiveAvailable(true);
    receiver->press(Button::Confirm);receiver->press(Button::Confirm);
    check(receiver->screen()==Screen::ConnectMenu&&!receiver->receiveRequested(),"receive is explicit");
    receiver->press(Button::Right);receiver->press(Button::Confirm);
    check(receiver->receiveRequested()&&!receiver->returnDestination(),"unbound walker requests receipt, not return");
    receiver->press(Button::Confirm);
    check(receiver->screen()==Screen::ConnectMenu&&!receiver->receiveRequested(),"back cancels receipt request");
    auto insert=doc.rfind('}');
    check(insert!=std::string::npos,"fixture JSON");
    doc.insert(insert,",\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\","
               "\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}");
    auto s=parseWalkSession(doc,error);
    check(s && s->transfer(),"activated session");
    auto walker=std::make_unique<WalkerGame>(s->view());
    auto checkpoint=walker->checkpoint();
    check(checkpoint.has_value(),"activated checkpoint");
    check(!walker->noSleep() && !walker->canSetDemoNoSleep() && !walker->setDemoNoSleep(true),
          "legacy activated walk remains authentic and locked");
    walker->tick(kWakeDisplayMs);
    check(!walker->awake(),"legacy activated walk still sleeps");
    check(walker->restore(*checkpoint),"restore authentic activated profile");
    walker->setReceiveAvailable(true);
    openReturn(*walker);
    walker->press(Button::Confirm);
    check(walker->returnDestination()==ReturnDestination::LocalSave && !walker->outgoingPeer(),
          "local return is separate from peer exchange");
    Framebuffer localReturn, remoteReturn;
    walker->draw(localReturn);
    walker->press(Button::Left);
    check(!walker->returnDestination() && walker->walkingPokemon(),"cancel removes the request only");
    walker->press(Button::Right); walker->press(Button::Confirm);
    check(walker->returnDestination()==ReturnDestination::AnotherDevice,
          "remote return exposes a distinct intent");
    walker->draw(remoteReturn);
    check(localReturn.pixels()!=remoteReturn.pixels(),"portable LCD displays the different destinations");
    const auto containsLine=[](const Framebuffer& frame,int y,std::string_view text){
        Framebuffer expected;
        expected.text((kScreenWidth-Framebuffer::textWidth(text))/2,y,text);
        for(int row=y;row<y+5;++row)for(int x=0;x<kScreenWidth;++x)
            if(frame.at(x,row)!=expected.at(x,row))return false;
        return true;
    };
    walker->remoteReturnAvailable(true);
    walker->draw(remoteReturn);
    check(containsLine(remoteReturn,27,"CONNECT TO HOST")&&containsLine(remoteReturn,39,"PLEASE WAIT"),
          "supported wireless return does not flash unsupported adapter error");
    walker->press(Button::Left);walker->press(Button::Left);walker->press(Button::Confirm);
    check(walker->returnDestination()==ReturnDestination::LocalSave,"local intent remains presentation only");
    walker->draw(localReturn);
    check(containsLine(localReturn,27,"POKEMON NOT LOCAL")&&containsLine(localReturn,39,"SEND TO DEVICE"),
          "remote walk explains why local return cannot proceed");
    walker->press(Button::Left);walker->press(Button::Right);walker->press(Button::Confirm);
    check(walker->returnDestination()==ReturnDestination::AnotherDevice,"wireless return still available");

    walker->tick(kInputDisplayMs);
    check(!walker->returnDestination() && walker->walkingPokemon(),"sleep hides pending request without editing walk");
    check(walker->restore(*checkpoint) && !walker->returnDestination() && walker->screen()==Screen::Home,
          "restart retains the walk, not an old return request");
    openReturn(*walker);
    walker->press(Button::Left); walker->press(Button::Confirm);
    check(walker->screen()==Screen::ConnectMenu,"Back returns to Connect choices");
    walker->press(Button::Right); walker->press(Button::Confirm);
    check(walker->screen()==Screen::Menu && walker->walkingPokemon(),"Connect Back returns to walker menu");
    check(walker->restore(*checkpoint),"leave the original activated fixture state intact");
    auto rules=doc;
    rules.insert(rules.rfind('}'),",\"walk_rules\":{\"schema\":1,\"no_sleep\":true}");
    auto keepAwake=parseWalkSession(rules,error);
    check(keepAwake && keepAwake->view().noSleep && keepAwake->fingerprint()!=s->fingerprint(),
          "activated no-sleep rule parsed and covered by profile fingerprint");
    auto enhanced=std::make_unique<WalkerGame>(keepAwake->view());
    check(enhanced->noSleep() && !enhanced->canSetDemoNoSleep() && !enhanced->setDemoNoSleep(false),
          "activated enhancement cannot be changed through the demo switch");
    enhanced->tick(kInputDisplayMs*3);
    check(enhanced->awake(),"no-sleep activated walk does not power off");
    check(enhanced->restore(*enhanced->checkpoint()) && enhanced->noSleep(),
          "checkpoint restore preserves retained session rule");
    auto wrongRules=doc;
    wrongRules.insert(wrongRules.rfind('}'),",\"walk_rules\":{\"schema\":1,\"no_sleep\":1}");
    check(!parseWalkSession(wrongRules,error),"nonboolean no-sleep rule rejected");
    auto previewRules=read(argv[1]);
    previewRules.insert(previewRules.rfind('}'),",\"walk_rules\":{\"schema\":1,\"no_sleep\":true}");
    check(!parseWalkSession(previewRules,error),"unbound session cannot supply locked rules");
    check(!makeWalkReturnResult(*s,*checkpoint,demo->fingerprint(),error),"mismatched profile");
    walker->addSteps(40);
    checkpoint=walker->checkpoint();
    auto result=makeWalkReturnResult(*s,*checkpoint,s->fingerprint(),error);
    check(result && result->find("\"total_steps\":40")!=std::string::npos &&
          result->find("\"watts\":2")!=std::string::npos,"real earned counters exported");
    checkpoint->items[0]=65535;
    check(!makeWalkReturnResult(*s,*checkpoint,s->fingerprint(),error),"unknown item rejected");
    checkpoint=walker->checkpoint();
    checkpoint->captures[0]=3;
    check(!makeWalkReturnResult(*s,*checkpoint,s->fingerprint(),error),"unselected capture rejected");
    auto preview=doc;
    preview.insert(preview.rfind('}'),",\"host_preview\":true");
    check(!parseWalkSession(preview,error),"preview cannot present as activated");
    auto corrupted=doc;
    corrupted[corrupted.find("0123456789abcdef")]='X';
    check(!parseWalkSession(corrupted,error),"invalid transfer token rejected");
    std::cout<<"Transfer binding and settled return result tests passed\n";
}
