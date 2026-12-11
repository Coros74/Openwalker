#include "pwx/walker.hpp"
#include "pwx/dowsing_view.hpp"
#include "pwx/radar_view.hpp"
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
void homeIcons(Framebuffer& fb) noexcept {
    outline(fb, 6, 5, 15, 12);
    fb.fill(15, 8, 1, 6, Shade::Ink);
    fb.fill(12, 12, 4, 2, Shade::Ink);
    fb.fill(15, 8, 3, 1, Shade::Ink);
    outline(fb, 3, 55, 7, 7);
    fb.fill(3, 58, 7, 1, Shade::Ink);
    fb.fill(6, 57, 1, 3, Shade::Ink);
    outline(fb, 15, 55, 6, 7);
    fb.fill(17, 53, 2, 2, Shade::Ink);
}
// Original 16x16 placeholder pictograms, each in its own 16px menu slot.
void pictogram(Framebuffer& fb, int index, int x, int y) noexcept {
    switch (index) {
    case kRadar:
        outline(fb,x+2,y+3,12,10); fb.fill(x+7,y+2,2,12,Shade::Ink);
        fb.fill(x+1,y+7,14,2,Shade::Ink); break;
    case kDowsing:
        fb.fill(x+2,y+10,12,3,Shade::Ink); fb.fill(x+5,y+7,8,3,Shade::Mid);
        fb.fill(x+8,y+2,2,5,Shade::Ink); break;
    case kConnect:
        outline(fb,x+1,y+5,6,8); outline(fb,x+9,y+5,6,8);
        fb.fill(x+7,y+7,2,2,Shade::Mid); break;
    case kTrainer:
        outline(fb,x+1,y+3,14,11); fb.fill(x+3,y+5,3,5,Shade::Ink);
        fb.fill(x+8,y+5,5,1,Shade::Mid); fb.fill(x+8,y+8,5,1,Shade::Mid); break;
    case kInventory:
        outline(fb,x+3,y+5,10,10); outline(fb,x+6,y+2,4,5); fb.fill(x+4,y+9,8,2,Shade::Mid); break;
    case kSettings:
        outline(fb,x+4,y+4,8,8); fb.fill(x+7,y+1,2,14,Shade::Ink);
        fb.fill(x+1,y+7,14,2,Shade::Ink); fb.fill(x+6,y+6,4,4,Shade::Background); break;
    }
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

std::optional<WalkerCheckpoint> WalkerGame::checkpoint() const noexcept {
    if (injectedRandom_) return std::nullopt; // externally owned RNG cannot be serialized
    WalkerCheckpoint out;
    out.walk=walk_; out.rng=ownedRandom_.state(); out.items=inventory_.slots();
    out.walkingPokemon=walkingPokemon_; out.settings=settings_;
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
    if(injectedRandom_ || !validWalkState(saved.walk) || !saved.settings.valid()) return false;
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
    walk_=saved.walk; ownedRandom_.seed(saved.rng); inventory_=items; captures_=captures;
    walkingPokemon_=saved.walkingPokemon; settings_=saved.settings;
    dowsing_=DowsingGame{}; radar_=RadarGame{}; battle_=BattleGame{};
    screen_=Screen::Home; menuMessage_=MenuMessage::None;
    selected_=historyPage_=inventoryPage_=settingsSelected_=0; phaseMs_=0;
    settingsPage_=SettingsPage::Select; awake_=true; wakeNeedsRelease_=false;
    displayMs_=kWakeDisplayMs; holdMs_=0;
    return true;
}
void WalkerGame::tick(std::uint32_t elapsedMs, bool confirmHeld) noexcept {
    if(!awake_) {
        if(!confirmHeld) { holdMs_=0; wakeNeedsRelease_=false; return; }
        if(wakeNeedsRelease_) return;
        holdMs_+=std::min(elapsedMs,kWakeHoldMs-holdMs_);
        if(holdMs_>=kWakeHoldMs) {
            awake_=true; displayMs_=kWakeDisplayMs; holdMs_=0;
        }
        return; // waking consumes the hold rather than selecting an option
    }
    // Only interactive time advances minigames. Elapsed time beyond the
    // inactivity deadline belongs to sleeping, not the radar/battle clocks.
    const bool sleeping=elapsedMs>=displayMs_;
    elapsedMs=std::min(elapsedMs,displayMs_);
    displayMs_-=elapsedMs;
    if(sleeping) { awake_=false; wakeNeedsRelease_=confirmHeld; holdMs_=0; }
    phaseMs_ = (phaseMs_ + elapsedMs % 1000u) % 1000u;
    if (screen_ == Screen::Dowsing) dowsing_.tick(elapsedMs, walk_.steps, random());
    if (screen_ == Screen::Radar) {
        radar_.tick(elapsedMs,random());
        if (radar_.phase()==RadarPhase::Battle) {
            battle_.begin(radar_.encounter()); screen_=Screen::Battle;
        }
    } else if (screen_ == Screen::Battle) battle_.tick(elapsedMs,walk_,random());
}

void WalkerGame::press(Button button) noexcept {
    if(!awake_) return;
    displayMs_=kInputDisplayMs;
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
    sound(button);
    if (screen_ == Screen::Home) {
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
            if (selected_ == kRadar) screen_ = Screen::Home;
            else --selected_;
        } else if (button == Button::Right) {
            if (selected_ == kSettings) screen_ = Screen::Home;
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
            case kTrainer: historyPage_ = 0; screen_ = Screen::TrainerCard; break;
            case kInventory: inventoryPage_ = 0; screen_ = Screen::Inventory; break;
            case kSettings: settingsSelected_=0; settingsPage_=SettingsPage::Select; screen_ = Screen::Settings; break;
            default: screen_ = Screen::Pending; break; // No fake charge or result until the game exists.
            }
        }
        return;
    }
    if (screen_ == Screen::Dowsing) {
        dowsing_.press(button, inventory_);
        if (dowsing_.phase() == DowsingPhase::Complete) screen_ = Screen::Home;
        return;
    }
    if (screen_ == Screen::Radar) {
        radar_.press(button);
        if(radar_.phase()==RadarPhase::Complete) screen_=Screen::Home;
        return;
    }
    if (screen_ == Screen::Battle) {
        battle_.press(button,walk_,captures_,random());
        if(battle_.phase()==BattlePhase::Complete) screen_=Screen::Home;
        return;
    }
    if (screen_ == Screen::Inventory) {
        if (button == Button::Left) {
            if (inventoryPage_ == 0) screen_ = Screen::Menu;
            else --inventoryPage_;
        } else if (button == Button::Right && inventoryPage_ < static_cast<int>(inventory_.count()+captures_.count())) {
            ++inventoryPage_;
        } else if (button == Button::Confirm) screen_ = Screen::Home;
        return;
    }
    if (screen_ == Screen::TrainerCard) {
        if (button == Button::Left) {
            if (historyPage_ == 0) screen_ = Screen::Menu;
            else --historyPage_;
        } else if (button == Button::Right && historyPage_ < static_cast<int>(walk_.history.size())) {
            ++historyPage_;
        } else if (button == Button::Confirm) {
            screen_ = Screen::Home;
        }
        return;
    }
    if (button == Button::Confirm || button == Button::Left) screen_ = Screen::Menu;
}

void WalkerGame::draw(Framebuffer& out) const noexcept {
    out.clear();
    if(!awake_) return;
    switch (screen_) {
    case Screen::Home:
        out.blit(sprites_.route, 0, kPokemonHeight - kRouteHeight);
        if(walkingPokemon_) out.blit(sprites_.pokemon[static_cast<std::size_t>(pokemonFrame())], kRouteWidth, 0);
        out.fill(2, 48, kScreenWidth - 4, 1, Shade::Ink);
        homeIcons(out);
        number(out, 93, 52, walk_.steps);
        break;
    case Screen::Menu:
        centered(out, 4, kMenu[static_cast<std::size_t>(selected_)]);
        out.text(1, 4, "<");
        out.text(92, 4, ">");
        for (int i=0; i<6; ++i) {
            const int x=i*16;
            const int y=21+(i==2||i==3?4:i==1||i==4?2:0);
            if (i==selected_) {
                out.fill(x+7,y-6,3,2,Shade::Ink);
                out.fill(x+8,y-4,1,2,Shade::Ink);
                out.fill(x+1,y+17,14,1,Shade::Ink);
            }
            pictogram(out,i,x,y);
        }
        if (kMenuCost[static_cast<std::size_t>(selected_)] > 0) {
            number(out, 24, 50, kMenuCost[static_cast<std::size_t>(selected_)], 1);
            out.text(26,50,"W");
        }
        number(out, 87, 50, walk_.watts, 2);
        out.text(89,52,"W");
        if (menuMessage_ != MenuMessage::None) {
            out.fill(0,48,96,16,Shade::Background);
            outline(out,0,48,96,16);
            centered(out,53,menuMessage_==MenuMessage::NotEnoughWatts?"NOT ENOUGH WATTS":menuMessage_==MenuMessage::NoPokemon?"NO POKEMON":"NO ROUTE DATA");
        }
        break;
    case Screen::TrainerCard:
        centered(out, 3, "TRAINER CARD");
        out.text(1,3,"<");
        if(historyPage_<static_cast<int>(walk_.history.size())) out.text(92,3,">");
        if (historyPage_ == 0) {
            out.text(4,12,"TRAINER:");
            out.text(4,20,trainerName_);
            out.text(4,29,"ROUTE:");
            out.text(4,37,route_.name.empty()?"DEMO":route_.name);
            if (walk_.latestTime) {
                char buffer[8]{};
                std::snprintf(buffer,sizeof(buffer),"%02u:%02u",
                    static_cast<unsigned>(walk_.latestTime->hour),static_cast<unsigned>(walk_.latestTime->minute));
                centered(out,49,buffer,2);
            } else centered(out,49,"--:--",2);
        } else {
            char age[12]{};
            std::snprintf(age,sizeof(age),"%d DAYS AGO",historyPage_);
            centered(out,16,age);
            number(out,93,23,walk_.history[static_cast<std::size_t>(historyPage_-1)],2);
            out.text(3,37,"DAYS");
            number(out,93,37,walk_.days,1);
            out.text(3,50,"TOTAL");
            number(out,93,49,walk_.totalSteps,2);
        }
        break;
    case Screen::Inventory:
        centered(out, 1, "POKEMON ITEMS");
        out.text(1,1,"<");
        if (inventoryPage_ < static_cast<int>(inventory_.count()+captures_.count())) out.text(92,1,">");
        if (inventoryPage_ == 0) {
            if(walkingPokemon_) out.blit(sprites_.pokemon[static_cast<std::size_t>(pokemonFrame())], 16, 7);
            centered(out,58,walkingPokemon_?(companion_.name.empty()?"WALKING POKEMON":companion_.name):"NO POKEMON");
        } else if (inventoryPage_<=static_cast<int>(captures_.count())) {
            for(int i=0;i<3;++i) {
                const auto group=encounterIndex(encounters_,captures_.slots()[i]);
                const auto art=group<0?SpriteView{}:sprites_.wildSmall[group][pokemonFrame()];
                if(art.valid()) out.blit(art,i*32,18);
                else drawEncounterIcon(out,i*32,18,captures_.slots()[i]);
                if(i==inventoryPage_-1) out.fill(i*32+8,42,16,2,Shade::Ink);
            }
            centered(out,53,captures_.slots()[inventoryPage_-1].name);
        } else {
            const int itemPage=inventoryPage_-static_cast<int>(captures_.count())-1;
            for (int i=0; i<static_cast<int>(kCarrySlots); ++i) {
                const int x=16+i*28;
                drawItemIcon(out,x,25,inventory_.at(static_cast<std::size_t>(i)));
                if (i==itemPage) out.fill(x,40,12,2,Shade::Ink);
            }
            centered(out,53,route_.itemName(inventory_.at(static_cast<std::size_t>(itemPage))));
        }
        break;
    case Screen::Dowsing:
        drawDowsing(out,dowsing_,route_,sprites_.route,inventory_);
        break;
    case Screen::Radar:
        drawRadar(out,radar_); break;
    case Screen::Battle:
        {
            const auto frame=static_cast<std::size_t>(pokemonFrame());
            std::array<SpriteView,3> wild{};
            for(std::size_t i=0;i<wild.size();++i) wild[i]=sprites_.wildSmall[i][frame];
            drawBattle(out,battle_,sprites_.pokemon[frame],captures_,sprites_.small[frame],wild,encounters_);
        }
        break;
    case Screen::Settings:
        centered(out,5,"SETTINGS");
        out.text(1,5,"<");
        out.text(8,20,"SOUND"); out.text(56,20,"CONTRAST");
        outline(out,settingsSelected_==0?6:54,17,42,12);
        if(settingsPage_==SettingsPage::Volume) {
            constexpr std::array<std::string_view,3> levels{"OFF","LOW","HIGH"};
            for(int i=0;i<3;++i) {
                out.text(i*32+7,44,levels[i]);
                if(i==settings_.volume) outline(out,i*32+3,39,26,15);
            }
        } else if(settingsPage_==SettingsPage::Contrast) {
            for(int i=0;i<10;++i) {
                const int x=8+8*i;
                out.fill(x,41,7,12,static_cast<Shade>(i*3/9));
                out.text(x+2,54,std::string_view("0123456789"+i,1));
                if(i==settings_.contrast) out.text(x+2,33,">");
            }
        } else centered(out,44,"CHOOSE SETTING");
        if(settingsPage_!=SettingsPage::Select) centered(out,59,"CONFIRM TO SAVE");
        break;
    case Screen::Pending:
        centered(out,5,kMenu[static_cast<std::size_t>(selected_)]);
        centered(out,29,selected_==kConnect?"OUT OF SCOPE":"NOT READY");
        centered(out,58,"BACK");
        break;
    }
}
} // namespace pwx
