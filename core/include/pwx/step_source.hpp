#pragma once
#include <cstdint>
#include <optional>
namespace pwx {
// Steps since the last successful sample, or nullopt if unavailable. A
// device adapter owns counter reconciliation; gameplay only receives credit.
class StepSource {
public:
    virtual ~StepSource() = default;
    virtual std::optional<std::uint32_t> pollSteps() noexcept = 0;
};
}
