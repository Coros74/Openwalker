#pragma once
#include "pwx/host/save_preview.hpp"

namespace pwx::host {
// Pure publication plan only. This API never opens a device or writes a save.
// A host must independently authenticate, stage a durable recovery journal,
// read fresh bytes, create a verified backup, and confirm before publishing.
struct HgssWriteRange { std::size_t offset=0,length=0; };
struct HgssWritePlan {
    std::size_t targetSectorOffset=0;
    std::array<HgssWriteRange,4> ranges{};
};
std::optional<HgssWritePlan> makeHgssWritePlan(const std::vector<std::uint8_t>& before,
    const std::vector<std::uint8_t>& after,std::string& error);
// Exact original, exact committed image, or an interrupted staged write.
// Does not authorize a resume without a durable matching transaction journal.
bool compatibleHgssPartialWrite(const std::vector<std::uint8_t>& before,
    const std::vector<std::uint8_t>& after,const std::vector<std::uint8_t>& current);
}
