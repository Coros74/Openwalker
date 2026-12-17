#pragma once
#include "pwx/sound_theme.hpp"
#include "pwx/walker.hpp"
#include "pwx/session.hpp"
#include "pwx/ui_theme.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <optional>
#include <utility>

namespace pwx::platform {

// App-local demo profile, never an HGSS save. Store course/RTC seed and
// types so host-selected encounters remain stable across restarts.
struct LocalProfile {
    std::uint64_t generation=0;
    std::uint8_t courseId=0;
    std::uint32_t seed=0;
    std::uint8_t type1=255,type2=255;
    WalkerCheckpoint walker;
    std::optional<std::uint32_t> systemSteps;
    std::uint64_t sessionFingerprint=0; // v3 binds the exact retained session document
};
constexpr std::size_t kProfileBytes=57344;
constexpr std::size_t kV6ProfileBytes=20480;
constexpr std::size_t kV5ProfileBytes=816;
constexpr std::size_t kV4ProfileBytes=184;
constexpr std::size_t kLegacyProfileBytes=160;
using ProfileBytes=std::array<std::uint8_t,kProfileBytes>;
ProfileBytes encodeProfile(const LocalProfile& profile) noexcept;
std::optional<LocalProfile> decodeProfile(const ProfileBytes& bytes,std::size_t length=kProfileBytes) noexcept;

// Load and retain a session package independently of the host catalog.
// New persistent profiles cache the package before committing the checkpoint.
// Existing profiles require the cached package to match their fingerprint.
// Legacy v1/v2 profiles may migrate using a reconstructed demo document.
std::unique_ptr<WalkSession> prepareSession(LocalProfile& profile,bool loaded,
    const char* base,const char* incoming,bool incomingOptional,
    std::string_view legacyOrDemo,std::string& error);

// Prepare an independently retained successor profile. The caller supplies
// distinct per-interval private paths and has already verified (or staged
// behind an unpublished commit boundary) the predecessor's exact return.
// Never overwrite an existing successor, including one already advanced
// after a crash. No game-save or network access.
bool retainEmptySuccessor(const std::string& previousBase,const WalkSession& previousSession,
    const LocalProfile& previous,const std::string& successorBase,std::string& error);
bool cleanEmptyInterval(const WalkSession& session,const LocalProfile& profile) noexcept;

// Optional local visual theme. Missing or invalid returns null; error is
// nonempty only for invalid data. Never alter profile/session files.
std::unique_ptr<SoundTheme> loadSoundTheme(const std::string& path,std::string& error);
std::unique_ptr<UiTheme> loadUiTheme(const std::string& path,std::string& error);

// Non-destructive branding/path compatibility. An unreadable existing
// file is treated as present so callers don't silently start a new walk.
bool profileFilePresent(const std::string& path);
bool profileDataPresent(const std::string& base);
std::string selectProfileBase(std::string current,std::string legacy);
enum class LoadProfile { Missing, Loaded, Invalid };
class ProfileStore {
public:
    explicit ProfileStore(std::string base):base_(std::move(base)){}
    const std::string& basePath() const noexcept {return base_;}
    LoadProfile load(LocalProfile& out);
    bool save(LocalProfile& profile);
private:
    std::string path(int slot) const { return base_+(slot==0?".a":".b"); }
    std::string base_;
    int active_=-1;
    bool ready_=false, legacy_=false;
    std::optional<ProfileBytes> last_;
};
}
