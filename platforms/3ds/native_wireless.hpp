#pragma once
#include "pwx/transport/secure_link.hpp"
#include "pwx/framebuffer.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <utility>
#include <cstdint>
namespace pwx::platform {
#if PWX_WITH_WIFI_TEST
// All wireless operations use the same authenticated connection screen. The
// transaction object must not outlive the paired link. No game data is sent
// until the human approves the six-digit pairing code on both devices.
struct NativeWirelessTask {
    virtual ~NativeWirelessTask()=default;
    virtual void tick(std::uint64_t now,std::uint32_t keys)=0;
    virtual std::string display() const=0;
    virtual std::vector<std::pair<std::string,std::uint32_t>> actions() const {return {};}
    // B normally disconnects without unwinding any durable commitment.
    virtual bool mayLeave() const noexcept {return true;}
    virtual std::string lcdExitLabel() const {return "Back";}
};
using NativeWirelessFactory=std::function<std::unique_ptr<NativeWirelessTask>(transport::SecureLink&)>;
using TrainerWirelessFactory=std::function<std::unique_ptr<NativeWirelessTask>(transport::SecureLink&,transport::PairSide)>;
// Return false for application exit; back, suspension and network failure
// return true. The durable operation owner decides resume semantics.
using TrainerLcdPaint=std::function<void(const Framebuffer&)>;
bool runNativeReceiveWireless(const NativeWirelessFactory& factory,const TrainerLcdPaint& paint);
bool showNativeReceiveNotice(const TrainerLcdPaint& paint,std::string message);
bool runNativeTrainerWireless(const TrainerWirelessFactory& factory,std::string alias,
                              const TrainerLcdPaint& paint);
enum class NativeConnection { Choose, Wifi, LocalWireless };
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,
                       const NativeWirelessFactory& factory,std::string alias={});
bool runNativeWireless(transport::ReceivePurpose purpose,transport::PairSide side,
                       const NativeWirelessFactory& factory,std::string alias,NativeConnection method);
#endif
}

