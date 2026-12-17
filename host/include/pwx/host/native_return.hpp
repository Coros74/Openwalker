#pragma once
#include "pwx/host/save_transaction.hpp"
#include "pwx/transport/stroll_return.hpp"

namespace pwx::host {
struct NativeReturnDate {unsigned year=0,month=0,day=0;};
struct NativeReturnReview {
    std::string sourcePath;
    std::vector<std::uint8_t> reviewedBytes;
    HgssReturn summary;
    NativeReturnDate date;
};
// Always use the freshly reviewed host-selected save, not a path from the
// walker. Does not write any bytes.
std::optional<NativeReturnReview> reviewNativeReturn(const transport::HandoffRecord&,
    const transport::ReturnMessage&,const std::string& journalRoot,const std::string& sourcePath,
    const std::vector<std::uint8_t>& reviewedBytes,NativeReturnDate,std::string& error);
// After explicit confirmation (or to retry an already authorized journal),
// make verified backup, publish and return receipt only after durable commit.
// A null review will never authorize a new save transaction. Do not run
// until the game is closed; serialize with other save/recovery operations.
std::optional<transport::ReturnMessage> commitNativeReturn(const transport::HandoffRecord&,
    const transport::ReturnMessage&,const std::string& journalRoot,const std::string& backupRoot,
    const NativeReturnReview*,std::string& error,const HgssWriteObserver& observer={});
// The previous receipt is retrieved from the host's private verified
// registration history, never from the walker. Its transaction must have
// committed before a successor return can be staged. This does not itself
// manage which registration is live or retain the new receipt; the platform
// keeps the exact chain and serializes competing sessions.
std::optional<NativeReturnReview> reviewNativeEmptyReturn(const transport::HandoffRecord&,
    const transport::ReturnMessage& previous,const transport::ReturnMessage& offer,
    const std::string& journalRoot,const std::string& sourcePath,
    const std::vector<std::uint8_t>& reviewedBytes,NativeReturnDate,std::string& error);
std::optional<transport::ReturnMessage> commitNativeEmptyReturn(const transport::HandoffRecord&,
    const transport::ReturnMessage& previous,const transport::ReturnMessage& offer,
    const std::string& journalRoot,const std::string& backupRoot,const NativeReturnReview*,
    std::string& error,const HgssWriteObserver& observer={});

}
