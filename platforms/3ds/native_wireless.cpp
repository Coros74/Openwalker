#include "native_wireless.hpp"
#include "wireless_board.hpp"
#include "wifi_network.hpp"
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
class WirelessScreen {
public:
    WirelessScreen(ReceivePurpose p,PairSide s,const NativeWirelessFactory& f):purpose_(p),side_(s),factory_(f){}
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
        wireless_board::Graphics graphics;
        start();
        bool appOpen=true;
        while(aptMainLoop()){
            if(suspended_)break;
            hidScanInput();const auto keys=hidKeysDown();
            if(keys&KEY_START){appOpen=false;break;}
            if((keys&KEY_B)&&(!task_||task_->mayLeave()))break;
            auto now=nowMs();
            const auto stateId=task_?100:pilot_?static_cast<int>(pilot_->state()):-1;
            const auto choices=options();
            const bool same=stateId==lastState_&&choices==lastOptions_;
            if(!same)selected_=0;
            const auto offset=wireless_board::offsetFor(selected_);
            const auto choice=same?wireless_board::input(keys,choices.size(),selected_,offset):-1;
            const bool back=choice>=0&&std::size_t(choice)+1==choices.size()&&(!task_||task_->mayLeave());
            if(back)break;
            if(task_){
                const auto actions=task_->actions();
                const auto action=choice>=0&&std::size_t(choice)<actions.size()?actions[choice].second:0;
                pilot_->tick(now);
                task_->tick(now,action);
            }else if(pilot_){
                const auto before=pilot_->state();
                if(before==PilotState::Browsing){
                    if(choice>=0&&std::size_t(choice)==shown_.size()){
                        enterAddress();if(suspended_)break;now=nowMs();
                    }else if(choice>=0&&std::size_t(choice)<shown_.size()){
                        if(const auto e=endpointFor(shown_[choice]))pilot_->connect(*e,now);
                    }
                }else if(before==PilotState::Confirm&&choice==0)pilot_->approve(now);
                else if(before==PilotState::Error&&choice==0)start();
                if(pilot_){
                    const auto state=pilot_->tick(now);
                    if(state==PilotState::Paired){
                        if(auto* link=pilot_->pairedLink())task_=factory_(*link);
                        if(!task_){stop();error_="Cannot start transfer. No new save changes made.";}
                    }else if(state==PilotState::Browsing)updateCandidates(now);
                }
            }else if(choice==0)start();
            render();
        }
        if(!aptMainLoop())appOpen=false;
        aptUnhook(&hook);stop();return appOpen;
    }
private:
    ReceivePurpose purpose_;PairSide side_;const NativeWirelessFactory& factory_;
    ThreeDSWifi wifi_;std::unique_ptr<ConnectionPilot> pilot_;
    std::unique_ptr<NativeWirelessTask> task_;
    std::vector<Candidate> shown_;std::size_t selected_=0;
    std::string error_;std::vector<std::string> lastOptions_;int lastState_=-2;bool suspended_=false,keyboard_=false;
    void stop(){task_.reset();pilot_.reset();wifi_.close();shown_.clear();selected_=0;}
    void start(){
        stop();error_.clear();
        if(!wifi_.open()){error_="Could not start 3DS Wi-Fi.";return;}
        const auto a=wifi_.address();
        if(!a){wifi_.close();error_="Connect to Wi-Fi in System Settings.";return;}
        pilot_=std::make_unique<ConnectionPilot>(purpose_);
        if(side_==PairSide::Receiver)pilot_->startReceive(a->ipv4,a->netmask,a->broadcast,"OpenWalker 3DS",nowMs(),true);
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
        shown_=pilot_->candidates(now);
    }
    std::vector<std::string> options() const {
        std::vector<std::string> rows;
        if(task_){
            for(const auto& action:task_->actions())rows.push_back(action.first);
        }else if(!pilot_||pilot_->state()==PilotState::Error)rows.push_back("Retry");
        else if(pilot_->state()==PilotState::Browsing){
            for(const auto& c:shown_){
                const auto e=endpointFor(c);
                rows.push_back(c.beacon.deviceName.substr(0,10)+(e?" "+formatEndpoint(*e):""));
            }
            rows.push_back("Enter IP address");
        }else if(pilot_->state()==PilotState::Confirm)rows.push_back("Codes match");
        if(!task_||task_->mayLeave())rows.push_back("Disconnect / Back");
        return rows;
    }
    void render(){
        std::string details,codeText;
        if(task_)details=task_->display();
        else if(!pilot_)details=error_;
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
        const auto stateId=task_?100:pilot_?static_cast<int>(pilot_->state()):-1;
        if(stateId!=lastState_||rows!=lastOptions_){
            const bool browsing=pilot_&&!task_&&pilot_->state()==PilotState::Browsing;
            std::optional<std::string> previous;
            if(browsing&&stateId==lastState_&&selected_<lastOptions_.size())previous=lastOptions_[selected_];
            selected_=(task_&&!task_->actions().empty()&&task_->mayLeave())||
                      (!task_&&pilot_&&pilot_->state()==PilotState::Confirm)?rows.size()-1:0;
            if(previous){
                const auto it=std::find(rows.begin(),rows.end(),*previous);
                if(it!=rows.end())selected_=it-rows.begin();
                else selected_=rows.size()-2; // disappeared: select direct IP, not a different peer
            }
        }
        lastState_=stateId;lastOptions_=rows;
        selected_=rows.empty()?0:std::min(selected_,rows.size()-1);
        const auto sel=selected_;
        wireless_board::paint(purpose_==ReceivePurpose::Walk?
            (side_==PairSide::Sender?"Send Pokemon":"Receive Pokemon"):
            (side_==PairSide::Sender?"Send walk results":"Receive walk results"),
            details,rows,sel,wireless_board::offsetFor(sel),codeText);
    }
};
}
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,const NativeWirelessFactory& factory){
    return WirelessScreen(purpose,side,factory).run();
}
}
