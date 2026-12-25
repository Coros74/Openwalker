#pragma once
#include "native_startup.hpp"
#include "native_wireless.hpp"
#if PWX_WITH_HGSS_DEMO
#include "native_local.hpp"
#endif

namespace pwx::platform {
enum class RemoteWalkerState { Idle, Prepared, Active, Frozen, Registered, RegisteredFrozen, Error };
// Foreground only; callers must serialize these operations and exclude other
// local or manually loaded sessions before receiving.
RemoteWalkerState inspectNativeRemoteWalker(const std::string& root,std::string& error);
std::unique_ptr<NativeStartup> openNativeRemoteWalker(const std::string& root,std::string& error);
bool receiveNativeRemoteWalk(const std::string& root,const LocalProfile& idle,std::string& error,const TrainerLcdPaint& paint);
bool returnNativeRemoteWalk(const std::string& root,std::string& error);
// Before a clean registered walker is replaced, retain the previous
// pairing in a fallback chain; abandon it only after another activation.
bool suspendNativeRemoteRegistration(const std::string& root,std::string& error,bool reviewPending=false);
bool retireNativeRemoteFallback(const std::string& root,std::string& error);
bool nativeRemoteFallbackPresent(const std::string& root);
#if PWX_WITH_HGSS_DEMO
struct NativeLocalTargetReview {
    host::HgssReplacement decision=host::HgssReplacement::Blocked;
    std::string message;
    NativeRemoteOrigin origin;
};
NativeLocalTargetReview reviewNativeLocalTarget(const std::string& root,const WalkSaveTag& tag);
bool retireNativeRemoteForLocal(const std::string& root,const NativeLocal& local,std::string& error);
bool retirePriorNativeLocal(const std::string& root,NativeLocal& local,std::string& error);
#endif

}
