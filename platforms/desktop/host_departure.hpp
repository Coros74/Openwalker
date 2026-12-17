#pragma once
#include "host_selection.hpp"
#include "pwx/transport/departure_exchange.hpp"

namespace pwx::desktop {

// One desktop-owned outgoing walk. The frontend separately owns network
// discovery and compares the pairing code before attaching a borrowed link.
class HostDeparture {
public:
    static std::unique_ptr<HostDeparture> start(const DesktopHostPaths&,const host::NativeDeparture&,std::string& error);
    static std::unique_ptr<HostDeparture> reopen(const DesktopHostPaths&,const std::string& id,std::string& error);

    bool attach(transport::SecureLink&);
    // Detach before closing or replacing the SecureLink. The journal remains.
    void detach() noexcept {channel_.reset();}
    std::optional<transport::DepartureState> tick(std::uint64_t);
    bool approveSaveWrite(std::uint64_t,std::string& error);
    bool cancelDeparture(std::uint64_t);
    const std::optional<transport::HandoffRecord>& record() const noexcept {return machine_.record();}
private:
    HostDeparture(const DesktopHostPaths&,const std::string& id);
    DesktopHostPaths paths_;
    transport::HandoffFileStore store_;
    transport::StrollHandoff machine_;
    std::unique_ptr<transport::DepartureExchange> channel_;
};
}
