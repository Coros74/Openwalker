#pragma once
#include "pwx/peer.hpp"
#include "pwx/session.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pwx::host {
struct BoxSlot { unsigned box, slot; }; // One-based in the source save.
struct BoxedPokemon {
    BoxSlot position;
    unsigned species, level, form, gender;
    bool shiny, egg;
    std::string name;
    unsigned heldItem=0;
};
struct InvalidSlot { BoxSlot position; std::string error; };
struct RoutePreview { unsigned id, backgroundId; std::string name, description; };
struct SavePreview {
    std::string trainerName, game;
    unsigned tid=0, sid=0, gender=0, language=0, sector=0;
    std::uint32_t counter=0, steps=0, watts=0;
    unsigned nativeState=0, nativeCourse=0, originalBox=0;
    bool nativeCompanionPresent=false;
    std::vector<unsigned> unlockedRoutes;
    std::vector<RoutePreview> routes;
    std::vector<BoxedPokemon> pokemon;
    std::vector<InvalidSlot> invalidSlots;
};

// Read only; a preview never grants permission to modify the source.
constexpr std::size_t kHgssSaveSize=512*1024;
std::optional<SavePreview> previewHgss(const std::uint8_t* bytes,std::size_t size,
                                       std::string& error);
// Read-only departure snapshot; no native save modification. An absent or
// unsupported party leaves the optional trainer record empty.
PeerExtensions snapshotHgssTrainerRecords(const std::uint8_t* bytes,std::size_t size);
// JSON transport for frontend boundaries, not a send/return protocol.
std::string previewHgssJson(const std::uint8_t* bytes,std::size_t size);
// Native local transaction primitives. These only stage new byte images;
// the platform owns backups, conditional publication, journaling and receipts.
// No device path or live save is ever opened by this host library.
struct HgssWalkBinding {
    std::array<std::uint8_t,23> trainerIdentity{};
    std::array<std::uint8_t,136> originalPk4{};
    BoxSlot original{};
    unsigned course=0, priorState=0, priorBox=0, priorCourse=0;
    std::uint32_t departureCounter=0;
};
struct HgssCompanion {
    BoxedPokemon display;
    unsigned heldItem=0, friendship=0, type1=255, type2=255;
    std::array<unsigned,4> moves{};
};
struct HgssDeparture {
    std::vector<std::uint8_t> image;
    HgssWalkBinding binding;
    HgssCompanion companion;
};
struct HgssRestored {
    std::vector<std::uint8_t> image;
    BoxSlot companion;
};

// Stage a native outgoing-slot move on an immutable source snapshot.
std::optional<HgssDeparture> stageHgssDeparture(const std::uint8_t* bytes,std::size_t size,
    BoxSlot selected,unsigned course,std::string& error);
// Recovery only: restore exact original record with no rewards. Reject
// mismatched trainer, native outgoing record, duplicate identity, or full PC.
std::optional<HgssRestored> stageHgssRecovery(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,std::string& error);

inline constexpr std::size_t kHgssTrainerHouseLimit=10;
using HgssTrainerCard=std::array<std::uint8_t,0x180>;
std::vector<HgssTrainerCard> pendingHgssTrainerCards(const PeerState&);
std::vector<std::uint8_t> encodeHgssTrainerCards(const std::vector<HgssTrainerCard>&);
// Unrecognized/malformed optional data does not prevent ordinary rewards.
std::vector<HgssTrainerCard> decodeHgssTrainerCards(const std::vector<std::uint8_t>&);
struct HgssRewards {
    std::uint32_t steps=0,watts=0;
    std::vector<unsigned> items,friendGifts,captures;
    bool uncappedXp=false;
    // Host-derived number of successful independent 50% friendship rolls.
    // Absent means authentic one-off bonus. Never accept this from a peer.
    std::optional<unsigned> friendshipRolls;
    // Persisted host departure RNG seed and host-derived nature starts/date.
    std::uint32_t encounterSeed=0;
    std::array<unsigned,3> natureStarts{};
    unsigned year=0,month=0,day=0;
    // Authenticated, recognized v1 peer records, oldest encounter first.
    std::vector<HgssTrainerCard> trainerCards;
};
struct HgssReturn {
    std::vector<std::uint8_t> image;
    BoxSlot companion;
    std::vector<BoxSlot> captures;
    unsigned wattsAdded{}, oldLevel{}, newLevel{};
    std::vector<unsigned> capturedSpecies;
    unsigned xpAdded{};
};
// Caller must authenticate the result and verify its session before staging.
// All changes (companion, catches, items, progression) succeed together.
std::optional<HgssReturn> stageHgssReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,std::string& error);

// Stages rewards earned after a previously completed, registered stroll,
// without a native outgoing companion. priorBinding and encounterSeed must
// come from the authenticated, committed host registration, never the peer.
// The joining group-C Pokémon is additional to the three Radar slots.
// This function only constructs an image; a unique journal and verified
// receipt are mandatory before a frontend may publish it.
struct HgssEmptyRewards {
    HgssRewards rewards;
    bool joined=false;
    unsigned joiningNatureStart=0;
    // Fresh host-derived native RTC seed for this interval's capture IVs.
    std::uint32_t captureSeed=0;
};
std::optional<HgssReturn> stageHgssEmptyReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& priorBinding,const HgssEmptyRewards& rewards,std::string& error);

// A settled, unoccupied previous interval. The caller authenticates its
// separate registration and ensures its receipt has not been applied.
struct HgssCarriedRewards {
    HgssWalkBinding priorBinding;
    HgssEmptyRewards interval;
};
// Stage an ordinary return and its same-save carryover as one native write.
std::optional<HgssReturn> stageHgssCombinedReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,const HgssCarriedRewards& carry,
    std::string& error);

// Portable parcel from a settled registered empty walker. No raw save or
// PK4 is needed. A destination authenticates the return and verifies the
// registration tag against its immutable new departure binding.
struct HgssCarryParcel {
    WalkSaveTag previous;
    unsigned course=0;
    HgssRewards rewards;
};
struct HgssCarrySupplement {std::vector<HgssTrainerCard> occupiedCards;HgssCarryParcel parcel;};
bool isHgssCarrySupplement(const std::vector<std::uint8_t>& bytes);
std::optional<std::vector<std::uint8_t>> encodeHgssCarrySupplement(const HgssCarrySupplement& data);
std::optional<HgssCarrySupplement> decodeHgssCarrySupplement(const std::vector<std::uint8_t>& bytes);
std::optional<HgssReturn> stageHgssPortableReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,const HgssCarryParcel& carry,
    const WalkSaveTag& verifiedNewTag,std::string& error);

enum class HgssReplacement { Clean, Carry, Discard, Blocked };
struct HgssReplacementReview {
    HgssReplacement decision=HgssReplacement::Blocked;
    std::string message;
    std::optional<HgssCarryParcel> carry;
};
HgssReplacementReview reviewHgssReplacement(const WalkSession& old,const WalkerCheckpoint& checkpoint,
    std::uint64_t fingerprint,const std::optional<WalkSaveTag>& next,const WalkSaveTag* priorTag=nullptr);
inline HgssReplacementReview reviewHgssReplacement(const WalkSession& old,const WalkerCheckpoint& checkpoint,
    std::uint64_t fingerprint,const WalkSession& next,const WalkSaveTag* priorTag=nullptr){
    return reviewHgssReplacement(old,checkpoint,fingerprint,next.saveTag(),priorTag);
}

}
