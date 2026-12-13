#include "pwx/sound_theme.hpp"
#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
namespace {
void check(bool yes,const char* why) {if(!yes){std::cerr<<why<<'\n';std::exit(1);}}
struct Log: pwx::AudioOutput {
    pwx::SoundCue heard=pwx::SoundCue::Move;
    unsigned count=0;
    void play(pwx::SoundCue cue,std::uint8_t) noexcept override {heard=cue;++count;}
};
}
int main(){
    using namespace pwx;
    // Original synthetic note sequence, no game data.
    SoundSequence seq;
    check(decodeNativeScore({120,123,6,2,0,127},seq),"basic score");
    // 4096 watch clocks, minus 320, divided by raw compare 217;
    // 17 timer periods of 218 clocks, last period silenced, plus 321 separator.
    check(seq.size()==3 && seq[0].period==218 && seq[0].clocks==16*218 &&
        seq[1].period==0 && seq[1].clocks==218 && seq[2].clocks==321,"native timer duration");
    check(decodeNativeScore({120,123,6,130,6,3,0,126},seq) &&
        seq[0].period==218 && seq[1].period==218,"legato holds pitch and bounded repeat");
    check(decodeNativeScore({120,123,6,2,3,125,0,127},seq)&&seq.back().period==0,"rest is silent");
    for(auto bytes:{std::vector<std::uint8_t>{0,123,6,2,0,127},{6,99,0,127},{6,2},{6,2,0,127,0,127},{120,123,60,2,60,2,60,2,60,2,60,2,60,2,60,2,60,2,0,127}})
        check(!decodeNativeScore(bytes,seq),"reject malformed or excessive score");
    std::string error;
    auto t=parseSoundTheme(R"({"schema":1,"format":"native-duration-pitch-pairs","scores":{"move":[120,123,6,2,0,127]}})",error);
    check(t&&error.empty(),"extractor format parses");
    std::vector<std::int16_t> samples(kSoundMaxSamples),low(kSoundMaxSamples);
    const auto n=renderSound(samples.data(),samples.size(),SoundCue::Move,2,t.get());
    check(n==(17*218+321)*16000/32768&&n>800,"variable-length PCM");
    check(std::all_of(samples.begin()+n-100,samples.begin()+n,[](auto x){return x==0;}),"separator quiet");
    check(renderSound(low.data(),low.size(),SoundCue::Move,1,t.get())==n &&
        *std::max_element(low.begin(),low.begin()+n)==1600 &&
        *std::max_element(samples.begin(),samples.begin()+n)==4200,"volume");
    check(renderSound(samples.data(),samples.size(),SoundCue::Move,0,t.get())==0,"mute");
    check(renderSound(samples.data(),samples.size(),SoundCue::Confirm,2,t.get())==800,"missing slot fallback");
    check(renderSound(samples.data(),10,SoundCue::Move,2,t.get())==10,"buffer bound");
    check(!parseSoundTheme(R"({"schema":1,"format":"native-duration-pitch-pairs","scores":{"move":[256,2,0,127]}})",error),"bad byte");
    check(!parseSoundTheme(R"({"schema":1,"format":"native-duration-pitch-pairs","scores":{"unknown":[6,2,0,127]}})",error),"unknown slot");
    std::string all=R"({"schema":1,"format":"native-duration-pitch-pairs","scores":{)";
    for(const auto name:kSoundNames){if(all.back()!='{')all+=',';all+='"';all+=name;all+=R"(":[120,123,6,2,0,127])";}
    all+="}}";
    auto complete=parseSoundTheme(all,error);
    check(static_cast<bool>(complete),"all 16 extractor names");
    for(unsigned i=0;i<kSoundCueCount;++i)check(complete->sequence(static_cast<SoundCue>(i))!=nullptr,"all named mappings retained");
    check(decodeNativeScore({0,127},seq)&&seq.size()==1&&!seq[0].period,"intentional silent score");
    WalkerGame game(demoSprites(),{},hgss::refreshingField(),nullptr,hgss::refreshingFieldEncounters(1));
    Log log;game.setAudioOutput(&log);
    game.press(Button::Right);check(log.heard==SoundCue::Move&&log.count==1,"menu move");
    game.press(Button::Confirm);check(log.heard==SoundCue::Failure&&log.count==2,"blocked radar cue once");
    game.press(Button::Confirm);game.press(Button::Left);check(log.heard==SoundCue::Back,"back cue");
    std::cout<<"Native score decoder, PCM, volume, fallback and actual walker event tests passed\n";
}
