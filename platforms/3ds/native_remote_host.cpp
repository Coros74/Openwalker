#include "native_save_name.hpp"
#include "native_remote_host.hpp"
#include "native_wireless.hpp"
#include "wireless_board.hpp"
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
#include <optional>
#include <dirent.h>
#include <sys/stat.h>

namespace pwx::platform {
namespace {
using namespace pwx::host;
using namespace pwx::transport;
std::string hostRoot(const std::string& root){return root+"/remote-host";}
std::string journalRoot(const std::string& root){return root+"/remote-journal";}
std::string returnHistory(const std::string& root,const std::string& id){return hostRoot(root)+"/"+id+"-returns";}
bool walkId(std::string_view id){return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool makeFolder(const std::string& path){struct stat s{};return mkdir(path.c_str(),0777)==0||(errno==EEXIST&&stat(path.c_str(),&s)==0&&S_ISDIR(s.st_mode));}
// Explicit consent at each boundary. This prompt is before the staged
// backup; the later, separately labelled prompt is before actual write.
bool confirm(const std::string& text){
    return wireless_board::choose("Wireless confirmation",text,{"Continue","Cancel"},true)==0;
}
class SenderTask final : public NativeWirelessTask {
public:
    SenderTask(SecureLink& link,HandoffFileStore& store,StrollHandoff& machine,const std::string& root)
        :store_(store),machine_(machine),root_(root),exchange_(link,PairSide::Sender,machine){}
    void tick(std::uint64_t now,std::uint32_t keys) override{
        if(exchange_.state()==DepartureState::ReviewCommit){
            if(keys&KEY_A)exchange_.commitDeparture([&](const std::string& id,const std::string& hash){
                wireless_board::progress("Sending your Pokemon...", "Updating and verifying the game save.");
                const auto result=commitNativeDeparture(store_,journalRoot(root_),id,hash,error_);
                return result==HgssPublication::Committed||result==HgssPublication::AlreadyCommitted;
            },now);
            else if(keys&KEY_X)exchange_.abortDeparture(now);
        }
        exchange_.tick(now);
    }
    std::vector<std::pair<std::string,std::uint32_t>> actions() const override {
        if(exchange_.state()!=DepartureState::ReviewCommit)return {};
        if(machine_.record()->phase==HandoffPhase::HostCommitIntent)return {{"Resume verified write",KEY_A}};
        return {{"Commit departure",KEY_A},{"Cancel on both devices",KEY_X}};
    }
    std::string display()const override{
        switch(exchange_.state()){
        case DepartureState::ReviewCommit:
            if(machine_.record()->phase==HandoffPhase::HostCommitIntent)
                return "Resume interrupted save commit.\nKeep the game CLOSED.\n\n";
            return "Receiver accepted your Pokemon.\nA verified backup is ready.\nKeep the game/emulator CLOSED.\n\n";
        case DepartureState::Complete:return "Pokemon sent!\nYour game save remains on this 3DS.\nThe walker has acknowledged activation.\n";
        case DepartureState::Aborted:return "Departure cancelled.\nNo Pokemon removed from the game.\n";
        case DepartureState::Error:return "Transfer paused or failed.\nDo not delete the transfer journal.\nResume using Send to Walker.\n"+error_+"\n";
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
            wireless_board::progress("Returning your Pokemon...", "Backing up and verifying the game save.");
            ReturnFileHistory history(returnHistory(root_,offer_->walkId),PairSide::Sender);
            // Freeze the exact authenticated result before touching the save.
            if(!history.remember(*host_,*offer_,error_)){state_=State::Failed;return;}
            auto receipt=previous_?commitNativeEmptyReturn(*host_,*previous_,*offer_,journalRoot(root_),root_+"/backup",review_?&*review_:nullptr,error_):
                commitNativeReturn(*host_,*offer_,journalRoot(root_),root_+"/backup",review_?&*review_:nullptr,error_);
            if(!receipt||!history.remember(*host_,*receipt,error_)||!channel_.queue(*receipt,now)){state_=State::Failed;return;}
            state_=State::Sending;
        }
        auto msg=channel_.tick(now);
        if(state_==State::Sending&&!channel_.pending()){state_=State::Complete;return;}
        if(channel_.failed()){state_=State::Failed;return;}
        if(!msg)return;
        if(state_!=State::Waiting||!walkId(msg->walkId)){state_=State::Failed;return;}
        if(nativeRecoveryState(journalRoot(root_),msg->walkId)!=NativeRecoveryState::None){
            error_="This walk was retired for Pokemon recovery.";state_=State::Failed;return;
        }
        HandoffFileStore store(hostRoot(root_)+"/"+msg->walkId,PairSide::Sender);
        // The received ID is opaque and strictly validated. Only a verified
        // local departure journal may establish the source/trainer binding.
        if(store.load()!=HandoffStoreStatus::Ready||!store.current()){
            error_="No matching authenticated departure on this 3DS.";state_=State::Failed;return;
        }
        ReturnFileHistory history(returnHistory(root_,msg->walkId),PairSide::Sender);
        const auto intervals=history.inspect(*store.current(),error_);
        if(!intervals||msg->emptySequence>intervals->size()){state_=State::Failed;return;}
        if(msg->emptySequence){
            previous_=(*intervals)[msg->emptySequence-1].receipt;
            if(!previous_||!verifyEmptyReturnOffer(*store.current(),*previous_,*msg)){
                error_="No matching committed walker registration.";state_=State::Failed;return;
            }
        }else if(!verifyReturnOffer(*store.current(),*msg)){
            error_="No matching authenticated departure on this 3DS.";state_=State::Failed;return;
        }
        const bool retry=msg->emptySequence<intervals->size();
        if(!retry&&source_.empty()){
            error_="Choose the matching game save before receiving new results.";state_=State::Failed;return;
        }
        if(retry&&encodeReturn((*intervals)[msg->emptySequence].offer)!=encodeReturn(*msg)){
            error_="These results differ from the frozen return.";state_=State::Failed;return;
        }
        host_=*store.current();offer_=std::move(*msg);
        const auto t=std::time(nullptr);const auto* date=std::localtime(&t);
        NativeReturnDate day{};if(date){day.year=static_cast<unsigned>(date->tm_year+1900);day.month=static_cast<unsigned>(date->tm_mon+1);day.day=static_cast<unsigned>(date->tm_mday);}
        if(!source_.empty()&&(!retry||!(*intervals)[offer_->emptySequence].receipt)){
            wireless_board::progress("Preparing your stroll journal...", "Checking the selected game save.");
            review_=previous_?reviewNativeEmptyReturn(*host_,*previous_,*offer_,journalRoot(root_),source_,reviewed_,day,error_):
                reviewNativeReturn(*host_,*offer_,journalRoot(root_),source_,reviewed_,day,error_);
        }else error_=retry?"Resume the exact frozen return.":"Resume only; no new save selected.";
        state_=State::Review;
    }
    std::vector<std::pair<std::string,std::uint32_t>> actions() const override {
        if(state_!=State::Review)return {};
        return {{review_?"Backup and commit return":"Resume authorized return",KEY_A}};
    }
    std::string display()const override{
        if(state_==State::Waiting)return "Waiting for authenticated walk results.\n";
        if(state_==State::Complete)return "Return saved and receipt sent.\nThe game save has been verified.\n";
        if(state_==State::Sending)return "Return saved; sending receipt.\n";
        if(state_==State::Failed)return "Return paused or refused.\nKeep the walker session and journals.\n"+error_+"\n";
        if(!review_)return "Keep the game CLOSED.\nResume ONLY an already authorized return or resend its verified receipt.\nCannot stage a new return.\n"+error_+"\n";
        const auto& summary=review_->summary;const auto& rewards=offer_->results;
        return "Stroll journal\n\nSteps: "+std::to_string(rewards.steps)+"\nWatts added: "+std::to_string(summary.wattsAdded)+
            "\nEXP gained: "+std::to_string(summary.xpAdded)+"\nLevels gained: "+std::to_string(summary.newLevel>=summary.oldLevel?summary.newLevel-summary.oldLevel:0)+
            "\nCaught Pokemon: "+std::to_string(summary.capturedSpecies.size())+(rewards.joined?" (includes wild companion)":"")+"\nItems / gifts: "+std::to_string(rewards.items.size())+" / "+std::to_string(rewards.friendGifts.size())+
            "\n\nClose game/emulator before saving.\n";
    }
private:
    enum class State{Waiting,Review,Sending,Complete,Failed};
    ReturnChannel channel_;std::string root_,source_;const std::vector<std::uint8_t>& reviewed_;
    State state_=State::Waiting;std::optional<HandoffRecord> host_;std::optional<ReturnMessage> offer_;
    std::optional<NativeReturnReview> review_;std::optional<ReturnMessage> previous_;std::string error_;
};

bool runSender(const std::string& root,HandoffFileStore& store,StrollHandoff& machine,
               NativeConnection method=NativeConnection::Choose){
    return runNativeWireless(ReceivePurpose::Walk,PairSide::Sender,[&](SecureLink& link)->std::unique_ptr<NativeWirelessTask>{
        std::string error;
        if(!machine.record())return {};
        const auto tx=readHgssTransactionIdentity(journalRoot(root),machine.record()->offer.walkId,error);
        // A connected radio and code comparison do not expose the Pokémon.
        // Before the departure exchange can queue its first offer, persist
        // proof that local abandonment is no longer safe.
        if(!tx||!markHgssDraftExposed(*tx))return {};
        return std::make_unique<SenderTask>(link,store,machine,root);
    },{},method);
}
bool openStore(HandoffFileStore& store){
    auto status=store.load();if(status==HandoffStoreStatus::NeedsRecovery)status=store.recoverTail();
    return status==HandoffStoreStatus::Ready||status==HandoffStoreStatus::Empty;
}
std::vector<std::string> savedWalks(const std::string& root,bool* verified=nullptr){
    std::vector<std::string> ids;
    auto* d=opendir(hostRoot(root).c_str());
    if(!d){if(verified)*verified=errno==ENOENT;return ids;}
    bool ok=true;
    for(;;){
        errno=0;auto* entry=readdir(d);
        if(!entry){ok=errno==0;break;}
        if(walkId(entry->d_name))ids.emplace_back(entry->d_name);
    }
    if(closedir(d)!=0)ok=false;
    if(verified)*verified=ok;
    std::sort(ids.begin(),ids.end());return ids;
}
struct PendingDeparture {
    std::string id,name;
    bool canStartNew=false,retired=false,retirePending=false;
};
std::optional<std::vector<PendingDeparture>> pendingDepartures(const std::string& root){
    std::vector<PendingDeparture> pending;bool verified=false;
    const auto ids=savedWalks(root,&verified);if(!verified)return {};
    for(const auto& id:ids){
        if(nativeRecoveryState(journalRoot(root),id)!=NativeRecoveryState::None)continue;
        HandoffFileStore store(hostRoot(root)+"/"+id,PairSide::Sender);
        const auto status=store.load();
        if(status==HandoffStoreStatus::Error||status==HandoffStoreStatus::NeedsRecovery){
            pending.push_back({id,"Recovery: "+id.substr(0,8)});continue;
        }
        if(!store.current())continue;
        const auto& record=*store.current();const auto phase=record.phase;
        if(phase==HandoffPhase::HostDone||phase==HandoffPhase::HostCancelDone)continue;
        std::string why;auto session=parseWalkSession(record.offer.document,why);
        std::string name=session?std::string(session->view().companion.name):id.substr(0,8);
        auto tx=readHgssTransactionIdentity(journalRoot(root),id,why);
        const auto draft=tx?hgssDraftState(*tx):HgssDraftState::Unknown;
        // Locally retired drafts are tombstones too. A reset is not complete
        // until BOTH retirement and the durable cancelled handoff exist.
        if(phase==HandoffPhase::HostCancelled&&draft==HgssDraftState::Retired)continue;
        const bool offered=phase==HandoffPhase::HostOffered&&record.offer.walkId==id;
        pending.push_back({id,name+" ("+id.substr(0,8)+")",
            offered&&(draft==HgssDraftState::Fresh||draft==HgssDraftState::RetirePending||draft==HgssDraftState::Retired),
            draft==HgssDraftState::Retired,draft==HgssDraftState::RetirePending});
    }
    return pending;
}
NativeDepartureGate choosePendingDeparture(const std::string& root,bool contextual){
    for(;;){
        auto inspected=pendingDepartures(root);
        if(!inspected){confirm("Cannot inspect existing wireless departures. Files retained.");return NativeDepartureGate::Back;}
        auto& pending=*inspected;
        if(pending.empty()){
            if(contextual)return NativeDepartureGate::Choose;
            if(!confirm("No incomplete wireless departures."))return NativeDepartureGate::Back;
            return NativeDepartureGate::Back;
        }
        std::size_t i=0;
        if(pending.size()>1){
            std::vector<std::string> names;
            for(const auto& p:pending)names.push_back(p.name);
            names.push_back("Back");
            const auto selected=wireless_board::choose("Unfinished wireless sends",
                "Choose the pending wireless send to resolve.",names,true,"Game saves");
            if(selected==-2)return NativeDepartureGate::Exit;
            if(selected<0||std::size_t(selected)>=pending.size())return NativeDepartureGate::Back;
            i=static_cast<std::size_t>(selected);
        }
        const auto& p=pending[i];
        std::vector<std::string> choices;
        if(!p.retired&&!p.retirePending)choices.push_back("Resume wireless send");
        if(p.canStartNew)choices.push_back(p.retired||p.retirePending?"Finish starting over":"Start new transfer");
        choices.push_back("Back");
        const auto option=wireless_board::choose("Unfinished wireless send",
            p.name+(p.canStartNew?
                "\nYou may start over only after verifying the original game save is untouched.":
                "\nReconnect to the same walker to resume or complete the existing transfer."),choices,true,"Game saves");
        if(option==-2)return NativeDepartureGate::Exit;
        if(option<0||std::size_t(option)>=choices.size()-1)return NativeDepartureGate::Back;
        HandoffFileStore store(hostRoot(root)+"/"+p.id,PairSide::Sender);
        if(!openStore(store)||!store.current()||store.current()->offer.walkId!=p.id){
            confirm("Cannot verify the durable departure journal. Files retained.");return NativeDepartureGate::Back;
        }
        StrollHandoff machine(PairSide::Sender,store.persistence());
        if(!machine.restore(*store.current())){confirm("Invalid departure state. Files retained.");return NativeDepartureGate::Back;}
        if(choices[option]=="Resume wireless send")
            return runSender(root,store,machine)?NativeDepartureGate::Back:NativeDepartureGate::Exit;
        if(machine.record()->phase!=HandoffPhase::HostOffered){
            confirm("The wireless state changed. Resume the pending transfer instead.");return NativeDepartureGate::Back;
        }
        const auto yes=wireless_board::choose("Start a new transfer?",
            "Close the game and emulator first. Verify that no offer reached another device and the original save remains untouched.",
            {"Verify and start over","Keep pending"},true,"Game saves");
        if(yes==-2)return NativeDepartureGate::Exit;
        if(yes!=0)return NativeDepartureGate::Back;
        std::string error;
        bool retired=false;
        {
            wireless_board::Graphics graphics;
            wireless_board::progress("Verifying unused departure...", "Checking the original save and backup.");
            retired=retireNativeDraft(*machine.record(),journalRoot(root),error)&&machine.cancelHost();
        }
        if(!retired){
            confirm(error.empty()?"Could not durably retire the draft. Keep the journals and retry.":error);
            return NativeDepartureGate::Back;
        }
        // Nothing was deleted. Re-scan all pending drafts, including legacy
        // records. Independent completed strolls never block a new departure.
        if(!contextual){confirm("The unused departure was retired. You can send a new Pokemon.");return NativeDepartureGate::Back;}
    }
}
bool resumeDeparture(const std::string& root){
    return choosePendingDeparture(root,false)!=NativeDepartureGate::Exit;
}
}
NativeDepartureGate openNativeSend(const std::string& root){return choosePendingDeparture(root,true);}
bool sendNativeWalk(const std::string& root,const NativeAssetPack& assets,const std::string& source,
    const std::vector<std::uint8_t>& reviewed,unsigned box,unsigned slot,unsigned courseId,std::string& error,const LocalWalkRules& rules,NativeConnection method){
    const auto pending=pendingDepartures(root);
    if(!pending||!pending->empty()){
        confirm("A wireless send needs attention. Reopen Send to Walker to resolve it.");
        return true; // close the picker; never stage a second unresolved draft
    }
    if(!nativeSaveSlot(source)){error="Choose a .sav or numbered .sav file.";return false;}
    // The shared review already required the game to be closed; selecting
    // the method is explicit departure preparation, never save publication.
    if(method==NativeConnection::Choose){error="Choose the connection method before preparing the departure.";return false;}
    std::optional<wireless_board::Graphics> backupScreen(std::in_place);
    wireless_board::progress("Preparing your Pokemon...", "Creating and verifying a save backup.");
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
    if(store.load()!=HandoffStoreStatus::Empty){
        backupScreen.reset();confirm("Cannot open new handoff journal. Reopen Send to Walker.");return true;
    }
    StrollHandoff machine(PairSide::Sender,store.persistence());
    if(!machine.startHost(dep->sessionDocument,dep->hostContextHash)){
        backupScreen.reset();confirm("Could not retain departure state; the source is unchanged. Reopen Send to Walker.");return true;
    }
    // This proof is created only at initial durable staging, not inferred
    // from HostOffered (which is also the legacy phase after transmission).
    if(!markHgssDraftFresh(dep->transaction)){
        backupScreen.reset();confirm("Could not record the new wireless draft. Resume via Send to Walker.");return true;
    }
    backupScreen.reset();
    (void)runSender(root,store,machine,method);return true;
}
bool runNativeReceiveWalkResults(const std::string& root){
    if(!confirm("Receive the results of a stroll.\nClose the game or emulator.\nSelect the correct game save."))return true;
    bool open=true;
    const auto result=runSaveSourcePicker([&](const std::string& source,
        const std::vector<std::uint8_t>& reviewed,std::string& notice){
        if(!nativeSaveSlot(source)){notice="Choose a .sav or numbered .sav file.";return false;}
        open=runNativeWireless(ReceivePurpose::Return,PairSide::Receiver,[&](SecureLink& link){
            return std::make_unique<ReturnTask>(link,root,source,reviewed);
        });return true;
    });return result&&open;
}

namespace {
bool recoverLostWalker(const std::string& root){
    std::vector<std::string> walks;
    std::vector<std::string> labels;
    for(const auto& id:savedWalks(root)){
        HandoffFileStore store(hostRoot(root)+"/"+id,PairSide::Sender);
        if(store.load()!=HandoffStoreStatus::Ready||!store.current()||store.current()->offer.walkId!=id)continue;
        std::string reason;
        if(!mayRecoverNativeWalk(*store.current(),journalRoot(root),returnHistory(root,id),reason))continue;
        auto s=parseWalkSession(store.current()->offer.document,reason);
        std::string name=s?std::string(s->view().companion.name):"Stroll";
        if(nativeRecoveryState(journalRoot(root),id)==NativeRecoveryState::Pending)name="Resume recovery: "+name;
        labels.push_back(name+" ("+id.substr(0,8)+")");walks.push_back(id);
    }
    labels.push_back("Back");
    const auto choice=wireless_board::choose("Recover Pokemon",walks.empty()?
        "No committed walks can be recovered. An authorized return must be resumed.":
        "Select the Pokemon to bring back without the other walker.",labels);
    if(choice<0)return choice!=-2;
    if(std::size_t(choice)>=walks.size())return true;
    const auto& id=walks[choice];
    HandoffFileStore selected(hostRoot(root)+"/"+id,PairSide::Sender);
    if(selected.load()!=HandoffStoreStatus::Ready||!selected.current()||selected.current()->offer.walkId!=id){
        confirm("The original departure journal could not be reopened.");return true;
    }
    const auto& walk=*selected.current();
    const auto run=[&](const std::string& source,const std::vector<std::uint8_t>* reviewed,std::string& notice){
        if(!confirm("Close the game or emulator.\nRecover the original Pokemon with no rewards. The old walk can no longer return."))
            return true;
        std::string error;
        wireless_board::progress("Recovering your Pokemon...", "Backing up and verifying the game save.");
        const auto result=recoverNativeWalk(walk,journalRoot(root),returnHistory(root,id),root+"/backup",source,reviewed,error);
        const bool done=result==HgssPublication::Committed||result==HgssPublication::AlreadyCommitted;
        if(!done){notice=error;return false;}
        confirm("Pokemon recovered to the PC Box.\nNo stroll rewards were applied.");return true;
    };
    if(nativeRecoveryState(journalRoot(root),id)==NativeRecoveryState::Pending){
        std::string notice;
        if(!run({},nullptr,notice))confirm(notice);
        return true;
    }
    return runSaveSourcePicker([&](const std::string& source,const std::vector<std::uint8_t>& reviewed,std::string& notice){
        if(!nativeSaveSlot(source)){notice="Choose a .sav or numbered .sav file.";return false;}
        return run(source,&reviewed,notice);
    });
}
}
bool runNativeRemoteRecovery(const std::string& root){
    const auto choice=wireless_board::choose("Transfer recovery",
        "Resume a transfer or bring back a Pokemon from a lost walker.\nKeep the game or emulator closed.",
        {"Resume interrupted departure","Resume authorized return","Recover lost walker Pokemon","Back"});
    if(choice<0)return choice!=-2;
    if(choice==0)return resumeDeparture(root);
    if(choice==2)return recoverLostWalker(root);
    if(choice==1){
        if(!confirm("Resume a previously authorized return.\nClose the game/emulator.\nNo new return can be authorized here."))return true;
        const std::string noSource;const std::vector<std::uint8_t> noBytes;
        return runNativeWireless(ReceivePurpose::Return,PairSide::Receiver,[&](SecureLink& link){
            return std::make_unique<ReturnTask>(link,root,noSource,noBytes);
        });
    }
    return true;
}
}
