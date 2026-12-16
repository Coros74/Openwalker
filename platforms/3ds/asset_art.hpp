#pragma once
#include "pwx/session.hpp"
#include "box_pixel.hpp"
#include <functional>

namespace pwx::platform {
constexpr std::size_t kNativeSpriteCatalogLimit=8*1024*1024;
constexpr std::size_t kNativeRouteCatalogLimit=1024*1024;
constexpr std::size_t kNativeBoxCatalogLimit=4*1024*1024;
using ArchiveFrameReader=std::function<bool(std::string_view,std::size_t,std::string&)>;

// These catalogs contain only normalized LCD pixels and numeric selectors.
// JSON and PNG parsing stay at the import boundary, never in a live stroll.
bool compileNativeSprites(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error);
bool compileNativeRoutes(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error);
bool compileNativeBoxes(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error);
bool validateNativeCatalogs(std::string_view sprites,std::string_view routes,std::string_view boxes={});
bool readNativeBoxIcon(std::string_view catalog,const Encounter& target,BoxPreviewPixels& pixels,
                       unsigned frame=0);

// Produce owned sprite views for the selected Pokémon and route. Host tools
// can embed the views in a new immutable session. Demo presentation can also
// borrow the view, but an existing bound walk should not have its art replaced.
class NativeWalkArt {
public:
    void load(std::string_view sprites,std::string_view routes,std::uint32_t background,
              const Encounter& companion,const SessionEncounters& encounters);
    SpriteView route() const noexcept;
    SelectedSessionArt selected() const noexcept;
private:
    using Large=std::array<Shade,kPokemonWidth*kPokemonHeight>;
    using Small=std::array<Shade,kSmallWidth*kSmallHeight>;
    struct Creature {std::array<Large,2> large;std::array<Small,2> small;bool hasLarge=false,hasSmall=false;};
    std::array<Creature,4> creatures_{};
    Small route_{};
    bool hasRoute_=false;
};
}
