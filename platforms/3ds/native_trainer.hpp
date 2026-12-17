#pragma once
#include "native_wireless.hpp"
#include "wireless_board.hpp"
#include "pwx/transport/walker_peer_exchange.hpp"
#include "pwx/transport/stroll_handoff.hpp"

namespace pwx::platform {
inline bool runNativeTrainerEncounter(WalkerGame& game,const std::string& root,const std::string& profileScope,
    std::string name,const transport::WalkerPeerExchange::Save& save,
    const transport::WalkerPeerExchange::Refresh& refresh,const PeerExtensions& records,std::string& error){
    using namespace transport;
    class Task final:public NativeWirelessTask {
        WalkerPeerExchange& owner_;std::unique_ptr<PeerExchange> exchange_;
    public:
        Task(WalkerPeerExchange& owner,std::unique_ptr<PeerExchange> exchange):owner_(owner),exchange_(std::move(exchange)){}
        void tick(std::uint64_t now,std::uint32_t keys)override{
            if(keys&KEY_A)exchange_->approve(now);
            exchange_->tick(now);
        }
        std::vector<std::pair<std::string,std::uint32_t>> actions()const override{
            if(exchange_->state()==PeerExchangeState::Review)return {{owner_.replayOnly()?"Confirm existing encounter":"Meet this trainer",KEY_A}};
            return {};
        }
        std::string display()const override{
            switch(exchange_->state()){
                case PeerExchangeState::Review:
                    return "Trainer: "+std::string(exchange_->pair()->remote.record.trainer.trainer.view())+
                        (owner_.replayOnly()?"\nAlready met today. You can verify the previous encounter.":"\nBoth players must accept.");
                case PeerExchangeState::WaitingPeer:return "Waiting for the other trainer to accept...";
                case PeerExchangeState::Complete:return owner_.replayOnly()?"Previous encounter verified. No extra reward.":"Encounter complete! Return to the walker.";
                case PeerExchangeState::Error:return owner_.error().empty()?exchange_->error():owner_.error();
                default:return "Exchanging trainer information...";
            }
        }
    };
    error.clear();
    const auto role=wireless_board::choose("Trainer encounter",
        "Open Connect on both walkers. One trainer waits and the other finds them. Your trainer name is visible while waiting.",
        {"Find trainer","Wait for trainer","Back"});
    if(role<0||role==2)return role!=-2;
    auto scope=handoffSha256(reinterpret_cast<const std::uint8_t*>(profileScope.data()),profileScope.size());
    if(!scope){error="Unable to identify this walker profile.";return true;}
    WalkerPeerExchange encounter(game,root+"/peer-exchanges",*scope,save,refresh,records);
    if(!encounter.initialize()){error=encounter.error();return true;}
    const auto side=role==0?PairSide::Sender:PairSide::Receiver;
    return runNativeWireless(ReceivePurpose::TrainerExchange,side,[&](SecureLink& link)->std::unique_ptr<NativeWirelessTask>{
        auto exchange=encounter.connect(link,side);
        if(!exchange)return {};
        return std::make_unique<Task>(encounter,std::move(exchange));
    },std::move(name));
}
}
