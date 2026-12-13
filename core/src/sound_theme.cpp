#include "pwx/sound_theme.hpp"
#include <algorithm>

namespace pwx {
namespace {
constexpr std::uint32_t kClock=32768, kSeparator=0x140;
constexpr std::array<unsigned,42> compares{{
    0xf4,0xe6,0xd9,0xcd,0xc2,0xb7,0xac,0xa3,0x9a,0x91,0x89,0x81,
    0x7a,0x73,0x6c,0x66,0x61,0x5b,0x56,0x51,0x4d,0x48,0x44,0x40,
    0x3d,0x39,0x36,0x33,0x30,0x2d,0x2b,0x28,0x26,0x24,0x22,0x20,
    0x1e,0x1c,0x1a,0x19,0x17,0x16
}};
constexpr unsigned kFallbackSamples=800;
}
const SoundSequence* SoundTheme::sequence(SoundCue cue) const noexcept {
    const auto i=static_cast<unsigned>(cue);
    return i<sequences_.size()&&!sequences_[i].empty()?&sequences_[i]:nullptr;
}
bool decodeNativeScore(const std::vector<std::uint8_t>& bytes,SoundSequence& out) {
    out.clear();
    if(bytes.size()<2 || bytes.size()>240 || bytes.size()%2)return false;
    unsigned tempo=120, currentPeriod=0, total=0;
    bool legatoBefore=false, terminal=false;
    SoundSequence result;
    const auto append=[&](unsigned ticks,unsigned period){
        if(ticks>kClock*8-total)return false;
        if(ticks)result.push_back({ticks,static_cast<std::uint16_t>(period)});
        total+=ticks;return true;
    };
    // Match the native 16-bit duration math and compare-byte divisors. Render
    // one bounded cycle for a repeat command, not an unending audio stream.
    for(std::size_t i=0;i<bytes.size();i+=2){
        const unsigned duration=bytes[i], raw=bytes[i+1], pitch=raw&127;
        if(pitch==0x7f || pitch==0x7e){
            if(i+2!=bytes.size())return false;
            terminal=true;break;
        }
        if(pitch==0x7b) {
            if(!duration || i+2>=bytes.size() || (bytes[i+3]&127)==0x7b)return false;
            tempo=duration;legatoBefore=(raw&128)!=0;continue;
        }
        if(pitch>=compares.size() && pitch!=0x7d)return false;
        const bool legato=(raw&128)!=0, rest=pitch==0x7d;
        const unsigned budget=81920u*duration/tempo;
        const unsigned compare=rest?2:compares[pitch];
        const unsigned periods=static_cast<std::uint16_t>(budget-(!rest&&!legato?kSeparator:0))/compare;
        if(rest)currentPeriod=0;
        else if(!legatoBefore || !currentPeriod)currentPeriod=compare+1;
        const unsigned clockPeriod=rest?1:currentPeriod;
        // Native timer quiets the last period when the next command is end.
        const bool ends=i+2<bytes.size() && (bytes[i+3]&127)==0x7f;
        const unsigned quiet=ends&&periods?1:0;
        if(!append((periods-quiet)*clockPeriod,rest?0:currentPeriod))return false;
        if(quiet && !append(clockPeriod,0))return false;
        if(!rest && !legato && !append(kSeparator+1,0))return false;
        legatoBefore=legato;
    }
    if(!terminal)return false;
    // A zero-length or deliberately silent score overrides the cue too.
    if(!total)result.push_back({kClock/100,0});
    out=std::move(result);return true;
}
std::size_t renderSound(std::int16_t* samples,std::size_t capacity,SoundCue cue,
                        std::uint8_t volume,const SoundTheme* theme) noexcept {
    if(!samples || !capacity || !volume || volume>2)return 0;
    const int amplitude=volume==1?1600:4200;
    if(const auto* sequence=theme?theme->sequence(cue):nullptr){
        std::size_t count=0;
        unsigned elapsed=0, phaseClocks=0, previousPeriod=0;
        for(const auto& segment:*sequence){
            if(segment.period!=previousPeriod)phaseClocks=0;
            previousPeriod=segment.period;
            const unsigned end=elapsed+segment.clocks;
            // Use cumulative rounding, not rounding each note separately.
            const auto n=static_cast<std::size_t>(static_cast<std::uint64_t>(end)*kSoundRate/kClock);
            while(count<n && count<capacity){
                const auto clocks=static_cast<unsigned>(static_cast<std::uint64_t>(count)*kClock/kSoundRate);
                const auto phase=phaseClocks+(clocks>=elapsed?clocks-elapsed:0);
                samples[count++]=segment.period?(phase%segment.period<segment.period/2?amplitude:-amplitude):0;
            }
            if(segment.period)phaseClocks=(phaseClocks+segment.clocks)%segment.period;
            elapsed=end;
            if(count==capacity)break;
        }
        return count;
    }
    // Preserve the original two synthetic tones and provide distinct,
    // independently replaceable fallback cues for other activity events.
    constexpr unsigned frequencies[kSoundCueCount]={740,1040,560,920,360,1320,880,1480,660,1180,500,260,780,1660,420,960};
    const auto index=static_cast<unsigned>(cue);
    const unsigned frequency=frequencies[index<kSoundCueCount?index:0];
    const auto count=std::min<std::size_t>(capacity,kFallbackSamples);
    for(std::size_t i=0;i<count;++i){
        const int envelope=static_cast<int>(std::min<std::size_t>({i,kFallbackSamples-i,64}));
        const int value=amplitude*envelope/64;
        samples[i]=static_cast<std::int16_t>(((i*frequency*2/kSoundRate)&1u)?value:-value);
    }
    return count;
}
}
