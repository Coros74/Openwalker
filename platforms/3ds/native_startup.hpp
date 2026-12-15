#pragma once
#include "../common/local_profile.hpp"

namespace pwx::platform {
// A not-yet-registered native device has no invented trainer, course or
// encounters. Its pedometer/settings are independent of any retained walk.
SessionView unregisteredNativeView() noexcept;
struct NativeStartup {
    std::unique_ptr<ProfileStore> store;
    LocalProfile profile;
    std::unique_ptr<WalkSession> session;
    bool unregistered() const noexcept { return !session; }
    SessionView view() const noexcept { return session?session->view():unregisteredNativeView(); }
};
bool nativeProfileDataPresent(const std::string& base);
// The legacy demo document is supplied only to verify old caches. Never
// create a new demo walk. Preserve old demo files and all genuine sessions.
std::unique_ptr<NativeStartup> openNativeWalker(const std::string& base,
    const std::string& incoming,LocalProfile fresh,std::string_view legacyDemo,
    std::string& error);
}
