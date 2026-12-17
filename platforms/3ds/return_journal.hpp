#pragma once

#include "wireless_board.hpp"
#include "pwx/checkpoint.hpp"
#include "pwx/host/save_preview.hpp"

namespace pwx::platform {

// Show the actual verified save preview (rather than an estimate of the
// levels/experience). Item and gift counts are the exact settled checkpoint
// inventory, already validated by the return preview.
inline std::string localReturnDetails(const host::HgssReturn& summary,const WalkerCheckpoint& checkpoint){
    const auto count=[](const auto& items){
        return std::count_if(items.begin(),items.end(),[](auto item){return item!=0;});
    };
    const auto levels=summary.newLevel>=summary.oldLevel?summary.newLevel-summary.oldLevel:0u;
    return "Close the game/emulator before saving.\n"
        "Steps: "+std::to_string(checkpoint.walk.totalSteps)+
        "\nWatts added: "+std::to_string(summary.wattsAdded)+
        "\nEXP gained: "+std::to_string(summary.xpAdded)+
        "\nLevels gained: "+std::to_string(levels)+
        "\nCaught Pokemon: "+std::to_string(summary.captures.size())+
        (checkpoint.companion.generated?" (includes wild companion)":"")+
        "\nItems / gifts: "+std::to_string(count(checkpoint.items))+" / "+std::to_string(count(checkpoint.peer.gifts))+
        "\nA verified backup will be created.";
}
inline int reviewLocalReturn(const host::HgssReturn& summary,const WalkerCheckpoint& checkpoint,
                             const std::function<void()>& pumpMusic={}){
    return wireless_board::choose("Stroll journal",localReturnDetails(summary,checkpoint),
        {summary.companion.box?"Return Pokemon":"Return results","Keep walking"},true,"Return to game",pumpMusic);
}
}
