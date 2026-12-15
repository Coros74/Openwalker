#pragma once
#include "pwx/host/save_preview.hpp"
#include <functional>
#include <variant>

namespace pwx::host {
// All three operations are replayed by the native HGSS stager when reading a
// journal. The caller supplies authenticated, host-derived inputs, not images
// from a peer. A transaction ID is a unique 32-64 digit lowercase hex token.
struct HgssDepartureRecipe { BoxSlot slot; unsigned course; };
struct HgssRecoveryRecipe { HgssWalkBinding binding; };
struct HgssReturnRecipe { HgssWalkBinding binding; HgssRewards rewards; };
using HgssRecipe=std::variant<HgssDepartureRecipe,HgssRecoveryRecipe,HgssReturnRecipe>;
struct HgssTransaction {
    std::string id, sourcePath, journalRoot;
};
enum class HgssPublication { Committed, AlreadyCommitted, Pending, Rejected };
enum class HgssWriteBoundary { Intent, BodyChunk, BodiesFlushed, Footer, ImageFlushed };
// Optional fault-injection observer. Returning false simulates interruption,
// NOT cancellation: once intent is durable the transaction must be resumed.
using HgssWriteObserver=std::function<bool(HgssWriteBoundary)>;

// Preparation is not permission to commit. Requires exact source preview,
// valid native recipe, verified independent backup, and a unique journal.
// No source mutation. Failed preparations cannot be used to publish.
bool prepareHgssTransaction(const HgssTransaction& transaction,
    const std::string& backupDirectory,const std::vector<std::uint8_t>& expected,
    const HgssRecipe& recipe,std::string& error);

// Explicitly invoke only after host confirmation and the walker has durably
// prepared (departure), or host reviewed authenticated return/recovery.
// A durable intent precedes any save write. Retry same ID/path after a crash;
// a verified committed receipt never reapplies writes, even if game progressed.
// Caller must serialize host operations and ensure the game is closed.
HgssPublication publishHgssTransaction(const HgssTransaction& transaction,
    std::string& error,const HgssWriteObserver& observer={});
}
