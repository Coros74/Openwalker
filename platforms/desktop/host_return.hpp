#pragma once
#include "host_selection.hpp"

namespace pwx::desktop {
enum class HostReturnState { Waiting, Review, Resume, Sending, Complete, Failed };

// Receives only stroll results over an approved Return link. A new
// authorization requires a successfully reviewed, user-selected local save;
// a reconnect without a save can only finish a previously authorized write.
class HostReturn {
public:
    HostReturn(const DesktopHostPaths&,transport::SecureLink&,std::optional<HgssSelection> target,
        host::NativeReturnDate date);
    void tick(std::uint64_t now);
    bool approveSaveWrite(std::uint64_t now);
    HostReturnState state() const noexcept {return state_;}
    const std::string& error() const noexcept {return error_;}
    const host::NativeReturnReview* review() const noexcept {return review_?&*review_:nullptr;}
    const transport::ReturnMessage* offer() const noexcept {return offer_?&*offer_:nullptr;}
private:
    bool receive(transport::ReturnMessage,std::uint64_t);
    bool queueReceipt(const transport::ReturnMessage&,std::uint64_t);
    std::string historyDirectory() const;
    DesktopHostPaths paths_;
    transport::ReturnChannel channel_;
    std::optional<HgssSelection> target_;
    host::NativeReturnDate date_;
    HostReturnState state_=HostReturnState::Waiting;
    std::optional<transport::HandoffRecord> record_;
    std::optional<transport::ReturnMessage> offer_,previous_;
    std::optional<host::NativeReturnReview> review_;
    std::string error_;
};
}
