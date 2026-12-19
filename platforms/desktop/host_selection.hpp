#pragma once
#include "pwx/host/native_departure.hpp"
#include "pwx/host/native_return.hpp"
#include <filesystem>

namespace pwx::desktop {

struct DesktopHostPaths {
    std::string transfers; // private authenticated handoff records
    std::string journal;   // private immutable save transaction records
    std::string backups;
    // Root comes from SDL's writable per-user folder, not a CWD or peer.
    static std::optional<DesktopHostPaths> create(const std::filesystem::path& root,std::string& error);
};

// The save picker owns this immutable snapshot. Reopening/reselecting a
// source is explicit; the desktop never routes a path supplied by a peer.
class HgssSelection {
public:
    static std::optional<HgssSelection> open(const std::filesystem::path&,std::string& error);
    const host::SavePreview& preview() const noexcept {return preview_;}
    const std::string& filename() const noexcept {return filename_;}
    const std::string& source() const noexcept {return source_;}
    const std::vector<std::uint8_t>& snapshot() const noexcept {return bytes_;}
    const host::BoxedPokemon* choosePokemon(host::BoxSlot,std::string& error);
    const host::RoutePreview* chooseRoute(unsigned,std::string& error);
    // Read-only UI review, with no journal or backup side effects.
    std::optional<host::HgssCompanion> reviewDeparture(std::string& error) const;
    // Called only after the user approves making an independent backup.
    // No publication or wireless authorization occurs at this boundary.
    std::optional<host::NativeDeparture> prepareApprovedDeparture(const DesktopHostPaths&,
        host::NativeDepartureOptions options,std::string& error) const;
    std::optional<host::NativeReturnReview> reviewReturn(const DesktopHostPaths&,
        const transport::HandoffRecord&,const transport::ReturnMessage&,
        const transport::ReturnMessage* previous,host::NativeReturnDate,std::string& error) const;
private:
    HgssSelection()=default;
    std::optional<host::BoxSlot> selected_;
    std::optional<unsigned> route_;
    std::string source_,filename_;
    host::SavePreview preview_;
    std::vector<std::uint8_t> bytes_;
};
}
