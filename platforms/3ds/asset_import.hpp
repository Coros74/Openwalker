#pragma once
#include "asset_pack.hpp"

namespace pwx::platform {
enum class ImportExit { Back, Applied, ExitApp };
ImportExit runAssetImport(std::string folder,NativeAssetStore& store);
}
