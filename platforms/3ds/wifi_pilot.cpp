#include "wifi_pilot.hpp"
#include "wifi_network.hpp"
#include "pwx/transport/connection_pilot.hpp"

#include <3ds.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace pwx::platform {
namespace {
using namespace pwx::transport;

std::uint64_t monotonicMs() {
    const auto ticks=svcGetSystemTick();
    return (ticks/SYSCLOCK_ARM11)*1000+((ticks%SYSCLOCK_ARM11)*1000)/SYSCLOCK_ARM11;
}

class PilotScreen {
public:
    ~PilotScreen() { stop(); }
    void stop() {
        // Socket destruction must precede SOC exit, including suspend.
        pilot_.reset();
        wifi_.close();
        shown_.clear();
    }
    bool run() {
        aptHookCookie hook{};
        aptHook(&hook,[](APT_HookType event,void* p) {
            auto& screen=*static_cast<PilotScreen*>(p);
            if(event==APTHOOK_ONSLEEP || event==APTHOOK_ONEXIT ||
               (event==APTHOOK_ONSUSPEND && !screen.keyboard_)) {
                screen.stop();
                screen.suspended_=true;
            }
        },this);
        bool appOpen=true;
        for(;;) {
            if(!aptMainLoop()){appOpen=false;break;}
            if(suspended_)break;
            hidScanInput();
            const auto keys=hidKeysDown();
            if(keys&KEY_START){appOpen=false;break;}
            if(keys&KEY_B)break;
            auto now=monotonicMs();
            const auto before=state();
            // Interpret A using the state displayed before this frame. A
            // pressed while TLS is working cannot accidentally approve.
            if(before==PilotState::Idle || before==PilotState::Success ||
               before==PilotState::Error) {
                if(keys&KEY_A) receive(now);
                else if(keys&KEY_Y) browse(now);
            } else if(before==PilotState::Browsing) {
                if((keys&KEY_DUP) && selected_>0)--selected_;
                if((keys&KEY_DDOWN) && selected_+1<shown_.size())++selected_;
                if(keys&KEY_X) {
                    enterAddress();
                    if(suspended_)break;
                    now=monotonicMs();
                } else if((keys&KEY_A) && selected_<shown_.size()) {
                    if(const auto endpoint=endpointFor(shown_[selected_]))
                        pilot_->connect(*endpoint,now);
                }
            } else if(before==PilotState::Confirm && (keys&KEY_A)) {
                pilot_->approve(now);
            }
            if(pilot_)pilot_->tick(now);
            if(state()==PilotState::Browsing && pilot_) {
                // Keep the highlighted candidate, not just its previous row.
                std::optional<Candidate> selected;
                if(selected_<shown_.size())selected=shown_[selected_];
                shown_=pilot_->candidates(now);
                if(selected) {
                    auto it=std::find_if(shown_.begin(),shown_.end(),[&](const Candidate& c){
                        return c.ipv4==selected->ipv4 && c.beacon.id==selected->beacon.id;
                    });
                    if(it!=shown_.end())selected_=static_cast<std::size_t>(it-shown_.begin());
                }
                selected_=shown_.empty()?0:std::min(selected_,shown_.size()-1);
            }
            render();
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        aptUnhook(&hook);
        stop();
        return appOpen;
    }
private:
    ThreeDSWifi wifi_;
    std::unique_ptr<ConnectionPilot> pilot_;
    std::vector<Candidate> shown_;
    std::size_t selected_=0;
    std::string localError_,lastDisplay_;
    bool keyboard_=false,suspended_=false;

    PilotState state()const noexcept {
        if(pilot_)return pilot_->state();
        return localError_.empty()?PilotState::Idle:PilotState::Error;
    }
    std::optional<ThreeDSWifiAddress> setup() {
        stop();
        localError_.clear();
        selected_=0;
        if(!wifi_.open()) {
            localError_="Could not open the 3DS network service.";
            return std::nullopt;
        }
        auto address=wifi_.address();
        if(!address) {
            localError_="Join Wi-Fi in 3DS System Settings first.";
            wifi_.close();
            return std::nullopt;
        }
        pilot_=std::make_unique<ConnectionPilot>();
        return address;
    }
    void receive(std::uint64_t now) {
        if(const auto a=setup())
            pilot_->startReceive(a->ipv4,a->netmask,a->broadcast,"OpenWalker 3DS",now,true);
    }
    void browse(std::uint64_t now) {
        if(const auto a=setup())
            pilot_->startBrowse(a->ipv4,a->netmask,now);
    }
    void enterAddress() {
        // An applet suspends the app. Close SOC entirely before opening it.
        stop();
        SwkbdState keyboard{};
        std::array<char,64> text{};
        swkbdInit(&keyboard,SWKBD_TYPE_WESTERN,2,21);
        swkbdSetHintText(&keyboard,"IPv4 address or IPv4:port");
        keyboard_=true;
        const auto button=swkbdInputText(&keyboard,text.data(),text.size());
        keyboard_=false;
        if(suspended_)return;
        lastDisplay_.clear();
        const auto now=monotonicMs();
        browse(now);
        if(pilot_ && button==SWKBD_BUTTON_CONFIRM)pilot_->connect(text.data(),now);
    }
    void render() {
        const auto current=state();
        std::string frame="OpenWalker / Wi-Fi connection test\n\n"
                          "Synthetic test only. No saves opened.\n\n";
        if(current==PilotState::Idle) {
            frame+="Use the same Wi-Fi on both devices.\n"
                   "On one choose Receive, on the other Send.\n";
        } else if(pilot_) {
            frame+=pilot_->message();
            frame+='\n';
        } else {
            frame+=localError_+'\n';
        }
        if(current==PilotState::Idle || current==PilotState::Error ||
           current==PilotState::Success)
            frame+="\nA: Receive test    Y: Send test\n";
        if(current==PilotState::ReceiveWaiting && pilot_) {
            if(const auto endpoint=pilot_->receiverEndpoint())
                frame+="\nThis 3DS: "+formatEndpoint(*endpoint)+"\n";
            frame+="\nEnter that address on the sender\n"
                   "if automatic discovery doesn't work.\n";
        }
        if(current==PilotState::Browsing) {
            frame+="\nUp/Down: Select  A: Connect\nX: Enter IP address\n\n";
            const auto start=selected_>=5?selected_-4:0;
            for(auto n=start;n<std::min(shown_.size(),start+5);++n) {
                frame+=(n==selected_?"> ":"  ")+shown_[n].beacon.deviceName+"\n";
                if(const auto endpoint=endpointFor(shown_[n]))
                    frame+="  "+formatEndpoint(*endpoint)+"\n";
            }
        }
        if((current==PilotState::Confirm || current==PilotState::WaitingPeer) && pilot_) {
            if(const auto code=pilot_->pairingCode()) {
                const auto full=formatPairingCode(*code);
                const auto mid=full.find(' ',full.size()/2-1);
                frame+="\nCompare ALL eight groups on both screens.\n\n";
                if(mid!=std::string::npos)frame+=full.substr(0,mid)+"\n"+full.substr(mid+1)+"\n";
                else frame+=full+"\n";
                if(current==PilotState::Confirm)frame+="\nA: All groups match\n";
            }
        }
        frame+="\nB: Back to walker     START: Exit\n";
        if(frame!=lastDisplay_) {
            consoleClear();
            std::printf("%s",frame.c_str());
            lastDisplay_=std::move(frame);
        }
    }
};
}
bool runWifiPilot(){
    PilotScreen screen;
    return screen.run();
}
}
