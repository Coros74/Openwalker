#include "native_wireless.hpp"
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
        start();
        bool appOpen=true;
        while(aptMainLoop()){
            if(suspended_)break;
            hidScanInput();const auto keys=hidKeysDown();
            if(keys&KEY_START){appOpen=false;break;}
            if((keys&KEY_B)&&(!task_||task_->mayLeave()))break;
            auto now=nowMs();
            if(task_){
                pilot_->tick(now);
                task_->tick(now,keys);
            }else if(pilot_){
                const auto before=pilot_->state();
                if(before==PilotState::Browsing){
                    if((keys&KEY_DUP)&&selected_)--selected_;
                    if((keys&KEY_DDOWN)&&selected_+1<shown_.size())++selected_;
                    if(keys&KEY_X){enterAddress();if(suspended_)break;now=nowMs();}
                    else if((keys&KEY_A)&&selected_<shown_.size()){
                        if(const auto e=endpointFor(shown_[selected_]))pilot_->connect(*e,now);
                    }
                }else if(before==PilotState::Confirm&&(keys&KEY_A))pilot_->approve(now);
                else if(before==PilotState::Error&&(keys&KEY_A))start();
                if(pilot_){
                    const auto state=pilot_->tick(now);
                    if(state==PilotState::Paired){
                        if(auto* link=pilot_->pairedLink())task_=factory_(*link);
                        if(!task_){stop();error_="Cannot start transfer. No new save changes made.";}
                    }else if(state==PilotState::Browsing)updateCandidates(now);
                }
            }else if(keys&KEY_A)start();
            render();gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        }
        if(!aptMainLoop())appOpen=false;
        aptUnhook(&hook);stop();return appOpen;
    }
private:
    ReceivePurpose purpose_;PairSide side_;const NativeWirelessFactory& factory_;
    ThreeDSWifi wifi_;std::unique_ptr<ConnectionPilot> pilot_;
    std::unique_ptr<NativeWirelessTask> task_;
    std::vector<Candidate> shown_;std::size_t selected_=0;
    std::string error_,last_;bool suspended_=false,keyboard_=false;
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
        stop();SwkbdState keyboard{};std::array<char,64> text{};
        swkbdInit(&keyboard,SWKBD_TYPE_WESTERN,2,21);
        swkbdSetHintText(&keyboard,"IPv4 address or IPv4:port");
        keyboard_=true;const auto button=swkbdInputText(&keyboard,text.data(),text.size());keyboard_=false;
        if(suspended_)return;
        start();
        if(pilot_&&button==SWKBD_BUTTON_CONFIRM)pilot_->connect(text.data(),nowMs());
    }
    void updateCandidates(std::uint64_t now){
        std::optional<Candidate> old;if(selected_<shown_.size())old=shown_[selected_];
        shown_=pilot_->candidates(now);
        if(old){const auto it=std::find_if(shown_.begin(),shown_.end(),[&](const Candidate& c){return c.ipv4==old->ipv4&&c.beacon.id==old->beacon.id;});if(it!=shown_.end())selected_=it-shown_.begin();}
        selected_=shown_.empty()?0:std::min(selected_,shown_.size()-1);
    }
    void render(){
        std::string frame="OpenWalker / ";
        frame+=purpose_==ReceivePurpose::Walk?"Send Pokemon\n\n":"Receive walk results\n\n";
        if(task_)frame+=task_->display();
        else if(!pilot_)frame+=error_+"\n\nA: Retry\n";
        else{
            const auto state=pilot_->state();frame+=pilot_->message()+"\n";
            if(state==PilotState::Error)frame+="\nA: Retry\n";
            if(state==PilotState::ReceiveWaiting){
                if(const auto endpoint=pilot_->receiverEndpoint())frame+="\nThis 3DS: "+formatEndpoint(*endpoint)+"\n";
                frame+="Use direct IP if discovery fails.\n";
            }else if(state==PilotState::Browsing){
                frame+="\nUp/Down: Select  A: Connect\nX: Enter IP address\n\n";
                const auto start=selected_>=5?selected_-4:0;
                for(auto n=start;n<std::min(shown_.size(),start+5);++n){
                    frame+=(n==selected_?"> ":"  ")+shown_[n].beacon.deviceName+"\n";
                    if(const auto e=endpointFor(shown_[n]))frame+="  "+formatEndpoint(*e)+"\n";
                }
            }else if(state==PilotState::Confirm||state==PilotState::WaitingPeer){
                if(const auto code=pilot_->pairingCode()){
                    const auto full=formatPairingCode(*code);const auto mid=full.find(' ',full.size()/2-1);
                    frame+="\nCompare ALL eight groups on both screens.\n\n";
                    frame+=mid==std::string::npos?full+"\n":full.substr(0,mid)+"\n"+full.substr(mid+1)+"\n";
                    if(state==PilotState::Confirm)frame+="\nA: All groups match\n";
                }
            }
        }
        frame+="\nB: Disconnect/back  START: Exit\n";
        if(frame!=last_){consoleClear();std::printf("%s",frame.c_str());last_=std::move(frame);}
    }
};
}
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,const NativeWirelessFactory& factory){
    return WirelessScreen(purpose,side,factory).run();
}
}
