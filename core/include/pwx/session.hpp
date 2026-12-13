#pragma once
#include "pwx/walker.hpp"
#include <array>
#include <memory>
#include <string>
#include <string_view>

namespace pwx {
constexpr std::size_t kMaxSessionBytes=128*1024;
constexpr std::size_t kMaxSessionItems=64;
constexpr int kSmallWidth=32, kSmallHeight=24;

// Owned, immutable, validated content for one walk. A view borrows this
// object's storage; keep it alive for the entire WalkerGame lifetime.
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
private:
    WalkSession()=default;
    friend std::unique_ptr<WalkSession> parseWalkSession(std::string_view,std::string&);
    using Large=std::array<Shade,kPokemonWidth*kPokemonHeight>;
    using Small=std::array<Shade,kSmallWidth*kSmallHeight>;
    struct Art {
        std::array<Large,2> large{};
        std::array<Small,2> small{};
        bool hasLarge=false,hasSmall=false;
    };
    std::string document_,catalog_,speciesNamespace_,routeId_,routeName_,trainer_,companionName_;
    std::uint64_t fingerprint_=0;
    bool hasCompanion_=false,hasRouteArt_=false;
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
std::unique_ptr<WalkSession> parseWalkSession(std::string_view json,std::string& error);
// Convenience for host-side demos only: serialize already selected entries.
std::string makeDemoSessionJson(std::string_view catalog,std::string_view routeId,
    RouteData route,const SessionEncounters& encounters,SpriteView routeArt={});
}
