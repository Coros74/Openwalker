#include "pwx/transport/departure_exchange.hpp"

namespace pwx::transport {
namespace {
constexpr std::uint64_t kExchangeTimeoutMs=120000;
}
DepartureExchange::DepartureExchange(SecureLink& link,PairSide side,StrollHandoff& machine)
    :link_(link),side_(side),machine_(machine),channel_(link,side){
    machine_.resetConnection();
}
DepartureState DepartureExchange::fail() noexcept{
    offer_.reset();link_.cancel();return state_=DepartureState::Error;
}
std::unique_ptr<WalkSession> DepartureExchange::offeredSession(std::string& error) const{
    if(state_!=DepartureState::ReviewOffer||!offer_){error="No pending walk offer.";return nullptr;}
    return parseWalkSession(offer_->document,error);
}
bool DepartureExchange::acceptOffer(std::uint64_t now){
    if(state_!=DepartureState::ReviewOffer||!offer_||!link_.pairedFor(side_,ReceivePurpose::Walk))return false;
    const auto prepared=machine_.prepareWalker(*offer_);
    if(!prepared||!channel_.queue(*prepared,now)){fail();return false;}
    offer_.reset();step_=Step::WaitDecision;since_=now;
    state_=DepartureState::Exchanging;return true;
}
bool DepartureExchange::sendDecision(std::uint64_t now){
    const auto decision=machine_.decision();
    if(!decision||!channel_.queue(*decision,now)){fail();return false;}
    step_=Step::WaitAck;since_=now;state_=DepartureState::Exchanging;return true;
}
bool DepartureExchange::commitDeparture(const HandoffCommit& commit,std::uint64_t now){
    if(!commit||!machine_.record()||side_!=PairSide::Sender||
       !link_.pairedFor(side_,ReceivePurpose::Walk)||state_!=DepartureState::ReviewCommit)return false;
    const auto phase=machine_.record()->phase;
    if(phase!=HandoffPhase::HostPrepared&&phase!=HandoffPhase::HostCommitIntent)return false;
    if((phase==HandoffPhase::HostPrepared&&!machine_.authorizeCommit())||!machine_.commit(commit)){
        fail();return false;
    }
    return sendDecision(now);
}
bool DepartureExchange::abortDeparture(std::uint64_t now){
    if(side_!=PairSide::Sender||state_!=DepartureState::ReviewCommit||!machine_.record()||
       machine_.record()->phase!=HandoffPhase::HostPrepared||
       !link_.pairedFor(side_,ReceivePurpose::Walk))return false;
    if(!machine_.cancelHost()){fail();return false;}
    return sendDecision(now);
}
DepartureState DepartureExchange::tick(std::uint64_t now){
    if(state_==DepartureState::Error||state_==DepartureState::Complete||state_==DepartureState::Aborted)return state_;
    if(!link_.pairedFor(side_,ReceivePurpose::Walk)||machine_.storageFailed())return fail();
    if(!since_)since_=now;
    if(now<*since_||now-*since_>=kExchangeTimeoutMs)return fail();
    if(step_==Step::Begin){
        if(side_==PairSide::Sender){
            const auto offer=machine_.offer();
            if(!offer||!channel_.queue(*offer,now))return fail();
            step_=Step::WaitPrepared;
        }else step_=Step::WaitOffer;
    }
    auto message=channel_.tick(now);
    if(channel_.failed())return fail();
    if(step_==Step::DrainAck&&!channel_.pending())
        return state_=abortAck_?DepartureState::Aborted:DepartureState::Complete;
    if(!message)return state_;
    since_=now;
    if(step_==Step::WaitOffer&&message->kind==HandoffKind::Offer&&state_!=DepartureState::ReviewOffer){
        offer_=std::move(*message);state_=DepartureState::ReviewOffer;
        // Durable prior consent applies only to the exact previously
        // prepared document, as verified by prepareWalker().
        machine_.releaseCancelledForNewOffer(offer_->walkId);
        if(machine_.record()&&!acceptOffer(now))return fail();
    } else if(step_==Step::WaitPrepared&&message->kind==HandoffKind::Prepared&&state_!=DepartureState::ReviewCommit){
        if(!machine_.acceptPrepared(*message))return fail();
        const auto phase=machine_.record()->phase;
        if(phase==HandoffPhase::HostPrepared||phase==HandoffPhase::HostCommitIntent)
            state_=DepartureState::ReviewCommit;
        else if(!sendDecision(now))return state_;
    } else if(step_==Step::WaitDecision){
        const auto ack=machine_.applyDecision(*message);
        if(!ack||!channel_.queue(*ack,now))return fail();
        step_=Step::DrainAck;abortAck_=ack->kind==HandoffKind::Aborted;
    } else if(step_==Step::WaitAck){
        if(!machine_.acceptAcknowledgment(*message))return fail();
        return state_=message->kind==HandoffKind::Aborted?DepartureState::Aborted:DepartureState::Complete;
    } else return fail();
    return state_;
}
}
