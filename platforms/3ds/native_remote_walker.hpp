#pragma once
#include "native_startup.hpp"

namespace pwx::platform {
enum class RemoteWalkerState { Idle, Prepared, Active, Frozen, Error };
// Foreground only; callers must serialize these operations and exclude other
// local or manually loaded sessions before receiving.
RemoteWalkerState inspectNativeRemoteWalker(const std::string& root,std::string& error);
std::unique_ptr<NativeStartup> openNativeRemoteWalker(const std::string& root,std::string& error);
bool receiveNativeRemoteWalk(const std::string& root,const LocalProfile& idle,std::string& error);
bool returnNativeRemoteWalk(const std::string& root,std::string_view settledResult,std::string& error);
}
