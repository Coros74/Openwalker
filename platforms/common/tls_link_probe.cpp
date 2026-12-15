// Build-time link probe for Android and native 3DS. It never opens a socket
// or exposes a network interface, even if manually executed.
#include "pwx/transport/secure_link.hpp"
#include "pwx/transport/stroll_handoff.hpp"
extern "C" int openwalker_tls_link_probe(){
    pwx::transport::LanTcp socket;
    pwx::transport::SecureLink link(socket,pwx::transport::PairSide::Receiver,
                                    pwx::transport::ReceivePurpose::Walk);
    // start fails without a connected socket, but references the actual
    // TLS handshake, entropy and socket implementations at link time.
    pwx::transport::StrollHandoff handoff(pwx::transport::PairSide::Sender,{});
    // Reference the codec/state machine as well, including PSA hash/RNG.
    return (link.start(0)||handoff.startHost({}))?1:0;
}
#ifdef __3DS__
int main(){return openwalker_tls_link_probe();}
#endif
