#pragma once
#include "../common/local_profile.hpp"
#include "pwx/host/save_transaction.hpp"
namespace pwx::platform {
struct NativeRemoteOrigin {
    WalkSaveTag tag;
    std::vector<std::uint8_t> decision,carried;
};
enum class LocalReplacement { Clean, Carry, Discard, Blocked };
class NativeLocal {
public:
    explicit NativeLocal(std::string folder):root_(std::move(folder)){}
    bool read(std::string& error);
    bool busy() const noexcept {return departure_.has_value();}
    bool active() const;
    bool returning() const;
    bool registered() const noexcept{return sequence_>0;}
    bool fallbackRegistration() const noexcept{return registered()&&fallbackSelected_;}
    bool cleanRegistered() const;
    bool replaceableRegistration() const;
    LocalReplacement reviewReplacement(const std::vector<std::uint8_t>& bytes,host::BoxSlot selected,
        unsigned course,std::string& error) const;
    std::string pendingRewardSummary() const;
    bool suspendRegistration(std::string& error);
    bool suspendRegistrationForReview(std::string& error){return suspend(true,error);}
    bool retireFallback(std::string& error,bool authorizedReplacement=false);
    std::optional<host::HgssWalkBinding> registrationBinding(std::string& error) const;
    std::unique_ptr<WalkSession> session(std::string& error) const;
    std::string profilePath() const;
    std::string remoteOriginPath() const {return departure_?journal()+"/"+departure_->id+"/remote-origin":"";}
    bool depart(const std::string&,const std::vector<std::uint8_t>&,host::BoxSlot,unsigned,
        std::uint32_t seed,std::uint64_t nonce,const LocalProfile&,
        const std::function<void(const Encounter&,const SessionEncounters&,unsigned,SelectedSessionArt&,SpriteView&)>&,
        std::string&,const LocalWalkRules& rules={},bool discard=false,const NativeRemoteOrigin* source=nullptr);
    bool resume(std::string&,const host::HgssWriteObserver& observer={});
    bool finish(const std::string&,const std::vector<std::uint8_t>&,const WalkerCheckpoint&,
        const host::HgssRewards&,std::string&,const host::HgssWriteObserver& observer={});
    std::optional<host::HgssReturn> previewReturn(const std::vector<std::uint8_t>&,
        const WalkerCheckpoint&,const host::HgssRewards&,std::string&) const;
private:
    std::string root_;
    std::optional<host::HgssTransaction> departure_;
    std::uint32_t sequence_=0;
    bool fallbackSelected_=false;
    bool loadFrom(const std::string& path,std::string& error);
    bool advance(std::string& error);
    bool suspend(bool allowPending,std::string& error);
    std::optional<std::vector<std::uint8_t>> remoteCarry(const std::string& path,std::string& error) const;
    std::optional<host::HgssCarriedRewards> carried(const host::HgssRewards& date,std::string& error) const;
    std::string replacementPath() const {return journal()+"/"+departure_->id+"/supersedes";}
    std::string profilePath(std::uint32_t sequence) const;
    std::string returnId(std::uint32_t sequence) const;
    std::string journal() const {return root_+"/local-transactions";}
    std::string control() const {return root_+"/local-walk.active";}
    std::string fallback() const {return root_+"/local-walk.fallback";}
    std::string returnId() const {return returnId(sequence_);}
    std::string returnDir() const {return journal()+"/"+returnId();}
};
}
