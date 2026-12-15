// Build-time link probe for Android and native 3DS. It never opens a socket
// or exposes a network interface, even if manually executed.
#include "pwx/transport/secure_link.hpp"
#include "pwx/transport/stroll_handoff.hpp"
#include "pwx/transport/handoff_file_store.hpp"
#ifdef PWX_HOST_LINK_PROBE
#include "pwx/host/native_departure.hpp"
#endif
extern "C" int openwalker_tls_link_probe(){
    pwx::transport::LanTcp socket;
    pwx::transport::SecureLink link(socket,pwx::transport::PairSide::Receiver,
                                    pwx::transport::ReceivePurpose::Walk);
    // start fails without a connected socket, but references the actual
    // TLS handshake, entropy and socket implementations at link time.
    pwx::transport::StrollHandoff handoff(pwx::transport::PairSide::Sender,{});
    // Reference the codec/state machine as well, including PSA hash/RNG.
    // Empty invalid path exercises the linked file-store validation
    // without touching a filesystem.
    pwx::transport::HandoffFileStore store("",pwx::transport::PairSide::Sender);
    #ifdef PWX_HOST_LINK_PROBE
    // Invalid empty review/paths: link actual host-only native adapter but
    // do not access a save, create a file or start networking.
    std::string error;
    if(pwx::host::prepareNativeDeparture("","","",{},{},error)||
       pwx::host::commitNativeDeparture(store,"","","",error)!=pwx::host::HgssPublication::Rejected)return 1;
#endif
    return (link.start(0)||handoff.startHost({})||store.load()!=pwx::transport::HandoffStoreStatus::Error)?1:0;
}
#ifdef __3DS__
int main(){return openwalker_tls_link_probe();}
#endif
