#pragma once
#include "pwx/host/save_preview.hpp"
#include <functional>
#include <variant>

namespace pwx::host {
// All three operations are replayed by the native HGSS stager when reading a
// journal. The caller supplies authenticated, host-derived inputs, not images
// from a peer. A transaction ID is a unique 32-64 digit lowercase hex token.
// Optional host-only remote context. This does not leave the source
// device; exact session bytes live in the private handoff journal.
struct HgssRemoteDepartureContext {
    std::uint32_t encounterSeed=0;
    bool noSleep=false,uncappedXp=false,walkingFriendship=false;
    std::string sessionSha256;
};
struct HgssDepartureRecipe { BoxSlot slot; unsigned course; std::optional<HgssRemoteDepartureContext> remote{}; };
struct HgssRecoveryRecipe { HgssWalkBinding binding; };
struct HgssReturnRecipe { HgssWalkBinding binding; HgssRewards rewards; };
struct HgssEmptyReturnRecipe { HgssWalkBinding priorBinding; HgssEmptyRewards rewards; };
struct HgssCombinedReturnRecipe { HgssReturnRecipe occupied; HgssCarriedRewards carry; };
struct HgssPortableReturnRecipe {
    HgssReturnRecipe occupied;
    WalkSaveTag tag;
    std::vector<std::uint8_t> supplement;
};
// Append only: existing on-disk recipe tags must not change.
using HgssRecipe=std::variant<HgssDepartureRecipe,HgssRecoveryRecipe,HgssReturnRecipe,HgssEmptyReturnRecipe,HgssCombinedReturnRecipe,HgssPortableReturnRecipe>;
struct HgssTransaction {
    std::string id, sourcePath, journalRoot;
};
enum class HgssPublication { Committed, AlreadyCommitted, Pending, Rejected };
enum class HgssWriteBoundary { Intent, BodyChunk, BodiesFlushed, Footer, ImageFlushed };
// Optional fault-injection observer. Returning false simulates interruption,
// NOT cancellation: once intent is durable the transaction must be resumed.
using HgssWriteObserver=std::function<bool(HgssWriteBoundary)>;
// Optional host binding guard sees the verified exact journal snapshots and
// operation before any source write or committed-receipt retry. Mandatory
// for remote departures and registered empty returns. Do not accept a predicate from the peer.
using HgssPublishGuard=std::function<bool(const HgssRecipe&,const std::vector<std::uint8_t>& before,
    const std::vector<std::uint8_t>& after)>;
// Reopen the host-selected source identity from its own immutable journal,
// never a source path supplied by a network peer.
std::optional<HgssTransaction> readHgssTransactionIdentity(const std::string& journalRoot,
    const std::string& id,std::string& error);
bool hasHgssCommitReceipt(const HgssTransaction& transaction);
struct HgssPreparedDeparture {
    HgssDepartureRecipe recipe;
    HgssWalkBinding binding;
    HgssCompanion companion;
};
// Read-only private journal inspection (including independent backup and
// native replay). Useful for return/recovery after the host restarts.
std::optional<HgssPreparedDeparture> inspectHgssDepartureJournal(const HgssTransaction& transaction,
    std::string& error);

// Local-only draft lifecycle for a native wireless host. Fresh is explicit,
// never inferred from an older HostOffered record. A durable exposure marker
// precedes queuing an offer, and any attempted retirement prevents publication.
enum class HgssDraftState { Unknown, Fresh, Exposed, RetirePending, Retired };
HgssDraftState hgssDraftState(const HgssTransaction& transaction);
bool markHgssDraftFresh(const HgssTransaction& transaction);
bool markHgssDraftExposed(const HgssTransaction& transaction);
// Caller requires the matching private HostOffered handoff and exclusively
// owns it. Verifies the exact original source and backup, never writes a save.
bool retireHgssDraft(const HgssTransaction& transaction,std::string& error);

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
    std::string& error,const HgssWriteObserver& observer={},const HgssPublishGuard& guard={});
}
