#pragma once
#include "../common/local_profile.hpp"
#include "pwx/host/save_transaction.hpp"
namespace pwx::platform {
class NativeLocal {
public:
    explicit NativeLocal(std::string folder):root_(std::move(folder)){}
    bool read(std::string& error);
    bool busy() const noexcept {return departure_.has_value();}
    bool active() const;
    bool returning() const;
    std::unique_ptr<WalkSession> session(std::string& error) const;
    std::string profilePath() const;
    bool depart(const std::string&,const std::vector<std::uint8_t>&,host::BoxSlot,unsigned,
        std::uint32_t seed,std::uint64_t nonce,const LocalProfile&,
        const std::function<void(const Encounter&,const SessionEncounters&,unsigned,SelectedSessionArt&,SpriteView&)>&,
        std::string&,const LocalWalkRules& rules={});
    bool resume(std::string&);
    bool finish(const std::string&,const std::vector<std::uint8_t>&,const WalkerCheckpoint&,
        const host::HgssRewards&,std::string&);
    std::optional<host::HgssReturn> previewReturn(const std::vector<std::uint8_t>&,
        const WalkerCheckpoint&,const host::HgssRewards&,std::string&) const;
private:
    std::string root_;
    std::optional<host::HgssTransaction> departure_;
    std::string journal() const {return root_+"/local-transactions";}
    std::string control() const {return root_+"/local-walk.active";}
    std::string returnId() const {return departure_->id+"01";}
    std::string returnDir() const {return journal()+"/"+returnId();}
};
}
