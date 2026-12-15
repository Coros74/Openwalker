#pragma once
#include "pwx/transport/stroll_handoff.hpp"

namespace pwx::transport {
enum class DepartureState { Exchanging, ReviewOffer, ReviewCommit, Complete, Aborted, Error };

// One foreground exchange over an already mutually approved Walk link.
// The platform restores the machine from durable storage before constructing
// an exchange. Destroy this before cancelling/restarting the owning pilot.
// Tick the link (normally through ConnectionPilot) before calling tick here.
class DepartureExchange {
public:
    DepartureExchange(SecureLink& link, PairSide side, StrollHandoff& machine);
    DepartureExchange(const DepartureExchange&)=delete;
    DepartureExchange& operator=(const DepartureExchange&)=delete;
    DepartureState state() const noexcept {return state_;}
    DepartureState tick(std::uint64_t now);
    std::unique_ptr<WalkSession> offeredSession(std::string& error) const;
    bool acceptOffer(std::uint64_t now);
    bool commitDeparture(const HandoffCommit& commit,std::uint64_t now);
    bool abortDeparture(std::uint64_t now);
private:
    enum class Step { Begin, WaitOffer, WaitPrepared, WaitDecision, WaitAck, DrainAck };
    DepartureState fail() noexcept;
    bool sendDecision(std::uint64_t now);
    SecureLink& link_;
    PairSide side_;
    StrollHandoff& machine_;
    HandoffChannel channel_;
    DepartureState state_=DepartureState::Exchanging;
    Step step_=Step::Begin;
    std::optional<HandoffMessage> offer_;
    std::optional<std::uint64_t> since_;
    bool abortAck_=false;
};
}
