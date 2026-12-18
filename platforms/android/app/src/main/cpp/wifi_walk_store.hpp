#pragma once
#include "pwx/transport/handoff_file_store.hpp"
#include <mutex>
#include <vector>
#include "local_profile.hpp"
#include "pwx/host/save_preview.hpp"

namespace ow::wifi {
using namespace pwx::transport;
using Bytes=std::vector<std::uint8_t>;
// All accesses to the wireless journal (including profile selection) are serialized.
std::mutex& storageMutex();
std::string live(const std::string& root);
std::string fallback(const std::string& root);
std::string folder(const std::string& root,const std::string& id);
bool retired(const std::string& root,const std::string& id);
bool setup(const std::string& root);
bool persistSession(const std::string& root,const HandoffRecord& record);
bool writeOnce(const std::string& file,const Bytes& data);
// Missing means nullopt with empty error. Damaged/oversize is an error.
std::optional<Bytes> read(const std::string& file,std::size_t limit,std::string& error);
enum class State { Idle, Prepared, Active, Frozen, Error, Recovery, Registered, RegisteredFrozen };
struct Saved {
    Saved()=default;
    Saved(State s,std::optional<HandoffRecord> r,std::string e):state(s),record(std::move(r)),error(std::move(e)){}
    State state=State::Idle;
    std::optional<HandoffRecord> record;
    std::string error;
    std::uint32_t sequence=0;
    std::optional<ReturnMessage> previous,offer;
    std::string chainPath;
};
// Caller holds storageMutex. Recovery is explicit and only permitted before a
// new exchange. If an on-disk receipt exists, never expose a runnable walk.
Saved inspect(const std::string& root,bool recoverTail=false);
std::string profileBase(const std::string& root,const HandoffRecord&,std::uint32_t sequence=0);
std::string returnDirectory(const std::string& root,const HandoffRecord&);
std::optional<ReturnMessage> checkpointOffer(const std::string& root,const Saved&,std::string& error);
bool completeReturn(const std::string& root,const Saved&,const ReturnMessage&,std::string& error);
bool suspendRegistration(const std::string& root,std::string& error,bool reviewPending=false);
pwx::host::HgssReplacementReview reviewIncoming(const std::string& root,const pwx::WalkSession& next);
bool approveIncoming(const std::string& root,const pwx::WalkSession& next,bool discard,std::string& error);
struct LocalTargetReview {pwx::host::HgssReplacement decision;std::string message,token;};
LocalTargetReview reviewLocalTarget(const std::string& root,const pwx::WalkSession& next);
bool approveLocalTarget(const std::string& root,const pwx::WalkSession& next,std::string_view token,
    Bytes& carried,std::string& error);
bool finishLocalTarget(const std::string& root,const pwx::WalkSession& next,std::string& error);
bool retireFallback(const std::string& root,std::string& error);
bool prepareActivation(const std::string& root,const HandoffRecord&,std::string& error);
bool retire(const std::string& root,const std::string& id);
}
