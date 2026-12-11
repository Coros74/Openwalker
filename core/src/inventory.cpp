#include "pwx/inventory.hpp"

namespace pwx {

std::size_t ItemInventory::count() const noexcept {
    std::size_t count = 0;
    for (auto item : slots_) if (item != 0) ++count;
    return count;
}
bool ItemInventory::add(ItemId id) noexcept {
    if (id == 0) return false;
    for (auto& slot : slots_) {
        if (slot == 0) {
            slot = id;
            return true;
        }
    }
    return false;
}
bool ItemInventory::replace(std::size_t index, ItemId id) noexcept {
    if (index >= slots_.size() || id == 0 || slots_[index] == 0) return false;
    slots_[index] = id;
    return true;
}

} // namespace pwx
