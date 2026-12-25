#pragma once
#include "pwx/host/save_transaction.hpp"
#include "pwx/transport/handoff_file_store.hpp"

namespace pwx::host {
// Domain-separated digest of the immutable native owner fields. Contains
// neither the source path nor raw trainer fields and is sent only in TLS.
std::optional<WalkSaveTag> makeHgssSaveTag(const HgssWalkBinding& binding);

// Source-side choices only. The seed is the host's local seconds since
// midnight, matching the native HGSS encounter selection. Art views are
// borrowed for staging only; missing frames use neutral built-in art.
struct NativeDepartureOptions {
    BoxSlot selected{};
    unsigned course=0;
    std::uint32_t encounterSeed=0;
    bool noSleep=false,uncappedXp=false,walkingFriendship=false;
    SpriteView routeArt{};
    SelectedSessionArt creatureArt{};
};
struct NativeDeparture {
    HgssTransaction transaction;
    std::string sessionDocument,departureHash,hostContextHash; // latter private
    HgssWalkBinding binding; // host-private, never sent
    HgssRemoteDepartureContext context;
};
// Explicit preparation after selection/review. Checks the current source
// against exact immutable reviewed bytes, reserves verified backup and
// journal; never modifies the original. SessionDocument is the only
// portable outgoing payload. Host must pass hostContextHash to startHost
// alongside the document; it is persisted privately, never transmitted.
std::optional<NativeDeparture> prepareNativeDeparture(
    const std::string& sourcePath,const std::string& journalRoot,const std::string& backupDirectory,
    const std::vector<std::uint8_t>& reviewed,const NativeDepartureOptions& options,std::string& error);

enum class NativeRecoveryState { None, Pending, Complete };
// A prepared recovery blocks subsequent departure/return of this walk even
// across restarts. Complete identifies a verified save publication.
NativeRecoveryState nativeRecoveryState(const std::string& journalRoot,const std::string& walkId);
bool mayRecoverNativeWalk(const transport::HandoffRecord&,const std::string& journalRoot,
    const std::string& returnHistory,std::string& error);
// New recovery requires an explicitly selected, immutable preview. Resume
// with no preview follows the exact existing intent and original local path.
HgssPublication recoverNativeWalk(const transport::HandoffRecord&,const std::string& journalRoot,
    const std::string& returnHistory,const std::string& backups,const std::string& selectedPath,
    const std::vector<std::uint8_t>* reviewed,std::string& error,const HgssWriteObserver& observer={});

// Retire an explicitly marked unexposed HostOffered draft after checking its
// private source binding and exact untouched original. Never writes a save.
bool retireNativeDraft(const transport::HandoffRecord&,const std::string& journalRoot,std::string& error);

// Commit adapter for StrollHandoff::commit. Reload the actual private host
// intent, require the exact authenticated ID and native image hash, recover
// the source location from its own local journal (never from the network),
// and validate the precise native operation and session binding inside the
// publisher before permitting the irreversible write or receipt replay.
HgssPublication commitNativeDeparture(transport::HandoffFileStore& hostStore,
    const std::string& journalRoot,const std::string& walkId,const std::string& departureHash,
    std::string& error,const HgssWriteObserver& observer={});
}
