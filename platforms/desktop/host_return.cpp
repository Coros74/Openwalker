#include "host_return.hpp"
#include "pwx/transport/handoff_file_store.hpp"

namespace pwx::desktop {
using namespace transport;
HostReturn::HostReturn(const DesktopHostPaths& paths,SecureLink& link,std::optional<HgssSelection> target,
    host::NativeReturnDate date):paths_(paths),channel_(link,PairSide::Receiver),target_(std::move(target)),date_(date){}
std::string HostReturn::historyDirectory() const {
    return paths_.transfers+"/"+offer_->walkId+"-returns";
}
bool HostReturn::queueReceipt(const ReturnMessage& receipt,std::uint64_t now){
    if(!channel_.queue(receipt,now)){error_="Receipt saved. Reconnect to send it again.";return false;}
    state_=HostReturnState::Sending;
    return true;
}
bool HostReturn::receive(ReturnMessage msg,std::uint64_t now){
    if(msg.walkId.size()!=32||msg.walkId.find_first_not_of("0123456789abcdef")!=std::string::npos||
       msg.walkId.find_first_not_of('0')==std::string::npos){
        error_="Invalid return identity.";return false;
    }
    if(host::nativeRecoveryState(paths_.journal,msg.walkId)!=host::NativeRecoveryState::None){
        error_="This walk was retired for Pokémon recovery.";return false;
    }
    HandoffFileStore store(paths_.transfers+"/"+msg.walkId,PairSide::Sender);
    auto status=store.load();
    if(status==HandoffStoreStatus::NeedsRecovery)status=store.recoverTail();
    if(status!=HandoffStoreStatus::Ready||!store.current()){
        error_="No matching departure from this computer.";return false;
    }
    record_=*store.current();offer_=std::move(msg);
    ReturnFileHistory history(historyDirectory(),PairSide::Sender);
    auto intervals=history.inspect(*record_,error_);
    if(!intervals||offer_->emptySequence>intervals->size()){
        if(error_.empty())error_="Missing prior registration receipt.";
        return false;
    }
    if(offer_->emptySequence)previous_=(*intervals)[offer_->emptySequence-1].receipt;
    if(offer_->emptySequence?!(previous_&&verifyEmptyReturnOffer(*record_,*previous_,*offer_)):
                             !verifyReturnOffer(*record_,*offer_)){
        error_="These results don't match your verified departure.";return false;
    }
    const bool retry=offer_->emptySequence<intervals->size();
    if(retry){
        const auto& exact=(*intervals)[offer_->emptySequence];
        if(encodeReturn(exact.offer)!=encodeReturn(*offer_)){
            error_="These results differ from the previously approved return.";return false;
        }
        if(exact.receipt)return queueReceipt(*exact.receipt,now);
    }
    if(target_)review_=target_->reviewReturn(paths_,*record_,*offer_,previous_?&*previous_:nullptr,date_,error_);
    if(review_){state_=HostReturnState::Review;return true;}
    // A frozen authenticated offer alone is not write permission. With no
    // review, the shared publisher resumes only a verified journal. If the
    // previous attempt failed before staging, the matching save can still
    // be freshly reviewed above and the user can reapprove the exact offer.
    if(retry){state_=HostReturnState::Resume;return true;}
    if(error_.empty())error_="Choose the matching game save before receiving new results.";
    return false;
}
void HostReturn::tick(std::uint64_t now){
    if(state_==HostReturnState::Complete||state_==HostReturnState::Failed)return;
    auto msg=channel_.tick(now);
    if(channel_.failed()||(msg&&(state_!=HostReturnState::Waiting||!receive(std::move(*msg),now)))){
        if(error_.empty())error_="Return paused. Reconnect with the walker profile intact.";
        state_=HostReturnState::Failed;return;
    }
    if(state_==HostReturnState::Sending&&!channel_.pending())state_=HostReturnState::Complete;
}
bool HostReturn::approveSaveWrite(std::uint64_t now){
    if((state_!=HostReturnState::Review&&state_!=HostReturnState::Resume)||!offer_||!record_)return false;
    ReturnFileHistory history(historyDirectory(),PairSide::Sender);
    if(!history.remember(*record_,*offer_,error_)){state_=HostReturnState::Failed;return false;}
    auto review=review_?&*review_:nullptr;
    auto receipt=previous_?
        host::commitNativeEmptyReturn(*record_,*previous_,*offer_,paths_.journal,paths_.backups,review,error_):
        host::commitNativeReturn(*record_,*offer_,paths_.journal,paths_.backups,review,error_);
    if(!receipt||!history.remember(*record_,*receipt,error_)||!queueReceipt(*receipt,now)){
        state_=HostReturnState::Failed;return false;
    }
    return true;
}
}
