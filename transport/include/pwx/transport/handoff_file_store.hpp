#pragma once
#include "pwx/transport/stroll_handoff.hpp"

namespace pwx::transport {
// Private, role-specific, append-only durable state. Use app-private storage
// on Android and an application-owned directory on 3DS SD (no filesystem ACL
// on FAT). No network or game-save access. The platform must serialize
// writers/recovery, and must not delete this journal to clear a session.
enum class HandoffStoreStatus { Empty, Ready, NeedsRecovery, Error };
class HandoffFileStore {
public:
    HandoffFileStore(std::string directory,PairSide side);
    HandoffFileStore(const HandoffFileStore&)=delete;
    HandoffFileStore& operator=(const HandoffFileStore&)=delete;
    // Reads and reflushes verified sealed files without changing their bytes.
    // Never expose a previous phase if the latest tail is uncertain.
    HandoffStoreStatus load();
    // Only after exclusive startup/restart. Seal an intact unmarked candidate
    // or explicitly mark a torn never-committed tail as skipped; never repair
    // by reverting a generation with a committed marker.
    HandoffStoreStatus recoverTail();
    const std::optional<HandoffRecord>& current() const noexcept{return current_;}
    HandoffStoreStatus status() const noexcept{return status_;}
    const std::string& error() const noexcept{return error_;}
    bool save(const HandoffRecord& record);
    HandoffPersist persistence(){return [this](const HandoffRecord& record){return save(record);};}
    // A completed cancellation can be replayed after a new cancelled walk
    // is started, but an old ID can never become a new active session.
    std::optional<HandoffRecord> cancelledTombstone(std::string_view walkId);
private:
    std::string directory_,error_,chain_;
    PairSide side_;
    HandoffStoreStatus status_=HandoffStoreStatus::Error;
    std::size_t next_=0;
    std::optional<HandoffRecord> current_;
    bool loaded_=false;
};
}
