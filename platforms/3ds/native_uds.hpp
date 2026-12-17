#pragma once
#include "pwx/transport/reliable_datagram.hpp"
#include "pwx/transport/discovery.hpp"
#include <3ds.h>
#include <memory>
#include <string>
#include <vector>

namespace pwx::platform {
struct LocalWirelessPeer {
    udsNetworkStruct network{};
    transport::DatagramSessionId id{};
    std::string alias;
};

// One foreground 3DS local-WLAN network. UDS is exclusive with ordinary
// SOC Wi-Fi, and is closed before returning to the walker or selecting Wi-Fi.
// The stream borrows this object; destroy the stream before the session.
class NativeUds {
public:
    NativeUds()=default;
    ~NativeUds(){close();}
    NativeUds(const NativeUds&)=delete;
    NativeUds& operator=(const NativeUds&)=delete;
    bool open(transport::ReceivePurpose purpose,bool receiver,std::string_view alias={});
    bool scan(std::vector<LocalWirelessPeer>& peers);
    std::unique_ptr<transport::ByteStream> join(const LocalWirelessPeer& peer);
    std::unique_ptr<transport::ByteStream> accept();
    std::string alias()const;
    const std::string& error()const noexcept{return error_;}
    void close() noexcept;
private:
    bool init_=false,host_=false,network_=false,issued_=false;
    transport::ReceivePurpose purpose_=transport::ReceivePurpose::Diagnostic;
    udsBindContext bind_{};
    transport::DatagramSessionId id_{};
    std::string error_,name_;
    bool fail(const char*,Result result=0);
};
}
