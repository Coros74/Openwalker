#pragma once

#include "pwx/controller.hpp"
#include "pwx/framebuffer.hpp"
#include "pwx/walk_state.hpp"
#include "pwx/dowsing.hpp"
#include "pwx/radar.hpp"
#include "pwx/battle.hpp"
#include "pwx/checkpoint.hpp"
#include <array>
#include <cstdint>

namespace pwx {

constexpr int kPokemonWidth = 64;
constexpr int kPokemonHeight = 48;
constexpr int kRouteWidth = 32;
constexpr int kRouteHeight = 24;

struct WalkerSprites {
    std::array<SpriteView, 2> pokemon;
    SpriteView route;
    std::array<SpriteView,2> small{};
    std::array<std::array<SpriteView,2>,3> wildSmall{};
    std::array<SpriteView,2> joiningLarge{};
    bool valid() const noexcept;
};

struct SessionView {
    WalkerSprites sprites;
    RouteData route;
    SessionEncounters encounters;
    std::string_view trainerName="DEMO";
    Encounter companion{};
    bool walkingPokemon=true;
    std::uint8_t friendship=70;
    std::string_view speciesNamespace="demo";
    bool noSleep=false;
    bool transferLocked=false;
};

enum class Screen { Home, Menu, TrainerCard, Inventory, Settings, Dowsing, Radar, Battle, Social, Pending, PeerEncounter, FriendInventory, ConnectMenu, ReturnMenu, ReturnPending, ReceivePending };
enum class ReturnDestination { LocalSave, AnotherDevice };
enum class TrainerPage { Card, StepCap, Reward };
enum class SocialEvent { None, Item, Watts50, Watts20, Watts10, Bored, Join };
constexpr std::uint32_t kSocialOfferMs=1500; // 48 nominal 32 Hz input updates
enum class MenuMessage { None, NotEnoughWatts, NoRoute, NoPokemon, EmptyInventory };
enum class BatteryStatus { Unknown, Normal, Low };

// Presentation state, not a save parser or a communication implementation.
class WalkerGame {
public:
    explicit WalkerGame(WalkerSprites sprites, WalkState initial = {}, RouteData route = {},
                        RandomSource* random = nullptr, SessionEncounters encounters = {},
                        bool walkingPokemon = true) noexcept
        : sprites_(sprites), walk_(initial), route_(route), injectedRandom_(random), encounters_(encounters), walkingPokemon_(walkingPokemon), initialWalking_(walkingPokemon) {}

    explicit WalkerGame(const SessionView& session, WalkState initial={},RandomSource* random=nullptr) noexcept
        : WalkerGame(session.sprites,initial,session.route,random,session.encounters,session.walkingPokemon) {
        trainerName_=session.trainerName; companion_=session.companion; friendship_=session.friendship; speciesNamespace_=session.speciesNamespace;
        noSleep_=session.noSleep; transferLocked_=session.transferLocked;
    }
    void press(Button button) noexcept;
    void tick(std::uint32_t elapsedMs, bool confirmHeld=false) noexcept;
    void addSteps(std::uint32_t count) noexcept;
    void observeTime(ActivityTime time) noexcept;
    bool walkingPokemon() const noexcept { return walkingPokemon_; }
    // A presentation-only request for the platform adapter. Selecting a
    // return never completes it, writes a save or removes the companion.
    std::optional<ReturnDestination> returnDestination() const noexcept {
        if(!awake_ || screen_!=Screen::ReturnPending || !transferLocked_ ||
           (!registeredEmpty_&&(!walkingPokemon_||companionState_.generated)))return std::nullopt;
        return connectSelection_==0?ReturnDestination::LocalSave:ReturnDestination::AnotherDevice;
    }
    // Adapter-only capability: an empty route document does not authorize
    // returns. Set only for a verified, durable registration interval.
    void setRegisteredEmpty(bool value) noexcept {registeredEmpty_=value;if(value)transferLocked_=true;}
    bool registeredEmpty() const noexcept {return registeredEmpty_;}
    void localReturnAvailable(bool value) noexcept {localReturnAvailable_=value;}
    void remoteReturnAvailable(bool value) noexcept {remoteReturnAvailable_=value;}
    const WalkDiary& diary() const noexcept { return diary_; }
    TrainerPage trainerPage() const noexcept { return trainerPage_; }
    bool stepCapRewardUnlocked() const noexcept { return stepCapRewardUnlocked_; }
    const CompanionState& companionState() const noexcept { return companionState_; }
    SocialEvent socialOffer() const noexcept { return offer_; }
    SocialEvent socialEvent() const noexcept { return socialEvent_; }
    int socialPage() const noexcept { return socialPage_; }
    ItemId socialItem() const noexcept { return socialItem_; }
    int homePokemonX() const noexcept { return homeX_; }
    bool homePokemonSmall() const noexcept { return homeSmall_; }
    // The adapter supplies its stable random local identity and optional
    // host extension records. No networking, discovery or save parsing here.
    bool setPeerIdentity(const PeerId& id) noexcept;
    std::optional<PeerPacket> outgoingPeer(const PeerExtensions& extensions={}) noexcept;
    // Restore the exact locally frozen offer for the same walk/day on a
    // reconnect. Caller verifies the private journal and activity day.
    bool useFrozenPeerOffer(const PeerPacket&) noexcept;
    bool peerRequested() const noexcept {return awake_&&screen_==Screen::Pending;}
    PeerStatus canAcceptPeer(const PeerPacket& packet) const noexcept;
    // Call only after a successful bidirectional adapter exchange.
    PeerStatus completePeer(const PeerPacket& packet) noexcept;
    const PeerState& peers() const noexcept { return peers_; }
    const PeerGift& lastPeerGift() const noexcept { return peerGift_; }
    void draw(Framebuffer& out) const noexcept;
    // Device-local demo artwork only. The supplied borrowed views and name
    // must outlive this game. Genuine activated walks retain their artwork.
    bool setDemoCompanionArt(const WalkerSprites& art,std::string_view name) noexcept;
    // Replace only the unbound demo's route background.
    bool setDemoRouteArt(SpriteView art) noexcept;
    // Replace only the three preselected encounters' borrowed visual frames
    // and the possible joining companion's large frames. No reroll, change
    // to species identity, retained capture, or checkpoint data.
    bool setDemoEncounterArt(const WalkerSprites& art) noexcept;

    void setReceiveAvailable(bool enabled) noexcept { receiveAvailable_=enabled; }
    bool receiveRequested() const noexcept {
        return awake_&&receiveAvailable_&&(!transferLocked_||registeredEmpty_)&&screen_==Screen::ReceivePending;
    }
    Screen screen() const noexcept { return screen_; }
    std::string_view trainerName() const noexcept { return trainerName_; }
    const Encounter& companion() const noexcept { return companionState_.generated?encounters_[2]:companion_; }
    std::uint8_t friendship() const noexcept { return companionState_.generated?70:friendship_; }
    bool awake() const noexcept { return awake_; }
    bool noSleep() const noexcept { return noSleep_; }
    bool canSetDemoNoSleep() const noexcept { return !transferLocked_; }
    // Presentation-only demo preference. Activated walks are immutable.
    bool setDemoNoSleep(bool enabled) noexcept;
    // A successful platform-local appearance/audio change is explicit
    // interaction, not a gameplay button or an OS screen-awake request.
    // Preserve the current game view and reset only the virtual LCD timer.
    void wakeAfterLocalConfiguration() noexcept;
    // A no-sleep display still has a logical inactivity deadline. Resume
    // after real background time without advancing a minigame's clocks.
    void resumeNoSleep(std::uint32_t awayMs) noexcept;
    const WalkerSettings& settings() const noexcept { return settings_; }
    SettingsPage settingsPage() const noexcept { return settingsPage_; }
    int settingsSelection() const noexcept { return settingsSelected_; }
    void setAudioOutput(AudioOutput* output) noexcept { audio_=output; }
    int selection() const noexcept { return selected_; }
    int historyPage() const noexcept { return historyPage_; }
    int pokemonFrame() const noexcept { return static_cast<int>(phaseMs_ / 500); }
    const WalkState& walkState() const noexcept { return walk_; }
    const DowsingGame& dowsing() const noexcept { return dowsing_; }
    const ItemInventory& inventory() const noexcept { return inventory_; }
    const RadarGame& radar() const noexcept { return radar_; }
    bool battleIntroActive() const noexcept { return screen_==Screen::Battle && battleIntroMs_<kBattleIntroMs; }
    const BattleGame& battle() const noexcept { return battle_; }
    const CaptureInventory& captures() const noexcept { return captures_; }
    MenuMessage menuMessage() const noexcept { return menuMessage_; }
    // Ordinal within the occupied regular slots; no empty placeholder pages.
    int inventoryPage() const noexcept { return inventoryPage_; }
    int inventorySlot() const noexcept;
    int friendPage() const noexcept { return friendPage_; }
    void setBatteryStatus(BatteryStatus status) noexcept {
        if(batteryStatus_!=status) { batteryStatus_=status;batteryMs_=0; }
    }
    BatteryStatus batteryStatus() const noexcept {return batteryStatus_;}
    void seedRandom(std::uint32_t seed) noexcept { ownedRandom_.seed(seed); }
    std::optional<WalkerCheckpoint> checkpoint() const noexcept;
    // Restore into the same course and preselected encounter session. Invalid
    // data is rejected without mutating the current game.
    bool restore(const WalkerCheckpoint& saved) noexcept;

private:
    WalkerSprites sprites_;
    WalkState walk_;
    RouteData route_;
    RandomSource* injectedRandom_ = nullptr;
    WalkerRandom ownedRandom_;
    RandomSource& random() noexcept { return injectedRandom_ ? *injectedRandom_ : ownedRandom_; }
    DowsingGame dowsing_;
    ItemInventory inventory_;
    SessionEncounters encounters_;
    bool walkingPokemon_;
    const bool initialWalking_;
    CompanionState companionState_;
    WalkDiary diary_;
    PeerState peers_;
    PeerPacket activePeer_;
    std::optional<PeerTrainer> peerOffer_;
    PeerGift peerGift_;
    std::uint32_t peerMs_=0;
    int friendPage_=0;
    std::string_view speciesNamespace_="demo";
    TrainerPage trainerPage_=TrainerPage::Card;
    bool stepCapRewardUnlocked_=false;
    DiaryEntry diaryEntry(DiaryAction action,std::optional<std::int64_t> at,ItemId item=0,int encounter=-1) const noexcept;
    void recordDiary(DiaryAction action,ItemId item=0,int encounter=-1) noexcept;
    void initializeDiary(std::optional<std::int64_t> at) noexcept;
    void recordHourBoundaries(std::int64_t newHour) noexcept;
    bool socialPending_=false;
    SocialEvent offer_=SocialEvent::None, socialEvent_=SocialEvent::None;
    std::uint32_t offerMs_=0;
    int socialPage_=0, socialVariant_=0;
    ItemId socialItem_=0;
    std::uint32_t motionMs_=0, homeFrameMs_=0;
    int homeX_=32;
    bool homeSmall_=false, homeRight_=false, wasHome_=true;
    void checkSocialOffer() noexcept;
    void acceptSocialOffer() noexcept;
    void resetHomeMotion() noexcept;
    void advanceHomeMotion(std::uint32_t elapsedMs) noexcept;
    SpriteView largeArt(int frame) const noexcept;
    SpriteView smallArt(int frame) const noexcept;
    std::string_view trainerName_="DEMO";
    Encounter companion_{};
    std::uint8_t friendship_=70;
    RadarGame radar_;
    BattleGame battle_;
    std::uint32_t battleIntroMs_=kBattleIntroMs;
    CaptureInventory captures_;
    MenuMessage menuMessage_ = MenuMessage::None;
    Screen screen_ = Screen::Home;
    int selected_ = 0;
    int connectSelection_=0;
    int historyPage_ = 0;
    int inventoryPage_ = 0;
    int inventoryCount() const noexcept {
        return (walkingPokemon_?1:0)+static_cast<int>(inventory_.count()+captures_.count());
    }
    BatteryStatus batteryStatus_=BatteryStatus::Unknown;
    std::uint32_t batteryMs_=0;
    std::uint32_t phaseMs_ = 0;
    WalkerSettings settings_;
    SettingsPage settingsPage_=SettingsPage::Select;
    int settingsSelected_=0;
    AudioOutput* audio_=nullptr;
    bool awake_=true, wakeNeedsRelease_=false;
    bool noSleep_=false, transferLocked_=false, localReturnAvailable_=false, remoteReturnAvailable_=false, receiveAvailable_=false, registeredEmpty_=false;
    std::uint32_t displayMs_=kWakeDisplayMs, holdMs_=0;
    void sound(SoundCue cue) noexcept { if(audio_) audio_->play(cue,settings_.volume); }
    void sound(Button button) noexcept { sound(button==Button::Confirm?SoundCue::Confirm:SoundCue::Move); }
};

// Original placeholder artwork, not copyrighted assets extracted from the game.
WalkerSprites demoSprites() noexcept;
// Generic original backgrounds; host catalogs select a variant.
SpriteView placeholderBackground(unsigned variant) noexcept;

} // namespace pwx
