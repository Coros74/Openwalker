#include "native_wireless.hpp"
#include "pwx/trainer_lcd.hpp"
#include "pwx/receive_lcd.hpp"
#include "wireless_board.hpp"
#include "wifi_network.hpp"
#include "native_uds.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include <3ds.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

namespace pwx::platform {
namespace {
using namespace transport;
std::uint64_t nowMs(){
    const auto ticks=svcGetSystemTick();
    return (ticks/SYSCLOCK_ARM11)*1000+(ticks%SYSCLOCK_ARM11)*1000/SYSCLOCK_ARM11;
}
int lcdInput(std::uint32_t keys,std::size_t count,std::size_t& selected){
    if(!count)return -1;
    if(keys&(KEY_DLEFT|KEY_CPAD_LEFT))selected=(selected+count-1)%count;
    else if(keys&(KEY_DRIGHT|KEY_CPAD_RIGHT))selected=(selected+1)%count;
    if(keys&KEY_A)return static_cast<int>(selected);
    return -1;
}
void paintLcd(const TrainerLcdPaint& paint,std::string_view text,std::string_view option,bool browse,
    std::string_view code={},std::string_view position={},std::string_view heading="TRAINER LINK"){
    Framebuffer screen;drawTrainerLcd(screen,text,option,browse,code,position,heading);paint(screen);
    gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
}
int chooseLcd(const TrainerLcdPaint& paint,std::string_view message,const std::vector<std::string>& labels,
              std::string_view heading="TRAINER LINK"){
    std::size_t selected=0;
    paintLcd(paint,message,labels[0],true,{},{},heading);
    while(aptMainLoop()){
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)return -2;
        if(keys&KEY_B)return -1;
        if(const auto result=lcdInput(keys,labels.size(),selected);result>=0)return result;
        paintLcd(paint,message,labels[selected],true,{},{},heading);
    }
    return -2;
}
class WirelessScreen {
public:
    WirelessScreen(ReceivePurpose p,PairSide s,const TrainerWirelessFactory& f,bool local,std::string alias,
                   const TrainerLcdPaint& lcd={}):purpose_(p),side_(s),factory_(f),
                   local_(local),alias_(std::move(alias)),lcd_(lcd){}
    ~WirelessScreen(){stop();}
    bool run(){
        aptHookCookie hook{};
        aptHook(&hook,[](APT_HookType e,void* p){
            auto& self=*static_cast<WirelessScreen*>(p);
            if(e==APTHOOK_ONSLEEP||e==APTHOOK_ONEXIT||(e==APTHOOK_ONSUSPEND&&!self.keyboard_)){
                self.suspended_=true;
                self.stop();
            }
        },this);
        std::unique_ptr<wireless_board::Graphics> graphics;
        if(!lcd_)graphics=std::make_unique<wireless_board::Graphics>();
        start();
        bool appOpen=true;
        while(aptMainLoop()){
            if(suspended_)break;
            hidScanInput();const auto keys=hidKeysDown();
            if(keys&KEY_START){appOpen=false;break;}
            if((keys&KEY_B)&&(!task_||task_->mayLeave()))break;
            auto now=nowMs();
            const auto stateId=screenState();
            const auto choices=options();
            const bool same=stateId==lastState_&&choices==lastOptions_;
            if(!same&&!lcd_)selected_=0;
            const auto offset=wireless_board::offsetFor(selected_);
            int choice=-1;
            if(same){
                if(receiveLcd()){
                    if(keys&(KEY_DLEFT|KEY_CPAD_LEFT))receiveMenu_.move(-1);
                    else if(keys&(KEY_DRIGHT|KEY_CPAD_RIGHT))receiveMenu_.move(1);
                    if(keys&KEY_A)choice=receiveMenu_.select();
                }else choice=lcd_?lcdInput(keys,choices.size(),selected_):
                    wireless_board::input(keys,choices.size(),selected_,offset);
            }
            const bool back=choice>=0&&std::size_t(choice)+1==choices.size()&&(!task_||task_->mayLeave());
            if(back)break;
            if(task_){
                const auto actions=task_->actions();
                const auto action=choice>=0&&std::size_t(choice)<actions.size()?actions[choice].second:0;
                if(receiveLcd()&&action==KEY_B&&task_->mayLeave())break; // Keep rewards, no approval.
                pilot_->tick(now);
                task_->tick(now,action);
            }else if(pilot_){
                const auto before=pilot_->state();
                if(before==PilotState::Browsing){
                    if(trainerLcd()&&!local_){
                        if(choice>=0&&std::size_t(choice)<shown_.size())
                            pilot_->selectTrainer(shown_[choice].beacon.id,shown_[choice].ipv4,now);
                    }else if(choice>=0&&std::size_t(choice)==shown_.size()){
                        enterAddress();if(suspended_)break;now=nowMs();
                    }else if(choice>=0&&std::size_t(choice)<shown_.size()){
                        if(const auto e=endpointFor(shown_[choice]))pilot_->connect(*e,now);
                    }
                }else if(before==PilotState::Confirm&&choice==0)pilot_->approve(now);
                else if(before==PilotState::Error&&choice==0)start();
                if(pilot_){
                    const auto state=pilot_->tick(now);
                    if(state==PilotState::Paired){
                        if(auto* link=pilot_->pairedLink())task_=factory_(*link,pilot_->side());
                        if(!task_){stop();error_="Cannot start transfer. No new save changes made.";}
                    }else if(state==PilotState::Browsing)updateCandidates(now);
                }
            }else if(local_&&localActive_)localTick(now,choice);
            else if(choice==0)start();
            render();
        }
        if(!aptMainLoop())appOpen=false;
        aptUnhook(&hook);stop();return appOpen;
    }
private:
    ReceivePurpose purpose_;PairSide side_;const TrainerWirelessFactory& factory_;
    const bool local_;
    const std::string alias_;
    const TrainerLcdPaint lcd_;
    ReceiveLcdMenu receiveMenu_;
    bool trainerLcd()const{return lcd_&&purpose_==ReceivePurpose::TrainerExchange;}
    bool receiveLcd()const{return lcd_&&purpose_==ReceivePurpose::Walk&&side_==PairSide::Receiver;}
    void paintLcdStatus(std::string_view message){
        paintLcd(lcd_,message,"",false,{},{},receiveLcd()?"RECEIVE POKEMON":"TRAINER LINK");
    }
    ThreeDSWifi wifi_;NativeUds uds_;std::unique_ptr<ConnectionPilot> pilot_;
    bool localActive_=false,localJoining_=false;
    std::uint64_t localStart_=0,lastScan_=0;
    std::vector<LocalWirelessPeer> localPeers_;
    std::unique_ptr<NativeWirelessTask> task_;
    std::vector<Candidate> shown_;std::size_t selected_=0;
    std::string error_;std::vector<std::string> lastOptions_;int lastState_=-2;bool suspended_=false,keyboard_=false;
    int screenState()const{
        if(task_)return 100;
        if(pilot_)return static_cast<int>(pilot_->state());
        if(localActive_)return localJoining_?-4:side_==PairSide::Receiver?-3:-5;
        return -1;
    }
    void stop(){
        task_.reset();pilot_.reset();wifi_.close();uds_.close();shown_.clear();localPeers_.clear();
        localActive_=localJoining_=false;lastScan_=0;selected_=0;
    }
    void startLocalLink(std::unique_ptr<ByteStream> stream,std::uint64_t now){
        if(!stream)return;
        pilot_=std::make_unique<ConnectionPilot>(purpose_);
        pilot_->startConnected(std::move(stream),side_,now);
    }
    void localTick(std::uint64_t now,int choice){
        if(now<localStart_||now-localStart_>=(localJoining_?20000:120000)){
            error_="Local wireless timed out. Try again.";uds_.close();localActive_=false;return;
        }
        if(side_==PairSide::Receiver||localJoining_){
            startLocalLink(uds_.accept(),now);
        }else if(choice>=0&&std::size_t(choice)<localPeers_.size()){
            localJoining_=true;localStart_=now;
            if(lcd_)paintLcdStatus("Connecting");
            else wireless_board::paint("Local wireless","Connecting to the selected 3DS...",{},0);
            startLocalLink(uds_.join(localPeers_[choice]),nowMs());
        }else if(!lastScan_||now-lastScan_>=1800){
            lastScan_=now;
            // UDS scanning is synchronous. Paint a live status before IPC.
            if(lcd_)paintLcdStatus("Looking for trainers");
            else wireless_board::paint("Local wireless","Searching for nearby 3DS receivers...",{"Disconnect / Back"},0);
            std::optional<DatagramSessionId> previous;
            const bool wasEmpty=localPeers_.empty();
            if(lcd_&&selected_<localPeers_.size())previous=localPeers_[selected_].id;
            if(!uds_.scan(localPeers_)){error_=uds_.error();localActive_=false;return;}
            if(lcd_&&!wasEmpty){
                selected_=localPeers_.size();
                if(previous)for(std::size_t j=0;j<localPeers_.size();++j)
                    if(localPeers_[j].id==*previous){selected_=j;break;}
            }
            lastScan_=nowMs();
            // Render preserves the selected label only if still present.
        }
        if(!uds_.error().empty()&&!pilot_){error_=uds_.error();localActive_=false;}
    }
    void start(){
        stop();error_.clear();
        if(local_){
            if(lcd_)paintLcdStatus("Starting local link");
            else wireless_board::paint("Local wireless","Starting local wireless...",{},0);
            localActive_=uds_.open(purpose_,side_==PairSide::Receiver,alias_);
            if(!localActive_)error_=uds_.error();
            localStart_=nowMs();return;
        }
        if(receiveLcd())paintLcdStatus("Starting Wi-Fi");
        if(!wifi_.open()){error_="Could not start 3DS Wi-Fi.";return;}
        const auto a=wifi_.address();
        if(!a){wifi_.close();error_="Connect to Wi-Fi in System Settings.";return;}
        pilot_=std::make_unique<ConnectionPilot>(purpose_);
        if(trainerLcd())pilot_->startTrainerRoster(a->ipv4,a->netmask,a->broadcast,alias_,nowMs(),true);
        else if(side_==PairSide::Receiver)pilot_->startReceive(a->ipv4,a->netmask,a->broadcast,alias_.empty()?"OpenWalker 3DS":alias_,nowMs(),true);
        else pilot_->startBrowse(a->ipv4,a->netmask,nowMs());
    }
    void enterAddress(){
        stop();consoleInit(GFX_BOTTOM,nullptr);SwkbdState keyboard{};std::array<char,64> text{};
        swkbdInit(&keyboard,SWKBD_TYPE_WESTERN,2,21);
        swkbdSetHintText(&keyboard,"IPv4 address or IPv4:port");
        keyboard_=true;const auto button=swkbdInputText(&keyboard,text.data(),text.size());keyboard_=false;
        wireless_board::Graphics::enable();
        if(suspended_)return;
        start();
        if(pilot_&&button==SWKBD_BUTTON_CONFIRM)pilot_->connect(text.data(),nowMs());
    }
    void updateCandidates(std::uint64_t now){
        auto peers=pilot_->candidates(now);
        if(trainerLcd()&&lastState_==static_cast<int>(PilotState::Browsing)){
            const bool hadSelection=selected_<shown_.size();
            auto index=peers.size();
            if(hadSelection)for(std::size_t j=0;j<peers.size();++j)
                if(trainerRosterKey(peers[j])==trainerRosterKey(shown_[selected_])){index=j;break;}
            // When discovery first finds a peer, highlight it, not Back.
            selected_=shown_.empty()&&!peers.empty()?0:index;
        }
        shown_=std::move(peers);
    }
    std::vector<std::string> options() const {
        std::vector<std::string> rows;
        if(task_){
            for(const auto& action:task_->actions())rows.push_back(action.first);
        }else if(localActive_&&!pilot_){
            if(side_==PairSide::Sender&&!localJoining_)
                for(const auto& peer:localPeers_)rows.push_back(peer.alias);
        }else if(!pilot_||pilot_->state()==PilotState::Error)rows.push_back("Retry");
        else if(pilot_->state()==PilotState::Browsing){
            for(const auto& c:shown_){
                if(trainerLcd()&&pilot_->waitingForTrainer())break;
                const auto e=endpointFor(c);
                if(trainerLcd())rows.push_back(c.beacon.deviceName);
                else rows.push_back(c.beacon.deviceName.substr(0,10)+(e?" "+formatEndpoint(*e):""));
            }
            if(!trainerLcd())rows.push_back("Enter IP address");
        }else if(pilot_->state()==PilotState::Confirm)rows.push_back("Codes match");
        if(!task_||task_->mayLeave())rows.push_back(receiveLcd()&&task_?task_->lcdExitLabel():lcd_?"Back":"Disconnect / Back");
        return rows;
    }
    void render(){
        std::string details,codeText;
        if(task_)details=task_->display();
        else if(!pilot_){
            if(localActive_)details=localJoining_?"Connecting to a nearby 3DS...":
                side_==PairSide::Receiver?"Waiting for a nearby 3DS sender.\n"+uds_.alias():
                "Choose a nearby 3DS receiver. No router is needed.";
            else details=error_;
        }
        else{
            const auto state=pilot_->state();details=pilot_->message();
            if(state==PilotState::ReceiveWaiting){
                if(const auto endpoint=pilot_->receiverEndpoint())details+="\nThis 3DS: "+formatEndpoint(*endpoint);
                details+="\nUse direct IP if discovery fails.";
            }else if(state==PilotState::Confirm||state==PilotState::WaitingPeer){
                if(const auto code=pilot_->pairingCode()){
                    codeText=formatPairingCode(*code);
                    details="Compare all six digits on both screens.\n\n"+details;
                }
            }
        }
        const auto rows=options();
        const auto stateId=screenState();
        if(stateId!=lastState_||rows!=lastOptions_){
            const bool browsing=!task_&&((pilot_&&pilot_->state()==PilotState::Browsing)||(!pilot_&&localActive_&&!localJoining_&&side_==PairSide::Sender));
            std::optional<std::string> previous;
            if(!lcd_&&browsing&&stateId==lastState_&&selected_<lastOptions_.size())previous=lastOptions_[selected_];
            if(!lcd_||!browsing||stateId!=lastState_)
                selected_=(task_&&!task_->actions().empty()&&task_->mayLeave())||
                      (!task_&&pilot_&&pilot_->state()==PilotState::Confirm)?rows.size()-1:0;
            if(previous){
                const auto it=std::find(rows.begin(),rows.end(),*previous);
                if(it!=rows.end())selected_=it-rows.begin();
                else selected_=local_?rows.size()-1:rows.size()-2; // disappeared: never select a different receiver
            }
        }
        lastState_=stateId;lastOptions_=rows;
        selected_=rows.empty()?0:std::min(selected_,rows.size()-1);
        const auto sel=selected_;
        if(receiveLcd()){
            // Use receiver semantics, not the trainer roster, and keep the
            // complete endpoint visible on one page for Direct Connect.
            if(!task_&&pilot_){
                if(pilot_->state()==PilotState::ReceiveWaiting){
                    if(const auto endpoint=pilot_->receiverEndpoint())
                        details="Waiting for sender\n"+formatEndpoint(*endpoint);
                }else if(pilot_->state()==PilotState::Confirm)details="Match all six digits";
                else if(pilot_->state()==PilotState::WaitingPeer)details="Sender: check code";
            }else if(!task_&&localActive_)details="Waiting for sender\n"+uds_.alias();
            receiveMenu_.update(stateId,std::move(details),std::move(codeText),rows,!task_||task_->mayLeave());
            Framebuffer screen;receiveMenu_.draw(screen);lcd_(screen);
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
            return;
        }
        if(lcd_){
            if(!task_&&pilot_){
                if(pilot_->state()==PilotState::Confirm)details="Match all six digits";
                else if(pilot_->state()==PilotState::WaitingPeer){details="Other trainer: check";}
                else if(pilot_->waitingForTrainer())details="Waiting for trainer\nto pick you";
                else if(pilot_->state()==PilotState::Browsing)details=shown_.empty()?"Looking for trainers":"Pick each other";
                else if(pilot_->state()==PilotState::Pairing||pilot_->state()==PilotState::Connecting)details="Connecting";
            }else if(!task_&&localActive_){
                details=localJoining_?"Connecting":side_==PairSide::Receiver?"Waiting for trainer":
                    localPeers_.empty()?"Looking for trainers":"Choose a trainer";
            }
            const auto count=pilot_&&!pilot_->waitingForTrainer()&&pilot_->state()==PilotState::Browsing?shown_.size():
                             !pilot_&&localActive_&&!localJoining_?localPeers_.size():0;
            const auto position=sel<count?std::to_string(sel+1)+"/"+std::to_string(count):"";
            paintLcd(lcd_,details,rows.empty()?"":rows[sel],rows.size()>1,codeText,position);
            return;
        }
        wireless_board::paint(purpose_==ReceivePurpose::TrainerExchange?"Trainer encounter":purpose_==ReceivePurpose::Walk?
            (side_==PairSide::Sender?"Send to Walker":"Receive Pokemon"):
            (side_==PairSide::Sender?"Return Pokemon":"Receive Walk Results"),
            details,rows,sel,wireless_board::offsetFor(sel),codeText);
    }
};
}
bool runNativeReceiveWireless(const NativeWirelessFactory& factory,const TrainerLcdPaint& paint){
    const auto choice=chooseLcd(paint,"Connection type",{"Wi-Fi","Local wireless","Back"},"RECEIVE POKEMON");
    if(choice<0||choice==2)return choice!=-2;
    const TrainerWirelessFactory adapt=[&](SecureLink& link,PairSide){return factory(link);};
    return WirelessScreen(ReceivePurpose::Walk,PairSide::Receiver,adapt,choice==1,{},paint).run();
}
bool showNativeReceiveNotice(const TrainerLcdPaint& paint,std::string message){
    ReceiveLcdMenu menu;menu.update(0,std::move(message),{},{"Back"},true);
    while(aptMainLoop()){
        Framebuffer screen;menu.draw(screen);paint(screen);
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)return false;
        if(keys&KEY_B)return true;
        if(keys&(KEY_DLEFT|KEY_CPAD_LEFT))menu.move(-1);
        else if(keys&(KEY_DRIGHT|KEY_CPAD_RIGHT))menu.move(1);
        if((keys&KEY_A)&&menu.select()>=0)return true;
    }
    return false;
}
bool runNativeTrainerWireless(const TrainerWirelessFactory& factory,std::string alias,const TrainerLcdPaint& paint){
    const auto choice=chooseLcd(paint,"Connection type",{"Wi-Fi","Local wireless","Back"});
    if(choice<0||choice==2)return choice!=-2;
    auto side=PairSide::Sender;
    if(choice==1){
        const auto role=chooseLcd(paint,"3DS local wireless\nChoose opposite roles",{"Find trainer","Wait for trainer","Back"});
        if(role<0||role==2)return role!=-2;
        side=role==0?PairSide::Sender:PairSide::Receiver;
    }
    return WirelessScreen(ReceivePurpose::TrainerExchange,side,factory,choice==1,std::move(alias),paint).run();
}
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,const NativeWirelessFactory& factory,std::string alias){
    return runNativeWireless(purpose,side,factory,std::move(alias),NativeConnection::Choose);
}
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,const NativeWirelessFactory& factory,std::string alias,
                       NativeConnection method){
    if(method==NativeConnection::Choose){
        const auto choice=wireless_board::choose("Connection method",
            "Wi-Fi works across platforms. Local wireless connects two 3DS devices without a router.",
            {"Wi-Fi","Local wireless (3DS)","Back"});
        if(choice<0||choice==2)return choice!=-2;
        method=choice==1?NativeConnection::LocalWireless:NativeConnection::Wifi;
    }
    const TrainerWirelessFactory adapt=[&](transport::SecureLink& link,transport::PairSide){return factory(link);};
    return WirelessScreen(purpose,side,adapt,method==NativeConnection::LocalWireless,std::move(alias)).run();
}
}

