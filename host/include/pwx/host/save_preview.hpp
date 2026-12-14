#pragma once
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
};
struct InvalidSlot { BoxSlot position; std::string error; };
struct RoutePreview { unsigned id, backgroundId; std::string name; };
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
// JSON transport for frontend boundaries, not a send/return protocol.
std::string previewHgssJson(const std::uint8_t* bytes,std::size_t size);
}
