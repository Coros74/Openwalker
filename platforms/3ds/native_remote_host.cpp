#include "native_remote_host.hpp"
#include "native_wireless.hpp"
#include "native_progress.hpp"
#include "asset_art.hpp"
#include "../common/system_clock.hpp"
#include "pwx/host/native_departure.hpp"
#include "pwx/host/native_return.hpp"
#include "save_manager.hpp"
#include <ctime>
#include "pwx/host/save_file.hpp"
#include "pwx/hgss/routes.hpp"
#include "pwx/transport/departure_exchange.hpp"
#include <3ds.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>

namespace pwx::platform {
namespace {
using namespace pwx::host;
using namespace pwx::transport;
std::string hostRoot(const std::string& root){return root+"/remote-host";}
std::string journalRoot(const std::string& root){return root+"/remote-journal";}
bool walkId(std::string_view id){return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool disposable(const std::string& path){
    if(path.size()<5||path.back()<'1'||path.back()>'9')return false;
    auto ext=path.substr(path.size()-5,4);
    for(auto& c:ext)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    return ext==".sav";
}
bool makeFolder(const std::string& path){struct stat s{};return mkdir(path.c_str(),0777)==0||(errno==EEXIST&&stat(path.c_str(),&s)==0&&S_ISDIR(s.st_mode));}
// Explicit consent at each boundary. This prompt is before the staged
// backup; the later, separately labelled prompt is before actual write.
bool confirm(const std::string& text){
    consoleClear();std::printf("%s\n\nA: Continue  B: Cancel\n",text.c_str());
    while(aptMainLoop()){
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&(KEY_B|KEY_START))return false;
        if(keys&KEY_A)return true;
        gspWaitForVBlank();
    }
    return false;
}
class SenderTask final : public NativeWirelessTask {
public:
    SenderTask(SecureLink& link,HandoffFileStore& store,StrollHandoff& machine,const std::string& root)
        :store_(store),machine_(machine),root_(root),exchange_(link,PairSide::Sender,machine){}
    void tick(std::uint64_t now,std::uint32_t keys) override{
        if(exchange_.state()==DepartureState::ReviewCommit){
            if(keys&KEY_A)exchange_.commitDeparture([&](const std::string& id,const std::string& hash){
                showTransferProgress("Sending your Pokemon...", "Updating and verifying the game save.");
                const auto result=commitNativeDeparture(store_,journalRoot(root_),id,hash,error_);
                return result==HgssPublication::Committed||result==HgssPublication::AlreadyCommitted;
            },now);
            else if(keys&KEY_X)exchange_.abortDeparture(now);
        }
        exchange_.tick(now);
    }
    std::string display()const override{
        switch(exchange_.state()){
        case DepartureState::ReviewCommit:
            if(machine_.record()->phase==HandoffPhase::HostCommitIntent)
                return "Resume interrupted save commit.\nKeep the game CLOSED.\n\nA: Resume verified write\n";
            return "Receiver accepted your Pokemon.\nA verified backup is ready.\nKeep the game/emulator CLOSED.\n\nA: Commit departure\nX: Cancel departure on both devices\n";
        case DepartureState::Complete:return "Pokemon sent!\nYour game save remains on this 3DS.\nThe walker has acknowledged activation.\n";
        case DepartureState::Aborted:return "Departure cancelled.\nNo Pokemon removed from the game.\n";
        case DepartureState::Error:return "Transfer paused or failed.\nDo not delete the transfer journal.\nResume from wireless host menu.\n"+error_+"\n";
        default:return "Exchanging Pokemon session securely.\nWaiting for the other device.\n";
        }
    }
private:
    HandoffFileStore& store_;StrollHandoff& machine_;std::string root_,error_;
    DepartureExchange exchange_;
};
class ReturnTask final : public NativeWirelessTask {
public:
    ReturnTask(SecureLink& link,const std::string& root,const std::string& source,
        const std::vector<std::uint8_t>& reviewed)
        :channel_(link,PairSide::Receiver),root_(root),source_(source),reviewed_(reviewed){}
    void tick(std::uint64_t now,std::uint32_t keys) override{
        if(state_==State::Complete||state_==State::Failed)return;
        if(state_==State::Review&&(keys&KEY_A)){
            if(!host_||!offer_){state_=State::Failed;return;}
            showTransferProgress("Returning your Pokemon...", "Backing up and verifying the game save.");
            auto receipt=commitNativeReturn(*host_,*offer_,journalRoot(root_),root_+"/backup",review_?&*review_:nullptr,error_);
            if(!receipt||!channel_.queue(*receipt,now)){state_=State::Failed;return;}
            state_=State::Sending;
        }
        auto msg=channel_.tick(now);
        if(state_==State::Sending&&!channel_.pending()){state_=State::Complete;return;}
        if(channel_.failed()){state_=State::Failed;return;}
        if(!msg)return;
        if(state_!=State::Waiting||!walkId(msg->walkId)){state_=State::Failed;return;}
        HandoffFileStore store(hostRoot(root_)+"/"+msg->walkId,PairSide::Sender);
        // The received ID is opaque and strictly validated. Only a verified
        // local departure journal may establish the source/trainer binding.
        if(store.load()!=HandoffStoreStatus::Ready||!store.current()||!verifyReturnOffer(*store.current(),*msg)){
            error_="No matching authenticated departure on this 3DS.";state_=State::Failed;return;
        }
        host_=*store.current();offer_=std::move(*msg);
        const auto t=std::time(nullptr);const auto* date=std::localtime(&t);
        NativeReturnDate day{};if(date){day.year=static_cast<unsigned>(date->tm_year+1900);day.month=static_cast<unsigned>(date->tm_mon+1);day.day=static_cast<unsigned>(date->tm_mday);}
        if(!source_.empty()){
            showTransferProgress("Preparing your stroll journal...", "Checking the selected game save.");
            review_=reviewNativeReturn(*host_,*offer_,journalRoot(root_),source_,reviewed_,day,error_);
        }else error_="Resume only; no new save selected.";
        state_=State::Review;
    }
    std::string display()const override{
        if(state_==State::Waiting)return "Waiting for authenticated walk results.\n";
        if(state_==State::Complete)return "Return saved and receipt sent.\nThe game save has been verified.\n";
        if(state_==State::Sending)return "Return saved; sending receipt.\n";
        if(state_==State::Failed)return "Return paused or refused.\nKeep the walker session and journals.\n"+error_+"\n";
        if(!review_)return "Cannot stage a new return.\n"+error_+"\n\nA: Resume ONLY an already authorized\nreturn or resend its verified receipt.\nKeep the game CLOSED.\n";
        const auto& summary=review_->summary;const auto& rewards=offer_->results;
        return "Stroll journal\n\nSteps: "+std::to_string(rewards.steps)+"\nWatts added: "+std::to_string(summary.wattsAdded)+
            "\nEXP gained: "+std::to_string(summary.xpAdded)+"\nLevels gained: "+std::to_string(summary.newLevel>=summary.oldLevel?summary.newLevel-summary.oldLevel:0)+
            "\nCaught Pokemon: "+std::to_string(summary.capturedSpecies.size())+"\nItems / gifts: "+std::to_string(rewards.items.size())+" / "+std::to_string(rewards.friendGifts.size())+
            "\n\nClose game/emulator before saving.\nA: Backup and commit return\n";
    }
private:
    enum class State{Waiting,Review,Sending,Complete,Failed};
    ReturnChannel channel_;std::string root_,source_;const std::vector<std::uint8_t>& reviewed_;
    State state_=State::Waiting;std::optional<HandoffRecord> host_;std::optional<ReturnMessage> offer_;
    std::optional<NativeReturnReview> review_;std::string error_;
};

bool runSender(const std::string& root,HandoffFileStore& store,StrollHandoff& machine){
    return runNativeWireless(ReceivePurpose::Walk,PairSide::Sender,[&](SecureLink& link){
        return std::make_unique<SenderTask>(link,store,machine,root);
    });
}
bool openStore(HandoffFileStore& store){
    auto status=store.load();if(status==HandoffStoreStatus::NeedsRecovery)status=store.recoverTail();
    return status==HandoffStoreStatus::Ready||status==HandoffStoreStatus::Empty;
}
std::vector<std::string> savedWalks(const std::string& root){
    std::vector<std::string> ids;auto* d=opendir(hostRoot(root).c_str());if(!d)return ids;
    while(auto* entry=readdir(d))if(walkId(entry->d_name))ids.emplace_back(entry->d_name);
    closedir(d);std::sort(ids.begin(),ids.end());return ids;
}
bool resumeDeparture(const std::string& root){
    const auto ids=savedWalks(root);std::vector<std::string> names,possible;
    for(const auto& id:ids){
        HandoffFileStore store(hostRoot(root)+"/"+id,PairSide::Sender);
        const auto s=store.load();
        if(s==HandoffStoreStatus::Error||s==HandoffStoreStatus::NeedsRecovery){possible.push_back(id);names.push_back("Recovery: "+id.substr(0,8));continue;}
        if(!store.current())continue;
        const auto phase=store.current()->phase;
        if(phase==HandoffPhase::HostDone||phase==HandoffPhase::HostCancelDone)continue;
        std::string why;auto session=parseWalkSession(store.current()->offer.document,why);
        std::string name=session?std::string(session->view().companion.name):id.substr(0,8);
        possible.push_back(id);names.push_back(name+" ("+id.substr(0,8)+")");
    }
    std::size_t selection=0;
    for(;;){
        consoleClear();std::printf("Resume wireless departure\n\n");
        if(possible.empty())std::printf("No incomplete departures.\n");
        const auto begin=selection>7?selection-7:0;
        for(auto i=begin;i<std::min(begin+8,possible.size());++i)std::printf("%s %s\n",i==selection?">":" ",names[i].c_str());
        std::printf("\nA: Resume  B: Back\n");
        bool redraw=false;
        while(aptMainLoop()){
            hidScanInput();const auto keys=hidKeysDown();
            if(keys&KEY_START)return false;
            if(keys&KEY_B)return true;
            if((keys&KEY_DUP)&&selection){--selection;redraw=true;break;}
            if((keys&KEY_DDOWN)&&selection+1<possible.size()){++selection;redraw=true;break;}
            if((keys&KEY_A)&&selection<possible.size()){
                HandoffFileStore store(hostRoot(root)+"/"+possible[selection],PairSide::Sender);
                if(!openStore(store)||!store.current()){
                    confirm("Cannot open durable departure journal.\nFiles retained; no save changes made.");return true;
                }
                StrollHandoff machine(PairSide::Sender,store.persistence());
                if(!machine.restore(*store.current())){confirm("Invalid departure state. Files retained.");return true;}
                return runSender(root,store,machine);
            }
            gspWaitForVBlank();
        }
        if(!redraw)return false;
    }
}
}
bool sendNativeWalk(const std::string& root,const NativeAssetPack& assets,const std::string& source,
    const std::vector<std::uint8_t>& reviewed,unsigned box,unsigned slot,unsigned courseId,std::string& error,const LocalWalkRules& rules){
    if(!disposable(source)){error="Choose a disposable .sav1-.sav9 copy.";return false;}
    if(!confirm("Send Pokemon using Wi-Fi.\n\nClose the game or emulator first.\nUse a disposable save copy for testing.\nA verified backup will be created."))return false;
    showTransferProgress("Preparing your Pokemon...", "Creating and verifying a save backup.");
    if(!makeFolder(hostRoot(root))){error="Cannot open wireless journal directory.";return false;}
    // Preview the very same immutable image; the real staging function
    // reopens and revalidates it before reserving its backup and journal.
    auto staged=stageHgssDeparture(reviewed.data(),reviewed.size(),{box,slot},courseId,error);if(!staged)return false;
    const auto* course=hgss::course(courseId);if(!course){error="Invalid course.";return false;}
    const auto& c=staged->companion;
    Encounter mon{static_cast<std::uint16_t>(c.display.species),c.display.name,static_cast<std::uint16_t>(c.display.level),static_cast<std::uint16_t>(c.heldItem),static_cast<std::uint8_t>(c.display.form),static_cast<std::uint8_t>(c.display.gender)};
    mon.shiny=c.display.shiny;
    const auto seed=localSeconds();
    const auto entries=hgss::selectEncounters(*course,seed,static_cast<std::uint8_t>(c.type1),static_cast<std::uint8_t>(c.type2));
    NativeWalkArt art;art.load(assets.sprites,assets.routes,course->backgroundId,mon,entries);
    NativeDepartureOptions options;options.selected={box,slot};options.course=courseId;options.encounterSeed=seed;options.routeArt=art.route();options.creatureArt=art.selected();
    options.noSleep=rules.noSleep;options.uncappedXp=rules.uncappedXp;options.walkingFriendship=rules.walkingFriendship;
    staged.reset();
    const auto dep=prepareNativeDeparture(source,journalRoot(root),root+"/backup",reviewed,options,error);
    if(!dep)return false;
    HandoffFileStore store(hostRoot(root)+"/"+dep->transaction.id,PairSide::Sender);
    if(store.load()!=HandoffStoreStatus::Empty){error="Cannot open new handoff journal.";return false;}
    StrollHandoff machine(PairSide::Sender,store.persistence());
    if(!machine.startHost(dep->sessionDocument,dep->hostContextHash)){error="Could not retain departure state; source unchanged.";return false;}
    (void)runSender(root,store,machine);return true;
}
bool runNativeRemoteHostMenu(const std::string& root){
    consoleClear();std::printf("OpenWalker / Wireless game saves\n\nA: Receive returned Pokemon\nX: Resume interrupted departure\nY: Resume authorized return\nB: Back\n");
    while(aptMainLoop()){
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)return false;
        if(keys&KEY_B)return true;
        if(keys&KEY_X)return resumeDeparture(root);
        if(keys&KEY_Y){
            if(!confirm("Resume a previously authorized return.\nClose the game/emulator.\nNo new return can be authorized here."))return true;
            const std::string noSource;const std::vector<std::uint8_t> noBytes;
            return runNativeWireless(ReceivePurpose::Return,PairSide::Receiver,[&](SecureLink& link){
                return std::make_unique<ReturnTask>(link,root,noSource,noBytes);
            });
        }
        if(keys&KEY_A){
            if(!confirm("Receive the results of a stroll.\nClose the game or emulator.\nSelect the correct game save."))return true;
            bool open=true;
            const auto result=runSaveSourcePicker([&](const std::string& source,const std::vector<std::uint8_t>& reviewed,std::string& notice){
                if(!disposable(source)){notice="Choose a disposable .sav1-.sav9 copy.";return false;}
                open=runNativeWireless(ReceivePurpose::Return,PairSide::Receiver,[&](SecureLink& link){
                    return std::make_unique<ReturnTask>(link,root,source,reviewed);
                });return true;
            });return result&&open;
        }
        gspWaitForVBlank();
    }
    return false;
}
}
