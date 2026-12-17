#include "pwx/walker.hpp"
#include "pwx/dowsing_view.hpp"
#include "pwx/radar_view.hpp"
#include "pwx/ui_theme.hpp"
#include <cstdio>
#include <array>
#include <algorithm>

namespace pwx {
namespace {

constexpr std::array<std::string_view, 6> kMenu{
    "POKE RADAR", "DOWSING", "CONNECT", "TRAINER CARD", "POKEMON ITEMS", "SETTINGS"
};
constexpr int kRadar = 0, kDowsing = 1, kConnect = 2, kTrainer = 3, kInventory = 4, kSettings = 5;
constexpr std::array<std::uint32_t, 6> kMenuCost{10,kDowsingCost,0,0,0,0};

void centered(Framebuffer& fb, int y, std::string_view text, int scale = 1) noexcept {
    fb.text((kScreenWidth - Framebuffer::textWidth(text, scale)) / 2, y, text, scale);
}
void number(Framebuffer& fb, int right, int y, std::uint32_t value, int scale = 2) noexcept {
    char buffer[11]{};
    std::snprintf(buffer, sizeof(buffer), "%lu", static_cast<unsigned long>(value));
    fb.text(right - Framebuffer::textWidth(buffer, scale), y, buffer, scale);
}
void outline(Framebuffer& fb, int x, int y, int w, int h) noexcept {
    fb.fill(x, y, w, 1, Shade::Ink); fb.fill(x, y+h-1, w, 1, Shade::Ink);
    fb.fill(x, y, 1, h, Shade::Ink); fb.fill(x+w-1, y, 1, h, Shade::Ink);
}
// Discrete interface icons use named, replaceable visual slots. Empty
// inventory markers remain intentionally blank as in the default renderer.
void bagIcon(Framebuffer& fb,int x,int y,bool filled) noexcept {
    if(filled) drawUiIcon(fb,UiIcon::BagFilled,x,y);
}
void creatureIcon(Framebuffer& fb,int x,int y,bool filled) noexcept {
    if(filled) drawUiIcon(fb,UiIcon::CreatureFilled,x,y);
}
void batteryIcon(Framebuffer& fb,int x) noexcept {
    drawUiIcon(fb,UiIcon::BatteryLow,x,0);
}
void homeInventory(Framebuffer& fb,const CaptureInventory& captures,const ItemInventory& items) noexcept {
    // The original status strip shares inventory artwork, and displays only
    // occupied slots: three caught Pokémon followed by three found items.
    for(std::size_t i=0;i<captures.slots().size();++i)
        creatureIcon(fb,static_cast<int>(8*i),56,captures.slots()[i].species!=0);
    for(std::size_t i=0;i<items.slots().size();++i)
        bagIcon(fb,24+static_cast<int>(8*i),56,items.at(i)!=0);
}
void homeFeeling(Framebuffer& fb,SocialEvent event) noexcept {
    UiIcon slot;
    switch(event) {
    case SocialEvent::Item:slot=UiIcon::FeelingItem;break;
    case SocialEvent::Watts50:slot=UiIcon::FeelingWatts50;break;
    case SocialEvent::Watts20:slot=UiIcon::FeelingWatts20;break;
    case SocialEvent::Watts10:slot=UiIcon::FeelingWatts10;break;
    case SocialEvent::Bored:slot=UiIcon::FeelingBored;break;
    case SocialEvent::Join:slot=UiIcon::FeelingJoin;break;
    default:
        // Retain explicitly authored pre-feeling themes, but the original
        // home has no always-on clock or note.
        if(const auto* theme=fb.uiTheme()) fb.blit(theme->view(UiIcon::HomeClock),6,5);
        return;
    }
    if(const auto* theme=fb.uiTheme();theme && !theme->view(slot).valid()) {
        const auto legacy=theme->view(event==SocialEvent::Bored?UiIcon::SocialBored:UiIcon::SocialExclaim);
        if(legacy.valid()){fb.blit(legacy,4,4);return;}
    }
    drawUiIcon(fb,slot,4,4);
}
void peerNote(Framebuffer& fb,int x,int y) noexcept {
    if(const auto* theme=fb.uiTheme();theme && !theme->view(UiIcon::PeerNoteFull).valid()) {
        // Accept older themes; sparse note art could vanish in their 3x5
        // reduction. In that case use the readable fallback instead.
        const auto legacy=theme->view(UiIcon::PeerNote);
        if(legacy.valid() && std::any_of(legacy.pixels,legacy.pixels+legacy.count,
            [](Shade p){return p!=Shade::Background && p!=Shade::Transparent;})) {
            fb.blit(legacy,x+2,y+1);return;
        }
    }
    drawUiIcon(fb,UiIcon::PeerNoteFull,x,y);
}
void menuDecimal(Framebuffer& fb,int lastX,int y,std::uint32_t value) noexcept {
    // Full-size decimal cells extend left from the least-significant digit.
    do {
        drawUiIcon(fb,static_cast<UiIcon>(static_cast<int>(UiIcon::LcdDigit0)+value%10),lastX,y);
        lastX-=8;value/=10;
    } while(value);
}
void lcdField(Framebuffer& fb,int x,int width,int y,std::uint32_t value) noexcept {
    char digits[11]{};
    const auto count=std::snprintf(digits,sizeof(digits),"%lu",static_cast<unsigned long>(value));
    if(count*8<=width) menuDecimal(fb,x+width-8,y,value);
    else number(fb,x+width-1,y+5,value,1);
}
void lcdClock(Framebuffer& fb,const std::optional<ActivityTime>& time) noexcept {
    for(int part=0;part<3;++part) {
        const int x=32+24*part;
        const auto value=time?(part==0?time->hour:part==1?time->minute:time->second):0;
        if(time) {
            drawUiIcon(fb,static_cast<UiIcon>(static_cast<int>(UiIcon::LcdDigit0)+value/10),x,48);
            drawUiIcon(fb,static_cast<UiIcon>(static_cast<int>(UiIcon::LcdDigit0)+value%10),x+8,48);
        } else {
            drawUiIcon(fb,UiIcon::LcdHyphen,x,48);drawUiIcon(fb,UiIcon::LcdHyphen,x+8,48);
        }
        if(part<2)drawUiIcon(fb,UiIcon::LcdColon,x+16,48);
    }
}
void pictogram(Framebuffer& fb,int index,int x,int y) noexcept {
    constexpr std::array<UiIcon,6> icons{UiIcon::MenuRadar,UiIcon::MenuDowsing,
        UiIcon::MenuConnect,UiIcon::MenuTrainer,UiIcon::MenuInventory,UiIcon::MenuSettings};
    if(index>=0 && index<static_cast<int>(icons.size()))drawUiIcon(fb,icons[index],x,y);
}
} // namespace

bool WalkerSprites::valid() const noexcept {
    for (const auto& sprite : pokemon) {
        if (!sprite.valid() || sprite.width != kPokemonWidth || sprite.height != kPokemonHeight)
            return false;
    }
    const auto checkPair=[](const auto& pair,int w,int h) {
        if(!pair[0].pixels && !pair[1].pixels) return true;
        for(const auto& image:pair) if(!image.valid() || image.width!=w || image.height!=h) return false;
        return true;
    };
    if(!checkPair(small,32,24) || !checkPair(joiningLarge,64,48)) return false;
    for(const auto& pair:wildSmall) if(!checkPair(pair,32,24)) return false;
    return route.valid() && route.width == kRouteWidth && route.height == kRouteHeight;
}

bool WalkerGame::setDemoCompanionArt(const WalkerSprites& art,std::string_view name) noexcept {
    if(!canSetDemoNoSleep() || trainerName_!="DEMO" || companion_.species!=1 || !art.valid())
        return false;
    sprites_.pokemon=art.pokemon;
    sprites_.small=art.small;
    companion_.name=name;
    return true;
}
bool WalkerGame::setDemoRouteArt(SpriteView art) noexcept {
    if(!canSetDemoNoSleep() || trainerName_!="DEMO" || companion_.species!=1 ||
       !art.valid() || art.width!=kRouteWidth || art.height!=kRouteHeight)
        return false;
    sprites_.route=art;
    return true;
}
bool WalkerGame::setDemoEncounterArt(const WalkerSprites& art) noexcept {
    if(!canSetDemoNoSleep() || trainerName_!="DEMO" || companion_.species!=1 || !art.valid())
        return false;
    sprites_.wildSmall=art.wildSmall;
    sprites_.joiningLarge=art.joiningLarge;
    return true;
}
std::optional<WalkerCheckpoint> WalkerGame::checkpoint() const noexcept {
    if (injectedRandom_) return std::nullopt; // externally owned RNG cannot be serialized
    WalkerCheckpoint out;
    out.walk=walk_; out.rng=ownedRandom_.state(); out.items=inventory_.slots();
    out.walkingPokemon=walkingPokemon_; out.settings=settings_; out.companion=companionState_;
    out.diary=diary_; out.peer=peers_; out.stepCapRewardUnlocked=stepCapRewardUnlocked_;
    for(std::size_t i=0;i<captures_.slots().size();++i) {
        const auto& captured=captures_.slots()[i];
        if(!captured.species) continue;
        bool found=false;
        for(std::size_t j=0;j<encounters_.size();++j) {
            if(sameEncounter(captured,encounters_[j])) {
                out.captures[i]=static_cast<std::uint8_t>(j); found=true; break;
            }
        }
        if(!found) return std::nullopt;
    }
    return out;
}
bool WalkerGame::restore(const WalkerCheckpoint& saved) noexcept {
    if(injectedRandom_ || !validWalkState(saved.walk) || !saved.settings.valid() ||
        !saved.peer.valid() || (saved.peer.metCount && !saved.walk.lastActivityDay) ||
        !saved.companion.valid(saved.walkingPokemon) || !saved.diary.valid(saved.walk.limits) ||
        (saved.stepCapRewardUnlocked && saved.walk.totalSteps<kLifetimeStepCap) ||
        (saved.companion.generated && !validEncounters(encounters_)) ||
        (saved.walkingPokemon && !initialWalking_ && !saved.companion.generated)) return false;
    for(auto item:saved.peer.gifts) if(item && !route_.containsItem(item)) return false;
    ItemInventory items;
    CaptureInventory captures;
    bool gap=false;
    for(auto item:saved.items) {
        if(!item) { gap=true; continue; }
        if(gap || !route_.containsItem(item) || !items.add(item)) return false;
    }
    gap=false;
    for(auto id:saved.captures) {
        if(id==kEmptyCapture) { gap=true; continue; }
        if(gap || id>=encounters_.size() || !captures.add(encounters_[id])) return false;
    }
    for(const auto& entry:saved.diary.entries) {
        if(entry.action==DiaryAction::Empty) continue;
        if(entry.item && !route_.containsItem(entry.item)) return false;
        if(entry.encounter!=kNoDiaryEncounter && !encounters_[entry.encounter].species) return false;
        const auto& own=entry.generated?encounters_[2]:companion_;
        if(entry.species!=own.species || entry.form!=own.form || entry.gender!=own.gender ||
           entry.shiny!=own.shiny || entry.friendship!=(entry.generated?70:friendship_)) return false;
    }
    walk_=saved.walk; ownedRandom_.seed(saved.rng); inventory_=items; captures_=captures;
    walkingPokemon_=saved.walkingPokemon; settings_=saved.settings; companionState_=saved.companion;
    diary_=saved.diary; peers_=saved.peer; activePeer_={}; peerOffer_.reset(); peerGift_={}; peerMs_=0; friendPage_=0; stepCapRewardUnlocked_=saved.stepCapRewardUnlocked; trainerPage_=TrainerPage::Card;
    socialPending_=false; offer_=socialEvent_=SocialEvent::None; offerMs_=0; socialPage_=socialVariant_=0; socialItem_=0;
    motionMs_=0; resetHomeMotion(); wasHome_=true;
    dowsing_=DowsingGame{}; radar_=RadarGame{}; battle_=BattleGame{};battleIntroMs_=kBattleIntroMs;
    screen_=Screen::Home; menuMessage_=MenuMessage::None;
    selected_=historyPage_=inventoryPage_=settingsSelected_=connectSelection_=0; phaseMs_=0; batteryMs_=0;
    settingsPage_=SettingsPage::Select; awake_=true; wakeNeedsRelease_=false;
    displayMs_=kWakeDisplayMs; holdMs_=0;
    return true;
}
DiaryEntry WalkerGame::diaryEntry(DiaryAction action,std::optional<std::int64_t> at,ItemId item,int encounter) const noexcept {
    DiaryEntry e;
    e.action=action; e.time=at; e.hourSteps=walk_.hourlySteps; e.daySteps=walk_.steps;
    const auto& own=companion();
    e.species=own.species; e.form=own.form; e.gender=own.gender; e.shiny=own.shiny;
    e.friendship=friendship(); e.generated=companionState_.generated;
    e.item=item; e.encounter=encounter<0?kNoDiaryEncounter:static_cast<std::uint8_t>(encounter);
    return e;
}
void WalkerGame::initializeDiary(std::optional<std::int64_t> at) noexcept {
    if(diary_.initialized) return;
    diary_.initialized=true;
    // A new local session gets a start marker. An older profile with prior
    // clock history is migrated without inventing a historical start time.
    if(walkingPokemon_ && !walk_.latestTime && !companionState_.generated)
        diary_.append(diaryEntry(DiaryAction::WalkStarted,at));
}
void WalkerGame::recordDiary(DiaryAction action,ItemId item,int encounter) noexcept {
    if(!walkingPokemon_) return;
    // Preserve the displayed civil time even after a clock correction.
    std::optional<std::int64_t> at;
    if(walk_.latestTime) {
        const auto& t=*walk_.latestTime;
        at=static_cast<std::int64_t>(t.day)*86400+t.hour*3600+t.minute*60+t.second;
    }
    initializeDiary(at);
    diary_.append(diaryEntry(action,at,item,encounter));
}
void WalkerGame::recordHourBoundaries(std::int64_t newHour) noexcept {
    if(!walkingPokemon_ || !walk_.lastHour || newHour<=*walk_.lastHour) return;
    const auto previous=*walk_.lastHour;
    // The hardware stops periodic recording at the first occupied cursor;
    // limit work even after a very large offline interval.
    const auto count=std::min<std::int64_t>(newHour-previous,kDiaryRingSlots);
    for(std::int64_t i=1;i<=count;++i) {
        const auto boundary=previous+i;
        auto entry=diaryEntry(DiaryAction::PeriodicSteps,boundary*3600);
        if(i>1) entry.hourSteps=0;
        // The hour ending at the configured rollover still belongs to the
        // old activity day. For subsequent unobserved days, no steps known.
        const auto ended=boundary-1-walk_.rolloverHour;
        const auto day=ended/24-(ended%24<0?1:0);
        if(walk_.lastActivityDay && day>*walk_.lastActivityDay) entry.daySteps=0;
        if(!diary_.append(entry)) break;
    }
}
void WalkerGame::observeTime(ActivityTime time) noexcept {
    if(time.hour>23 || time.minute>59 || time.second>59 || walk_.rolloverHour>23) return;
    const auto seconds=static_cast<std::int64_t>(time.day)*86400+time.hour*3600+time.minute*60+time.second;
    initializeDiary(seconds);
    recordHourBoundaries(static_cast<std::int64_t>(time.day)*24+time.hour);
    const auto oldDay=walk_.lastActivityDay;
    walk_.observeTime(time);
    if(oldDay && walk_.lastActivityDay && *walk_.lastActivityDay>*oldDay) {
        peers_.nextDay();
        // The adapter must start a new exchange after a day boundary.
        if(screen_==Screen::Pending) {peerOffer_.reset();screen_=Screen::Menu;}
    }
    auto& state=companionState_;
    if(state.lastSecond && seconds>*state.lastSecond) {
        const auto gap=static_cast<std::uint64_t>(seconds-*state.lastSecond);
        state.socialSeconds=static_cast<std::uint32_t>(std::min<std::uint64_t>(kSocialCooldownSeconds,state.socialSeconds+gap));
        if(walkingPokemon_) state.companionSeconds=static_cast<std::uint32_t>(std::min<std::uint64_t>(kMaxCompanionSeconds,state.companionSeconds+gap));
    }
    if(!state.lastSecond || seconds>*state.lastSecond) state.lastSecond=seconds;
}
bool WalkerGame::setPeerIdentity(const PeerId& id) noexcept {
    if(!validPeerId(id) || (validPeerId(peers_.identity) && peers_.identity!=id)) return false;
    peers_.identity=id; return true;
}
std::optional<PeerPacket> WalkerGame::outgoingPeer(const PeerExtensions& extensions) noexcept {
    if(!walkingPokemon_ || !walk_.latestTime || !walk_.lastActivityDay || !validPeerId(peers_.identity) ||
       screen_!=Screen::Pending || !awake_) return std::nullopt;
    PeerPacket packet;
    auto& t=packet.record.trainer;
    const auto& own=companion();
    t.id=peers_.identity; t.species=own.species; t.form=own.form; t.gender=own.gender;
    t.shiny=own.shiny; t.fixedFacing=own.fixedFacing;
    t.daySteps=walk_.steps; t.hourSteps=walk_.hourlySteps;
    if(!t.trainer.assign(trainerName_) || !t.nickname.assign(own.name) ||
       !t.speciesNamespace.assign(speciesNamespace_)) return std::nullopt;
    if(peerOffer_) t=*peerOffer_;
    packet.record.extensions=extensions;
    packet.hasArt=true;
    for(int f=0;f<2;++f) {
        const auto small=smallArt(f), large=largeArt(f);
        for(int y=0;y<24;++y) for(int x=0;x<32;++x)
            packet.small[f][y*32+x]=small.valid()?small.pixels[y*32+x]:large.pixels[y*2*64+x*2];
    }
    if(!packet.valid()) return std::nullopt;
    // Freeze the metadata actually sent. Steps earned while the device
    // adapter exchanges messages still count toward the walk, but both
    // participants resolve the gift from the two exchanged snapshots.
    peerOffer_=t;
    return packet;
}
bool WalkerGame::useFrozenPeerOffer(const PeerPacket& packet) noexcept {
    if(!packet.valid()||!peerRequested()||!walkingPokemon_||!walk_.lastActivityDay||!peerOffer_)return false;
    const auto& t=packet.record.trainer;const auto& current=*peerOffer_;
    if(t.id!=current.id||t.trainer.view()!=current.trainer.view()||t.nickname.view()!=current.nickname.view()||
       t.speciesNamespace.view()!=current.speciesNamespace.view()||t.species!=current.species||
       t.form!=current.form||t.gender!=current.gender||t.shiny!=current.shiny||
       t.fixedFacing!=current.fixedFacing||t.daySteps>walk_.steps)return false;
    peerOffer_=t;return true;
}
PeerStatus WalkerGame::canAcceptPeer(const PeerPacket& packet) const noexcept {
    if(!packet.valid()) return PeerStatus::Invalid;
    if(screen_!=Screen::Pending || !awake_) return PeerStatus::NotConnecting;
    if(!validPeerId(peers_.identity)) return PeerStatus::NoIdentity;
    if(!walkingPokemon_ || !companion().species) return PeerStatus::NoCompanion;
    if(!walk_.latestTime || !walk_.lastActivityDay) return PeerStatus::NoClock;
    if(!route_.validItems()) return PeerStatus::NoRoute;
    const auto& id=packet.record.trainer.id;
    if(id==peers_.identity) return PeerStatus::Self;
    if(std::find(peers_.met.begin(),peers_.met.begin()+peers_.metCount,id)!=peers_.met.begin()+peers_.metCount)
        return PeerStatus::AlreadyMet;
    if(peers_.metCount>=peers_.met.size()) return PeerStatus::DailyFull;
    if(!peerOffer_) return PeerStatus::NoOffer;
    return PeerStatus::Ready;
}
PeerStatus WalkerGame::completePeer(const PeerPacket& packet) noexcept {
    const auto status=canAcceptPeer(packet);
    if(status!=PeerStatus::Ready) return status;
    const auto& t=packet.record.trainer;
    const auto count=peers_.giftCount();
    peerGift_=choosePeerGift(route_,peerOffer_->daySteps,peerOffer_->hourSteps,t.daySteps,t.hourSteps,count==kFriendSlots);
    peers_.met[peers_.metCount++]=t.id;
    std::move_backward(peers_.history.begin(),peers_.history.end()-1,peers_.history.end());
    peers_.history.front()=packet.record;
    if(peerGift_.item) {
        peers_.gifts[count]=peerGift_.item;
        const auto time=*walk_.latestTime;
        auto entry=diaryEntry(static_cast<DiaryAction>(peerGift_.tier+1),
            static_cast<std::int64_t>(time.day)*86400+time.hour*3600+time.minute*60+time.second,peerGift_.item);
        entry.peer=t; diary_.append(entry);
    } else walk_.awardWatts(peerGift_.watts);
    activePeer_=packet; peerOffer_.reset(); peerMs_=0; screen_=Screen::PeerEncounter; displayMs_=kInputDisplayMs;
    if(awake_)sound(SoundCue::PeerPlay);
    return PeerStatus::Ready;
}
void WalkerGame::addSteps(std::uint32_t count) noexcept {
    walk_.addSteps(count);
    if(count) motionMs_=30000;
}
SpriteView WalkerGame::largeArt(int frame) const noexcept {
    const auto art=companionState_.generated?sprites_.joiningLarge[frame]:sprites_.pokemon[frame];
    return art.valid() && art.width==64 && art.height==48?art:demoSprites().pokemon[frame];
}
SpriteView WalkerGame::smallArt(int frame) const noexcept {
    const auto art=companionState_.generated?sprites_.wildSmall[2][frame]:sprites_.small[frame];
    return art.valid() && art.width==32 && art.height==24?art:SpriteView{};
}
void WalkerGame::resetHomeMotion() noexcept {
    homeX_=32; homeSmall_=homeRight_=false; homeFrameMs_=0;
}
void WalkerGame::advanceHomeMotion(std::uint32_t elapsedMs) noexcept {
    // Split updates on animation and motion-expiry boundaries. No update is
    // driven by draw(), so extra renders cannot change gameplay.
    while(elapsedMs) {
        const std::uint32_t period=homeSmall_?1000:250;
        auto interval=std::min(elapsedMs,period-homeFrameMs_);
        if(motionMs_) interval=std::min(interval,motionMs_);
        elapsedMs-=interval; homeFrameMs_+=interval;
        motionMs_-=std::min(motionMs_,interval);
        if(homeFrameMs_!=period) continue;
        homeFrameMs_=0;
        if(homeSmall_) {
            if(!motionMs_) { homeX_=104;homeSmall_=homeRight_=false; continue; }
            homeX_+=homeRight_?4:-4;
            if(homeX_<=32) {homeX_=32;homeRight_=true;}
            else if(homeRight_ && homeX_>=64) {homeX_=64;homeRight_=false;}
        } else {
            homeX_=homeRight_?homeX_+4:std::max(32,homeX_-4);
            if(homeRight_ && homeX_>=96) {homeX_=96;homeSmall_=true;homeRight_=false;}
            else if(homeX_==32 && motionMs_) homeRight_=true;
        }
    }
}
void WalkerGame::checkSocialOffer() noexcept {
    if(!awake_ || screen_!=Screen::Home || !socialPending_) return;
    socialPending_=false; offer_=SocialEvent::None; offerMs_=0;
    if(random().next()%100u>=40) return;
    const auto steps=walk_.hourlySteps;
    if(!walkingPokemon_) {
        if(steps>=300 && validEncounters(encounters_)) offer_=SocialEvent::Join;
    } else if(companionState_.socialSeconds>=kSocialCooldownSeconds) {
        if(route_.validItems() && inventory_.count()<kCarrySlots && friendship()>=90 && steps>=500) offer_=SocialEvent::Item;
        else if(friendship()>=80 && steps>=250) offer_=SocialEvent::Watts50;
        else if(steps>=200) offer_=SocialEvent::Watts20;
        else if(steps>=100) offer_=SocialEvent::Watts10;
        else if(companionState_.companionSeconds>=3600 && steps<=50) offer_=SocialEvent::Bored;
    }
    if(offer_!=SocialEvent::None) offerMs_=kSocialOfferMs;
}
void WalkerGame::acceptSocialOffer() noexcept {
    socialEvent_=offer_; offer_=SocialEvent::None; offerMs_=0;
    socialPage_=socialVariant_=0; socialItem_=0;
    companionState_.socialSeconds=0;
    switch(socialEvent_) {
    case SocialEvent::Item: {
        const auto steps=walk_.hourlySteps;
        // Original ten-item courses use index 9 minus the 500-step tier.
        // Arbitrary packs use their own last item and clamp at the first.
        const auto tier=static_cast<std::size_t>(steps/500);
        const auto index=route_.itemCount-1-std::min(tier,route_.itemCount-1);
        socialItem_=route_.items[index].id; inventory_.add(socialItem_);
        break;
    }
    case SocialEvent::Watts50: walk_.awardWatts(50); break;
    case SocialEvent::Watts20: walk_.awardWatts(20); break;
    case SocialEvent::Watts10: walk_.awardWatts(10); break;
    case SocialEvent::Join:
        walkingPokemon_=true; companionState_.generated=true;
        companionState_.companionSeconds=0; walk_.hourlySteps=0; diary_.clearEntries(); break;
    default: break;
    }
    switch(socialEvent_) {
    case SocialEvent::Item: recordDiary(DiaryAction::FollowerItem,socialItem_); break;
    case SocialEvent::Watts50: recordDiary(DiaryAction::FollowerWatts50); break;
    case SocialEvent::Watts20: recordDiary(DiaryAction::FollowerWatts20); break;
    case SocialEvent::Watts10: recordDiary(DiaryAction::FollowerWatts10); break;
    case SocialEvent::Bored: recordDiary(DiaryAction::FollowerBored); break;
    case SocialEvent::Join: recordDiary(DiaryAction::GeneratedCompanion); break;
    default: break;
    }
    if(socialEvent_==SocialEvent::Watts50 || socialEvent_==SocialEvent::Watts20 ||
        socialEvent_==SocialEvent::Watts10 || socialEvent_==SocialEvent::Bored)
        socialVariant_=static_cast<int>((random().next()>>3)%3);
    screen_=Screen::Social; resetHomeMotion(); wasHome_=false;
}
void WalkerGame::wakeAfterLocalConfiguration() noexcept {
    awake_=true;
    wakeNeedsRelease_=false;
    holdMs_=0;
    displayMs_=kInputDisplayMs;
}
void WalkerGame::resumeNoSleep(std::uint32_t awayMs) noexcept {
    if(!noSleep_ || !awake_) return;
    displayMs_-=std::min(displayMs_,awayMs);
    if(displayMs_!=0) return;
    // A real wake would request exactly one social-offer check, deferred
    // until Home when waking on another screen. No Sleep suppresses LCD
    // blanking, not this opportunity to interact with the companion.
    displayMs_=kWakeDisplayMs;
    socialPending_=true;
    checkSocialOffer();
}
bool WalkerGame::setDemoNoSleep(bool enabled) noexcept {
    if(!canSetDemoNoSleep()) return false;
    if(noSleep_==enabled) return true;
    noSleep_=enabled;
    awake_=true; wakeNeedsRelease_=false; displayMs_=kWakeDisplayMs; holdMs_=0;
    return true;
}

void WalkerGame::tick(std::uint32_t elapsedMs, bool confirmHeld) noexcept {
    if(!awake_) {
        motionMs_-=std::min(motionMs_,elapsedMs);
        if(!confirmHeld) { holdMs_=0; wakeNeedsRelease_=false; return; }
        if(wakeNeedsRelease_) return;
        holdMs_+=std::min(elapsedMs,kWakeHoldMs-holdMs_);
        if(holdMs_>=kWakeHoldMs) {
            awake_=true; displayMs_=kWakeDisplayMs; holdMs_=0; socialPending_=true; checkSocialOffer();
        }
        return; // waking consumes the hold rather than selecting an option
    }
    // Only interactive time advances minigames. Elapsed time beyond the
    // inactivity deadline belongs to sleeping, not the radar/battle clocks.
    const bool sleeping=!noSleep_ && elapsedMs>=displayMs_;
    const auto asleepMs=!noSleep_ && elapsedMs>displayMs_?elapsedMs-displayMs_:0;
    checkSocialOffer();
    if(!noSleep_) {
        elapsedMs=std::min(elapsedMs,displayMs_);
        displayMs_-=elapsedMs;
        if(sleeping) { awake_=false; wakeNeedsRelease_=confirmHeld; holdMs_=0; }
    } else {
        // Let the logical inactivity clock expire without blanking the LCD.
        // Wait for a real interaction/resume, rather than rolling rewards
        // repeatedly by leaving the device unattended.
        displayMs_-=std::min(displayMs_,elapsedMs);
    }
    batteryMs_=(batteryMs_+elapsedMs%2000u)%2000u;
    phaseMs_ = (phaseMs_ + elapsedMs % 1000u) % 1000u;
    if(screen_==Screen::Home) {
        if(!wasHome_) resetHomeMotion();
        if(offerMs_) {offerMs_-=std::min(offerMs_,elapsedMs); if(!offerMs_) offer_=SocialEvent::None;}
        if(walkingPokemon_) advanceHomeMotion(elapsedMs);
        else motionMs_-=std::min(motionMs_,elapsedMs);
    } else motionMs_-=std::min(motionMs_,elapsedMs);
    motionMs_-=std::min(motionMs_,asleepMs);
    wasHome_=screen_==Screen::Home;
    if(screen_==Screen::PeerEncounter) {
        peerMs_+=std::min(elapsedMs,10000u-peerMs_);
        if(peerMs_>=10000) {screen_=Screen::Home;activePeer_={};if(!sleeping)sound(SoundCue::Completion);}
    }
    if (screen_ == Screen::Dowsing) {
        const auto before=dowsing_.phase();
        dowsing_.tick(elapsedMs, walk_.steps, random());
        if(!sleeping && before!=dowsing_.phase()){
            if(dowsing_.phase()==DowsingPhase::Found || dowsing_.phase()==DowsingPhase::Replace)
                sound(SoundCue::Found);
            else if(dowsing_.phase()==DowsingPhase::Empty || dowsing_.phase()==DowsingPhase::Hint)
                sound(SoundCue::Failure);
        }
    }
    if (screen_ == Screen::Radar) {
        const auto before=radar_.phase();
        const auto patch=radar_.visiblePatch();
        radar_.tick(elapsedMs,random());
        if (radar_.phase()==RadarPhase::Battle) {
            battle_.begin(radar_.encounter());screen_=Screen::Battle;battleIntroMs_=0;
        } else if(!sleeping && before!=radar_.phase() && radar_.phase()==RadarPhase::Escaped)
            sound(SoundCue::Escape);
        else if(!sleeping && radar_.visiblePatch()>=0 && (patch!=radar_.visiblePatch()||before!=radar_.phase()))
            sound(SoundCue::RadarResponse);
    } else if (screen_ == Screen::Battle) {
        // Entry is purely timed presentation, not an extra battle or RNG roll.
        // No action is accepted until the encounter name/message is visible.
        if(battleIntroActive()) {
            const auto before=battleIntroMs_;
            battleIntroMs_+=std::min(elapsedMs,kBattleIntroMs-battleIntroMs_);
            if(!sleeping && before<kBattleCurtainCloseMs && battleIntroMs_>=kBattleCurtainCloseMs)
                sound(SoundCue::BattleEncounter);
            return;
        }
        const auto before=battle_.phase();
        battle_.tick(elapsedMs,walk_,random());
        if(before!=BattlePhase::Lost && battle_.phase()==BattlePhase::Lost)
            recordDiary(DiaryAction::BattleDefeated,0,encounterIndex(encounters_,battle_.opponent()));
        if(!sleeping && before!=battle_.phase()){
            if(battle_.phase()==BattlePhase::Caught)sound(SoundCue::Success);
            else if(battle_.phase()==BattlePhase::Escaped)sound(SoundCue::Escape);
            else if(battle_.phase()==BattlePhase::Lost)sound(SoundCue::Failure);
        }
    }
}

void WalkerGame::press(Button button) noexcept {
    if(!awake_ || battleIntroActive()) return;
    if(noSleep_ && !displayMs_) {
        resumeNoSleep(0);
        // If the virtual wake reveals a feeling bubble, let the walker see
        // it before accepting it. Otherwise the original button still works.
        if(screen_==Screen::Home && offer_!=SocialEvent::None) return;
    }
    displayMs_=kInputDisplayMs;
    initializeDiary(std::nullopt);
    if(screen_==Screen::Settings) {
        if(settingsPage_==SettingsPage::Select) {
            if(button==Button::Left) {
                if(settingsSelected_==0) { screen_=Screen::Menu; menuMessage_=MenuMessage::None; }
                else settingsSelected_=0;
            } else if(button==Button::Right) {
                if(settingsSelected_==1) return;
                settingsSelected_=1;
            } else settingsPage_=settingsSelected_==0?SettingsPage::Volume:SettingsPage::Contrast;
        } else if(button==Button::Confirm) screen_=Screen::Home;
        else if(settingsPage_==SettingsPage::Volume) {
            settings_.volume=static_cast<std::uint8_t>((settings_.volume+(button==Button::Left?2:1))%3);
        } else {
            const auto previous=settings_.contrast;
            if(button==Button::Left && settings_.contrast>0) --settings_.contrast;
            if(button==Button::Right && settings_.contrast<9) ++settings_.contrast;
            if(previous==settings_.contrast) return;
        }
        sound(button); // preview using the newly chosen volume
        return;
    }
    if(screen_==Screen::PeerEncounter) return;
    SoundCue cue=button==Button::Confirm?SoundCue::Confirm:SoundCue::Move;
    struct Emit {AudioOutput* out;SoundCue& cue;std::uint8_t volume;~Emit(){if(out)out->play(cue,volume);}} emit{audio_,cue,settings_.volume};
    if(screen_==Screen::FriendInventory) {
        if(button==Button::Confirm) screen_=Screen::Home;
        else if(button==Button::Left) {
            if(friendPage_>0) --friendPage_;
            else if(inventoryCount()>0) {
                inventoryPage_=inventoryCount()-1;
                screen_=Screen::Inventory;
            }
        } else if(friendPage_+1<static_cast<int>(peers_.giftCount())) ++friendPage_;
        return;
    }
    if(screen_==Screen::Social) {
        if(button==Button::Confirm) {
            const int last=socialEvent_==SocialEvent::Bored?0:socialEvent_==SocialEvent::Join?1:2;
            if(socialPage_==last) {screen_=Screen::Home;socialEvent_=SocialEvent::None;resetHomeMotion();}
            else ++socialPage_;
        }
        return;
    }
    if (screen_ == Screen::Home) {
        checkSocialOffer();
        if(offer_!=SocialEvent::None) {acceptSocialOffer();cue=socialEvent_==SocialEvent::Join?SoundCue::Success:socialEvent_==SocialEvent::Bored?SoundCue::Confirm:SoundCue::Found;return;}
        resetHomeMotion(); wasHome_=false;
        // The original assigns quick menu entry points to all three buttons.
        selected_ = button == Button::Left ? kSettings :
                    button == Button::Right ? kRadar : kConnect;
        screen_ = Screen::Menu;
        menuMessage_ = MenuMessage::None;
        return;
    }
    if (screen_ == Screen::Menu) {
        if (menuMessage_ != MenuMessage::None) { menuMessage_ = MenuMessage::None; return; }
        if (button == Button::Left) {
            if (selected_ == kRadar) {screen_ = Screen::Home;cue=SoundCue::Back;}
            else --selected_;
        } else if (button == Button::Right) {
            if (selected_ == kSettings) {screen_ = Screen::Home;cue=SoundCue::Back;}
            else ++selected_;
        } else {
            switch (selected_) {
            case kRadar: {
                const auto result=radar_.begin(walk_,encounters_,walkingPokemon_,random());
                if(result==RadarStart::Started) screen_=Screen::Radar;
                else if(result==RadarStart::NotEnoughWatts) menuMessage_=MenuMessage::NotEnoughWatts;
                else if(result==RadarStart::NoPokemon) menuMessage_=MenuMessage::NoPokemon;
                else menuMessage_=MenuMessage::NoRoute;
                break;
            }
            case kDowsing: {
                const auto result = dowsing_.begin(walk_, route_, random());
                if (result == DowsingStart::Started) screen_ = Screen::Dowsing;
                else if (result == DowsingStart::NotEnoughWatts) menuMessage_ = MenuMessage::NotEnoughWatts;
                else menuMessage_ = MenuMessage::NoRoute;
                break;
            }
            case kTrainer: historyPage_ = 0; trainerPage_=TrainerPage::Card; screen_ = Screen::TrainerCard; break;
            case kInventory:
                inventoryPage_=0; friendPage_=0;
                if(inventoryCount()>0) screen_=Screen::Inventory;
                else if(peers_.giftCount()) screen_=Screen::FriendInventory;
                else menuMessage_=MenuMessage::EmptyInventory;
                break;
            case kSettings: settingsSelected_=0; settingsPage_=SettingsPage::Select; screen_ = Screen::Settings; break;
            case kConnect:
                if(!walkingPokemon_&&!registeredEmpty_&&(!receiveAvailable_||transferLocked_)) menuMessage_=MenuMessage::NoPokemon;
                else {connectSelection_=0;screen_=Screen::ConnectMenu;}
                break;
            default: break;
            }
            if(menuMessage_!=MenuMessage::None)cue=SoundCue::Failure;
        }
        return;
    }
    if(screen_==Screen::ConnectMenu || screen_==Screen::ReturnMenu) {
        const bool returning=screen_==Screen::ReturnMenu;
        const bool incoming=!returning&&receiveAvailable_&&!transferLocked_;
        const bool registeredReceive=!returning&&registeredEmpty_&&receiveAvailable_;
        const int count=registeredReceive?4:3;
        if(connectSelection_>=count)connectSelection_=count-1;
        if(button!=Button::Confirm) {
            connectSelection_=(connectSelection_+(button==Button::Left?count-1:1))%count;
        } else if(connectSelection_==count-1) {
            screen_=returning?Screen::ConnectMenu:Screen::Menu;
            connectSelection_=returning?1:0;
            cue=SoundCue::Back;
        } else if(returning) {
            screen_=Screen::ReturnPending;
            if(!returnDestination())cue=SoundCue::Failure;
        } else if((incoming&&connectSelection_==1)||(registeredReceive&&connectSelection_==2)) {
            screen_=Screen::ReceivePending;
        } else if(connectSelection_==0&&!walkingPokemon_) {
            cue=SoundCue::Failure;
        } else if(connectSelection_==0) {
            peerOffer_.reset();
            screen_=Screen::Pending;
        } else {
            screen_=Screen::ReturnMenu;
            connectSelection_=0;
        }
        return;
    }
    if(screen_==Screen::ReceivePending) {
        screen_=Screen::ConnectMenu;cue=SoundCue::Back;return;
    }
    if(screen_==Screen::ReturnPending) {
        if(button!=Button::Right) {screen_=Screen::ReturnMenu;cue=SoundCue::Back;}
        return;
    }
    if (screen_ == Screen::Dowsing) {
        dowsing_.press(button, inventory_);
        if (dowsing_.phase() == DowsingPhase::Complete) {
            if(dowsing_.rewardStored()) recordDiary(DiaryAction::DowsingItem,dowsing_.foundItem());
            screen_ = Screen::Home;
        }
        return;
    }
    if (screen_ == Screen::Radar) {
        radar_.press(button);
        if(radar_.phase()==RadarPhase::Escaped)cue=SoundCue::Failure;
        if(radar_.phase()==RadarPhase::Complete) screen_=Screen::Home;
        return;
    }
    if (screen_ == Screen::Battle) {
        const auto before=battle_.phase();
        battle_.press(button,walk_,captures_,random());
        if(before==BattlePhase::Choose){
            if(battle_.phase()==BattlePhase::Shake)cue=SoundCue::Throw;
            else if(battle_.phase()==BattlePhase::Action)switch(battle_.outcome()){
                case BattleOutcome::Hit:case BattleOutcome::Counter:cue=SoundCue::Hit;break;
                case BattleOutcome::Critical:cue=SoundCue::Critical;break;
                case BattleOutcome::Dodged:case BattleOutcome::Stare:cue=SoundCue::Dodge;break;
                case BattleOutcome::Fled:cue=SoundCue::Escape;break;
                default:break;
            }
        }
        if(battle_.phase()==BattlePhase::Complete) {
            const auto index=encounterIndex(encounters_,battle_.opponent());
            if(battle_.captureStored()) recordDiary(DiaryAction::Captured,0,index);
            else if(before==BattlePhase::Escaped) recordDiary(DiaryAction::BattleFled,0,index);
            screen_=Screen::Home;
        }
        return;
    }
    if (screen_ == Screen::Inventory) {
        if (button == Button::Left) {
            if (inventoryPage_ == 0) screen_ = Screen::Menu;
            else --inventoryPage_;
        } else if (button==Button::Right && inventoryPage_+1<inventoryCount()) {
            ++inventoryPage_;
        } else if ((button==Button::Right || button==Button::Confirm) && peers_.giftCount()) {
            friendPage_=0;screen_=Screen::FriendInventory;
        } else if (button==Button::Confirm) screen_=Screen::Home;
        return;
    }
    if (screen_ == Screen::TrainerCard) {
        if(trainerPage_!=TrainerPage::Card) {
            if(button!=Button::Confirm) return;
            if(trainerPage_==TrainerPage::StepCap && !stepCapRewardUnlocked_) {
                stepCapRewardUnlocked_=true; trainerPage_=TrainerPage::Reward;cue=SoundCue::Success;
            } else screen_=Screen::Home;
            return;
        }
        if (button == Button::Left) {
            if (historyPage_ == 0) screen_ = Screen::Menu;
            else --historyPage_;
        } else if (button == Button::Right && historyPage_ < static_cast<int>(walk_.history.size())) {
            ++historyPage_;
        } else if (button == Button::Confirm) {
            if(walk_.totalSteps>=kLifetimeStepCap) trainerPage_=TrainerPage::StepCap;
            else screen_ = Screen::Home;
        }
        return;
    }
    if (screen_==Screen::Pending && (button==Button::Confirm || button==Button::Left)) {
        peerOffer_.reset();screen_=Screen::ConnectMenu;connectSelection_=0;cue=SoundCue::Back;
    }
}

int WalkerGame::inventorySlot() const noexcept {
    int page=inventoryPage_;
    if(page<0 || page>=inventoryCount()) return -1;
    if(walkingPokemon_) {if(page==0)return 0;--page;}
    if(page<static_cast<int>(captures_.count())) return 1+page;
    page-=static_cast<int>(captures_.count());
    return 6+page;
}

void WalkerGame::draw(Framebuffer& out) const noexcept {
    out.clear();
    if(!awake_) return;
    switch (screen_) {
    case Screen::Home:
        out.blit(sprites_.route, 0, kPokemonHeight - kRouteHeight);
        if(walkingPokemon_) {
            const int frame=offerMs_?0:pokemonFrame();
            if(!homeSmall_) out.blit(largeArt(frame),homeX_,0);
            else {
                const auto small=smallArt(frame), large=largeArt(frame);
                if(small.valid() || large.valid()) for(int y=0;y<24;++y) for(int x=0;x<32;++x) {
                    const int sx=homeRight_ && !companion().fixedFacing?31-x:x;
                    const auto shade=small.valid()?small.pixels[y*32+sx]:large.pixels[(y*2)*64+sx*2];
                    if(shade!=Shade::Transparent) out.put(homeX_+x,24+y,shade);
                }
            }
        }
        homeFeeling(out,offer_);
        out.fill(0,48,kScreenWidth,1,Shade::Ink);
        homeInventory(out,captures_,inventory_);
        // Standard 5-digit steps fit to the right of the six slots. Use
        // the small digits for larger counters supplied by custom content.
        number(out,93,52,walk_.steps,walk_.steps>99999?1:2);
        break;
    case Screen::Menu:
        drawUiIcon(out,static_cast<UiIcon>(static_cast<int>(UiIcon::MenuLabelRadar)+selected_),8,0);
        drawUiIcon(out,UiIcon::MenuNavLeft,0,0);
        drawUiIcon(out,UiIcon::MenuNavRight,88,0);
        // 16x16 icon cells in the original shallow arc; the cursor sits
        // immediately above the chosen cell, without an extra underline.
        for (int i=0; i<6; ++i) {
            const int x=i*16;
            constexpr std::array<int,6> yPositions{24,27,29,29,27,24};
            const int y=yPositions[i];
            if (i==selected_)
                drawUiIcon(out,pokemonFrame()==0?UiIcon::MenuCursorFilled:UiIcon::MenuCursorInset,x+4,y-8);
            pictogram(out,i,x,y);
        }
        if (walk_.watts<=9999) {
            menuDecimal(out,72,48,walk_.watts);
            drawUiIcon(out,UiIcon::LcdWatts,80,48);
            if (const auto cost=kMenuCost[static_cast<std::size_t>(selected_)]) {
                menuDecimal(out,8,48,cost);
                drawUiIcon(out,UiIcon::LcdWatts,24,48);
                drawUiIcon(out,UiIcon::LcdSlash,40,48);
            }
        } else {
            // Custom sessions can exceed the native four-digit balance.
            // Keep every digit visible rather than overlap the cost.
            number(out,89,54,walk_.watts,1);
            out.text(91,54,"W");
            if (const auto cost=kMenuCost[static_cast<std::size_t>(selected_)]) {
                number(out,17,54,cost,1);out.text(19,54,"W");out.text(35,54,"/");
            }
        }
        if (menuMessage_ != MenuMessage::None) {
            out.fill(0,48,96,16,Shade::Background);
            outline(out,0,48,96,16);
            centered(out,53,menuMessage_==MenuMessage::NotEnoughWatts?"NOT ENOUGH WATTS":menuMessage_==MenuMessage::NoPokemon?"NO POKEMON":menuMessage_==MenuMessage::EmptyInventory?"NO ITEMS":"NO ROUTE DATA");
        }
        break;
    case Screen::TrainerCard:
        if(trainerPage_==TrainerPage::StepCap) {
            centered(out,2,"STEP MILESTONE");
            number(out,93,14,walk_.totalSteps,2);
            centered(out,28,"LIFETIME STEPS");
            number(out,93,40,walk_.elapsedHours,2);
            centered(out,54,"HOURS");
            drawUiIcon(out,UiIcon::NavRight,91,57);
            break;
        }
        if(trainerPage_==TrainerPage::Reward) {
            drawItemIcon(out,42,12,1);
            outline(out,0,32,96,32);
            centered(out,36,"CONGRATULATIONS!");
            centered(out,47,"REWARD UNLOCKED");
            drawUiIcon(out,UiIcon::NavRight,91,57);
            break;
        }
        if (historyPage_ == 0) {
            drawUiIcon(out,UiIcon::MenuLabelTrainer,8,0);
            drawUiIcon(out,UiIcon::MenuNavReturn,0,0);
            drawUiIcon(out,UiIcon::MenuNavRight,88,0);
            drawUiIcon(out,UiIcon::TrainerIcon,0,16);
            drawLcdName(out,16,16,trainerName_);
            drawUiIcon(out,UiIcon::CourseIcon,0,32);
            drawLcdName(out,16,32,route_.name.empty()?"DEMO":route_.name);
            drawUiIcon(out,UiIcon::LcdTime,0,48);
            lcdClock(out,walk_.latestTime);
        } else {
            drawUiIcon(out,UiIcon::MenuNavLeft,0,0);
            if(historyPage_<static_cast<int>(walk_.history.size()))drawUiIcon(out,UiIcon::MenuNavRight,88,0);
            drawUiIcon(out,UiIcon::LcdHyphen,24,0);
            menuDecimal(out,32,0,static_cast<std::uint32_t>(historyPage_));
            drawUiIcon(out,UiIcon::LcdDays,40,0);
            lcdField(out,0,56,16,walk_.history[static_cast<std::size_t>(historyPage_-1)]);
            drawUiIcon(out,UiIcon::LcdSteps,56,16);
            if(walk_.days>99999999) {
                // Wider custom counters still fit without overwriting a label.
                out.text(1,37,"TOT DAYS");
                number(out,95,37,walk_.days,1);
            } else {
                drawUiIcon(out,UiIcon::LcdTotalDays,0,32);
                lcdField(out,64,32,32,walk_.days);
            }
            lcdField(out,0,56,48,walk_.totalSteps);
            drawUiIcon(out,UiIcon::LcdSteps,56,48);
        }
        break;
    case Screen::Inventory: {
        drawUiIcon(out,UiIcon::MenuLabelInventory,8,0);
        drawUiIcon(out,UiIcon::MenuNavReturn,0,0);
        if(peers_.giftCount()) drawUiIcon(out,UiIcon::MenuNavRight,88,0);
        const auto slot=inventorySlot();
        const int frame=pokemonFrame();
        const auto down=frame==0?UiIcon::MenuCursorFilled:UiIcon::MenuCursorInset;
        creatureIcon(out,8,24,walkingPokemon_);
        for(int i=0;i<3;++i) {
            creatureIcon(out,24+8*i,24,i<static_cast<int>(captures_.count()));
            bagIcon(out,24+8*i,40,i<static_cast<int>(inventory_.count()));
        }
        if(slot==0) {
            drawUiIcon(out,down,8,16);
            const auto small=smallArt(frame),large=largeArt(frame);
            if(small.valid()) out.blit(small,60,24);
            else if(large.valid()) for(int y=0;y<24;++y) for(int x=0;x<32;++x) {
                const auto shade=large.pixels[y*2*64+x*2];
                if(shade!=Shade::Transparent) out.put(60+x,24+y,shade);
            }
            drawLcdPanel(out,48,companion().name.empty()?"Walking Pokemon":companion().name);
        } else if(slot>=1 && slot<=3) {
            const auto& captured=captures_.slots()[slot-1];
            const auto group=encounterIndex(encounters_,captured);
            const auto art=group<0?SpriteView{}:sprites_.wildSmall[group][frame];
            drawUiIcon(out,down,24+8*(slot-1),16);
            if(art.valid()) out.blit(art,60,24);
            else drawEncounterIcon(out,60,24,captured);
            drawLcdPanel(out,48,captured.name);
        } else if(slot>=6 && slot<=8) {
            drawUiIcon(out,down,24+8*(slot-6),32);
            drawUiIcon(out,UiIcon::ItemDetail,60,24);
            drawLcdItemPanel(out,48,route_.itemName(inventory_.at(slot-6)));
        }
        break;
    }
    case Screen::Dowsing:
        drawDowsing(out,dowsing_,route_,sprites_.route,inventory_,pokemonFrame());
        break;
    case Screen::Radar:
        drawRadar(out,radar_,pokemonFrame()); break;
    case Screen::Battle:
        {
            const bool intro=battleIntroActive();
            const auto frame=static_cast<std::size_t>(intro?(battleIntroMs_/kBattleIntroFrameMs)%2:pokemonFrame());
            std::array<SpriteView,3> wild{};
            for(std::size_t i=0;i<wild.size();++i) wild[i]=sprites_.wildSmall[i][frame];
            if(intro)drawBattleIntro(out,radar_,battle_,battleIntroMs_,static_cast<int>(frame),
                largeArt(frame),smallArt(frame),wild,encounters_);
            else drawBattle(out,battle_,largeArt(frame),captures_,smallArt(frame),wild,encounters_);
        }
        break;
    case Screen::Settings: {
        drawUiIcon(out,UiIcon::MenuLabelSettings,8,0);
        drawUiIcon(out,UiIcon::MenuNavReturn,0,0);
        drawUiIcon(out,UiIcon::SettingsSound,8,16);
        drawUiIcon(out,UiIcon::SettingsShade,56,16);
        const auto rightCursor=pokemonFrame()==0?UiIcon::CursorRightFilled:UiIcon::CursorRightInset;
        const auto downCursor=pokemonFrame()==0?UiIcon::MenuCursorFilled:UiIcon::MenuCursorInset;
        drawUiIcon(out,settingsPage_==SettingsPage::Select?rightCursor:UiIcon::CursorRightOutline,
            settingsSelected_*48,20);
        if(settingsPage_==SettingsPage::Volume) {
            constexpr std::array<UiIcon,3> levels{UiIcon::VolumeOff,UiIcon::VolumeLow,UiIcon::VolumeHigh};
            for(int i=0;i<3;++i)drawUiIcon(out,levels[i],i*32+8,40);
            drawUiIcon(out,rightCursor,settings_.volume*32,44);
        } else if(settingsPage_==SettingsPage::Contrast) {
            for(int i=0;i<10;++i)drawUiIcon(out,UiIcon::SettingsContrastSample,8+8*i,40);
            drawUiIcon(out,downCursor,8+8*settings_.contrast,32);
        }
        break;
    }
    case Screen::Social: {
        const auto frame=pokemonFrame();
        if(socialEvent_!=SocialEvent::Join || socialPage_!=0) {
            const auto small=smallArt(frame), large=largeArt(frame);
            if(small.valid()) out.blit(small,32,4);
            else if(large.valid()) {
                for(int y=0;y<24;++y) for(int x=0;x<32;++x) {
                    const auto shade=large.pixels[y*2*64+x*2];
                    if(shade!=Shade::Transparent) out.put(32+x,4+y,shade);
                }
            }
        }
        outline(out,0,32,96,32);
        if(socialEvent_==SocialEvent::Join) {
            if(socialPage_==0) {centered(out,40,"OH? A POKEMON!");centered(out,50,"IT CAME NEAR.");}
            else {centered(out,37,companion().name);centered(out,50,"JOINED YOU!");}
        } else if(socialEvent_==SocialEvent::Bored) {
            constexpr std::array<std::string_view,3> messages{"LOOKS BORED.","WANTS A WALK.","SEEMS RESTLESS."};
            centered(out,37,companion().name);centered(out,50,messages[socialVariant_]);
        } else if(socialPage_==0) {
            constexpr std::array<std::string_view,3> messages{"FOUND SOMETHING!","HAS A SURPRISE!","LOOKS HAPPY!"};
            centered(out,37,companion().name.empty()?"POKEMON":companion().name);
            centered(out,50,messages[socialVariant_]);
        } else if(socialPage_==1) centered(out,45,"WHAT IS IT?");
        else {
            drawItemIcon(out,16,15,socialItem_?socialItem_:1);
            if(socialEvent_==SocialEvent::Item) centered(out,37,route_.itemName(socialItem_));
            else centered(out,37,socialEvent_==SocialEvent::Watts50?"50 WATTS":socialEvent_==SocialEvent::Watts20?"20 WATTS":"10 WATTS");
            centered(out,50,"FOUND!");
        }
        if(frame==0) drawUiIcon(out,UiIcon::NavRight,91,57);
        break;
    }
    case Screen::FriendInventory:
        drawUiIcon(out,UiIcon::MenuLabelInventory,8,0);
        drawUiIcon(out,UiIcon::MenuNavLeft,0,0);
        for(int i=0;i<static_cast<int>(kFriendSlots);++i) {
            const int x=16+(i%5)*8,y=24+(i/5)*16;
            bagIcon(out,x,y,peers_.gifts[i]!=0);
            if(i==friendPage_) drawUiIcon(out,pokemonFrame()==0?UiIcon::MenuCursorFilled:UiIcon::MenuCursorInset,x,y-8);
        }
        drawUiIcon(out,UiIcon::GiftDetail,60,24);
        drawLcdItemPanel(out,48,route_.itemName(peers_.gifts[friendPage_]));
        break;
    case Screen::PeerEncounter: {
        const int phase=static_cast<int>(peerMs_/2000), frame=pokemonFrame();
        const auto own=smallArt(frame), large=largeArt(frame);
        const auto& remote=activePeer_.record.trainer;
        centered(out,1,remote.trainer.view());
        const int ownX=phase==0?static_cast<int>(peerMs_/125):16;
        const int otherX=phase==0?64-static_cast<int>(peerMs_/125):48;
        if(own.valid()) out.blit(own,ownX,16);
        else for(int y=0;y<24;++y) for(int x=0;x<32;++x) {
            auto pixel=large.pixels[y*2*64+x*2];
            if(pixel!=Shade::Transparent) out.put(ownX+x,16+y,pixel);
        }
        if(activePeer_.hasArt) {
            for(int y=0;y<24;++y) for(int x=0;x<32;++x) {
                auto pixel=activePeer_.small[frame][y*32+(remote.fixedFacing?x:31-x)];
                if(pixel!=Shade::Transparent) out.put(otherX+x,16+y,pixel);
            }
        } else { Encounter placeholder; placeholder.species=remote.species; drawEncounterIcon(out,otherX,16,placeholder); }
        if(phase==4) {
            centered(out,44,"GIFT RECEIVED!");
            if(peerGift_.item) centered(out,54,route_.itemName(peerGift_.item));
            else {out.text(25,54,"WATTS");number(out,72,53,peerGift_.watts,1);}
        } else {
            constexpr std::array<std::string_view,4> text{"ARRIVING","HELLO!","PLAYING","A PRESENT!"};
            centered(out,47,text[phase]);
            if(phase==2) for(int i=0;i<peerGift_.notes;++i)
                peerNote(out,(kScreenWidth-8*peerGift_.notes)/2+i*8,8);
        }
        break;
    }
    case Screen::ConnectMenu:
    case Screen::ReturnMenu: {
        const bool returning=screen_==Screen::ReturnMenu;
        constexpr std::array<std::string_view,3> connect{"TRAINER EXCHANGE","RETURN POKEMON","BACK"};
        constexpr std::array<std::string_view,3> destinations{"LOCAL SAVE","SEND TO DEVICE","BACK"};
        const std::array<std::string_view,3> incoming{walkingPokemon_?"TRAINER EXCHANGE":"NO WALKING POKEMON","RECEIVE POKEMON","BACK"};
        const auto& entries=returning?destinations:receiveAvailable_&&!transferLocked_?incoming:connect;
        centered(out,5,returning?(registeredEmpty_?"RETURN RESULTS":"RETURN POKEMON"):"CONNECT");
        out.fill(0,15,kScreenWidth,1,Shade::Ink);
        if(!returning&&registeredEmpty_){
            const bool canReceive=receiveAvailable_;
            const std::array<std::string_view,4> registered{
                walkingPokemon_?"TRAINER EXCHANGE":"NO POKEMON","RETURN RESULTS",
                canReceive?"RECEIVE POKEMON":"BACK","BACK"};
            const int count=canReceive?4:3;
            for(int row=0;row<count;++row){
                const int y=(canReceive?19:24)+(canReceive?11:12)*row;
                if(row==connectSelection_)drawUiIcon(out,UiIcon::NavRight,4,y);
                out.text(13,y,registered[static_cast<std::size_t>(row)]);
            }
        }else for(int row=0;row<3;++row) {
            const int y=24+12*row;
            if(row==connectSelection_)drawUiIcon(out,UiIcon::NavRight,4,y);
            out.text(13,y,entries[static_cast<std::size_t>(row)]);
        }
        break;
    }
    case Screen::ReceivePending:
        centered(out,5,"RECEIVE POKEMON");
        centered(out,29,"CONNECT TO HOST");
        centered(out,56,"BACK");
        break;
    case Screen::ReturnPending:
        centered(out,5,connectSelection_==0?"LOCAL SAVE":"SEND TO DEVICE");
        if(const auto destination=returnDestination()) {
            if(*destination==ReturnDestination::LocalSave) {
                if(localReturnAvailable_) {
                    centered(out,27,"CONFIRM RETURN");centered(out,39,"CLOSE THE GAME");
                } else if(remoteReturnAvailable_) {
                    centered(out,27,registeredEmpty_?"WALK NOT LOCAL":"POKEMON NOT LOCAL");centered(out,39,"SEND TO DEVICE");
                } else {
                    centered(out,27,"RETURN UNAVAILABLE");centered(out,39,"NO RETURN ADAPTER");
                }
            } else if(remoteReturnAvailable_) {
                centered(out,27,"CONNECT TO HOST");centered(out,39,"PLEASE WAIT");
            } else if(localReturnAvailable_) {
                centered(out,27,registeredEmpty_?"WALK IS LOCAL":"POKEMON IS LOCAL");centered(out,39,"USE LOCAL SAVE");
            } else {
                centered(out,27,"RETURN UNAVAILABLE");centered(out,39,"NO RETURN ADAPTER");
            }
        } else centered(out,27,"NO LINKED WALK");
        centered(out,56,"BACK");
        break;
    case Screen::Pending:
        centered(out,5,"TRAINER EXCHANGE");
        centered(out,29,validPeerId(peers_.identity)?"WAITING FOR PEER":"NO LINK ADAPTER");
        centered(out,58,"BACK");
        break;
    }
    if(batteryStatus_==BatteryStatus::Low && batteryMs_<1000) {
        const bool right=screen_==Screen::Menu || screen_==Screen::TrainerCard ||
            screen_==Screen::Inventory || screen_==Screen::FriendInventory || screen_==Screen::Settings ||
            screen_==Screen::Pending || screen_==Screen::ConnectMenu || screen_==Screen::ReceivePending ||
            screen_==Screen::ReturnMenu || screen_==Screen::ReturnPending;
        batteryIcon(out,right?88:0);
    }
}
} // namespace pwx
