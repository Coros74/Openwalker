#pragma once
#include "pwx/walker.hpp"
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pwx {
constexpr std::size_t kMaxSessionBytes=128*1024;
constexpr std::size_t kMaxSessionItems=64;
constexpr int kSmallWidth=32, kSmallHeight=24;

// Host-created opaque binding. It conveys no game-specific save data and
// no secret key; authenticated transport belongs to the adapter.
struct WalkTransferBinding {
    std::string walkId, departureHash;
};

// Owned, immutable, validated content for one walk. A view borrows this
// object's storage; keep it alive for the entire WalkerGame lifetime.
struct WalkSaveTag { std::string identity; std::uint32_t departureCounter=0; };

struct LocalWalkRules {bool noSleep=false,uncappedXp=false,walkingFriendship=false;};

class WalkSession {
public:
    WalkSession(const WalkSession&)=delete;
    WalkSession& operator=(const WalkSession&)=delete;
    SessionView view() const noexcept;
    std::string_view catalog() const noexcept { return catalog_; }
    std::string_view speciesNamespace() const noexcept { return speciesNamespace_; }
    std::string_view routeId() const noexcept { return routeId_; }
    std::uint64_t fingerprint() const noexcept { return fingerprint_; }
    std::string_view document() const noexcept { return document_; }
    const std::optional<WalkTransferBinding>& transfer() const noexcept { return transfer_; }
    const std::optional<WalkSaveTag>& saveTag() const noexcept { return saveTag_; }
    const PeerExtensions& trainerRecords() const noexcept {return trainerRecords_;}
    LocalWalkRules localRules() const noexcept { return localRules_; }
private:
    WalkSession()=default;
    friend std::unique_ptr<WalkSession> parseWalkSession(std::string_view,std::string&,bool);
    using Large=std::array<Shade,kPokemonWidth*kPokemonHeight>;
    using Small=std::array<Shade,kSmallWidth*kSmallHeight>;
    struct Art {
        std::array<Large,2> large{};
        std::array<Small,2> small{};
        bool hasLarge=false,hasSmall=false;
    };
    std::string document_,catalog_,speciesNamespace_,routeId_,routeName_,trainer_,companionName_;
    std::uint64_t fingerprint_=0;
    std::optional<WalkTransferBinding> transfer_;
    std::optional<WalkSaveTag> saveTag_;
    bool hasCompanion_=false,hasRouteArt_=false,noSleep_=false;
    LocalWalkRules localRules_{};
    PeerExtensions trainerRecords_;
    Encounter companion_{};
    std::uint8_t friendship_=70;
    Art companionArt_;
    std::array<Shade,kRouteWidth*kRouteHeight> routeArt_{};
    std::array<std::string,3> encounterNames_;
    SessionEncounters encounters_{};
    std::array<Art,3> encounterArt_;
    std::array<std::string,kMaxSessionItems> itemNames_;
    std::array<ItemRule,kMaxSessionItems> items_{};
    std::size_t itemCount_=0;
};

// The walker accepts directly selected encounter entries, not a generation
// or a route table ID that it must look up. JSON is an interchange boundary,
// not the game's internal state representation.
std::unique_ptr<WalkSession> parseWalkSession(std::string_view json,std::string& error,bool trustedLocal=false);
// Serialize a settled checkpoint tied to an activated session. The caller
// must retain the profile until an authenticated host commit receipt is
// verified. Result bytes are NOT authentication or a save-write command.
struct WalkReturnData {
    std::string walkId,departureHash;
    std::uint32_t steps=0,watts=0;
    std::vector<unsigned> items,friendGifts,captures;
};
std::optional<WalkReturnData> parseWalkReturnResult(std::string_view document);
std::optional<std::string> makeWalkReturnResult(const WalkSession& session,
    const WalkerCheckpoint& checkpoint,std::uint64_t checkpointSessionFingerprint,std::string& error);
// Borrowed optional art for a host-selected session. Missing pairs use
// existing neutral placeholders; a supplied pair must be exactly two valid
// 64x48 or 32x24 LCD frames.
struct SessionCreatureArt { std::array<SpriteView,2> large{},small{}; };
struct SelectedSessionArt { SessionCreatureArt companion; std::array<SessionCreatureArt,3> encounters{}; };
// Serialize selected host inputs without depending on a particular game's save.
std::string makeSelectedSessionJson(std::string_view catalog,std::string_view routeId,
    std::string_view trainer,const Encounter& companion,std::uint8_t friendship,
    RouteData route,const SessionEncounters& encounters,SpriteView routeArt={},
    const SelectedSessionArt* art=nullptr);

// Build the next empty stroll from a completed, settled session. This is a
// pure content/checkpoint transition, NOT authorization to retire a walk or
// write a save. The host adapter must verify the return receipt and create a
// fresh durable return identity before it exposes this state as playable.
struct EmptyWalkStart {
    std::unique_ptr<WalkSession> session;
    WalkerCheckpoint checkpoint;
};
std::optional<EmptyWalkStart> startEmptyWalk(const WalkSession& completed,
    const WalkerCheckpoint& settled,std::uint64_t completedFingerprint,std::string& error);

// Bound extraction for a settled registered empty interval. The session is
// intentionally not a native outgoing walk. Its durable registration (which
// includes trainer identity and committed predecessor receipt) is platform
// state; this pure result never authorizes a live save operation.
struct EmptyWalkReturnData {
    std::uint32_t steps=0,watts=0;
    std::vector<unsigned> items,friendGifts,captures;
    bool joined=false;
};
std::optional<EmptyWalkReturnData> emptyWalkReturnData(const WalkSession& session,
    const WalkerCheckpoint& checkpoint,std::uint64_t fingerprint,std::string& error);

// Append the optional opaque HGSS registration tag and carryover capability.
bool appendWalkSaveTag(std::string& document,const WalkSaveTag& tag);

// Append the bounded optional peer records to a freshly built session.
bool appendSessionTrainerRecords(std::string& document,const PeerExtensions& records);

// Convenience for host-side demos only: serialize already selected entries.
std::string makeDemoSessionJson(std::string_view catalog,std::string_view routeId,
    RouteData route,const SessionEncounters& encounters,SpriteView routeArt={});
}
