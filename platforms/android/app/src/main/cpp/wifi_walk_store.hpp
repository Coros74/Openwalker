#pragma once
#include "pwx/transport/handoff_file_store.hpp"
#include <mutex>
#include <vector>

namespace ow::wifi {
using namespace pwx::transport;
using Bytes=std::vector<std::uint8_t>;
// All accesses to the wireless journal (including profile selection) are serialized.
std::mutex& storageMutex();
std::string live(const std::string& root);
std::string folder(const std::string& root,const std::string& id);
bool retired(const std::string& root,const std::string& id);
bool setup(const std::string& root);
bool persistSession(const std::string& root,const HandoffRecord& record);
bool writeOnce(const std::string& file,const Bytes& data);
// Missing means nullopt with empty error. Damaged/oversize is an error.
std::optional<Bytes> read(const std::string& file,std::size_t limit,std::string& error);
enum class State { Idle, Prepared, Active, Frozen, Error, Recovery };
struct Saved {
    State state=State::Idle;
    std::optional<HandoffRecord> record;
    std::string error;
};
// Caller holds storageMutex. Recovery is explicit and only permitted before a
// new exchange. If an on-disk receipt exists, never expose a runnable walk.
Saved inspect(const std::string& root,bool recoverTail=false);
bool retire(const std::string& root,const std::string& id);
}
