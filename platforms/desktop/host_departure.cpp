#include "host_departure.hpp"

namespace pwx::desktop {
namespace {
using namespace transport;
bool validId(std::string_view s){
    return s.size()==32&&s.find_first_not_of("0123456789abcdef")==std::string_view::npos&&
        s.find_first_not_of('0')!=std::string_view::npos;
}
}
HostDeparture::HostDeparture(const DesktopHostPaths& paths,const std::string& id)
    :paths_(paths),store_(paths.transfers+"/"+id,PairSide::Sender),machine_(PairSide::Sender,store_.persistence()){}
std::unique_ptr<HostDeparture> HostDeparture::start(const DesktopHostPaths& paths,
    const host::NativeDeparture& departure,std::string& error){
    error.clear();
    const auto& id=departure.transaction.id;
    auto session=parseWalkSession(departure.sessionDocument,error);
    if(!validId(id)||departure.transaction.journalRoot!=paths.journal||!session||!session->transfer()||
        session->transfer()->walkId!=id||session->transfer()->departureHash!=departure.departureHash){
        error="Invalid save selection or prepared departure binding.";return {};
    }
    auto out=std::unique_ptr<HostDeparture>(new HostDeparture(paths,id));
    if(out->store_.load()!=HandoffStoreStatus::Empty||
        !out->machine_.startHost(departure.sessionDocument,departure.hostContextHash)){
        error="Could not retain the prepared departure; the game save was not modified.";return {};
    }
    return out;
}
std::unique_ptr<HostDeparture> HostDeparture::reopen(const DesktopHostPaths& paths,const std::string& id,std::string& error){
    error.clear();
    if(!validId(id)){error="Invalid departure ID.";return {};}
    if(host::nativeRecoveryState(paths.journal,id)!=host::NativeRecoveryState::None){
        error="This walk was retired for Pokémon recovery.";return {};
    }
    auto out=std::unique_ptr<HostDeparture>(new HostDeparture(paths,id));
    auto status=out->store_.load();
    if(status==HandoffStoreStatus::NeedsRecovery)status=out->store_.recoverTail();
    if(status!=HandoffStoreStatus::Ready||!out->store_.current()||
        out->store_.current()->offer.walkId!=id||!out->machine_.restore(*out->store_.current())){
        error="No verified departure journal for this walk. Files were left in place.";return {};
    }
    return out;
}
bool HostDeparture::attach(SecureLink& link){
    if(channel_||!machine_.record()||!link.pairedFor(PairSide::Sender,ReceivePurpose::Walk))return false;
    channel_=std::make_unique<DepartureExchange>(link,PairSide::Sender,machine_);
    return true;
}
std::optional<DepartureState> HostDeparture::tick(std::uint64_t now){
    if(!channel_)return {};
    return channel_->tick(now);
}
bool HostDeparture::approveSaveWrite(std::uint64_t now,std::string& error){
    error.clear();
    if(!channel_||channel_->state()!=DepartureState::ReviewCommit){
        error="The walker has not confirmed this departure.";return false;
    }
    const auto ok=channel_->commitDeparture([&](const auto& id,const auto& hash){
        auto result=host::commitNativeDeparture(store_,paths_.journal,id,hash,error);
        return result==host::HgssPublication::Committed||result==host::HgssPublication::AlreadyCommitted;
    },now);
    if(!ok&&error.empty())error="Departure paused. Keep both journals to reconnect safely.";
    return ok;
}
bool HostDeparture::cancelDeparture(std::uint64_t now){
    return channel_&&channel_->abortDeparture(now);
}
}
