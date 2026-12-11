#include "local_profile.hpp"
#include "pwx/hgss/routes.hpp"
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
void check(bool yes,const char* what) {
    if(!yes) { std::cerr<<"FAIL: "<<what<<'\n'; std::exit(1); }
}
struct Files {
    std::string base="pwx-profile-test";
    Files(){cleanup();}
    ~Files(){cleanup();}
    void cleanup() {std::remove((base+".a").c_str());std::remove((base+".b").c_str());}
};
}

int main() {
    using namespace pwx;
    using namespace pwx::platform;
    // Renaming the public app must never hide an old profile or overwrite it.
    const std::string current="pwx-rebrand-current",legacy="pwx-rebrand-legacy";
    const auto cleanupPaths=[&]{
        for(const auto& base:{current,legacy})for(const auto* suffix:{".a",".b",".session.json"})
            std::remove((base+suffix).c_str());
    };
    cleanupPaths();
    check(selectProfileBase(current,legacy)==current,"new profile location for new installs");
    auto existing=std::fopen((legacy+".a").c_str(),"wb");
    check(existing!=nullptr,"create legacy fixture");std::fputs("damaged",existing);std::fclose(existing);
    check(selectProfileBase(current,legacy)==legacy,"preserve even damaged legacy profile");
    std::remove((legacy+".a").c_str());
    existing=std::fopen((legacy+".session.json").c_str(),"wb");
    check(existing!=nullptr,"create retained session fixture");std::fclose(existing);
    check(selectProfileBase(current,legacy)==legacy,"preserve legacy retained session");
    existing=std::fopen((current+".b").c_str(),"wb");
    check(existing!=nullptr,"create current fixture");std::fclose(existing);
    check(selectProfileBase(current,legacy)==current,"current data takes precedence");
    cleanupPaths();
    LocalProfile p;
    p.courseId=22; p.seed=12345; p.type1=4;
    p.systemSteps=100000;
    const auto& course=*hgss::course(p.courseId);
    const auto selected=hgss::selectEncounters(course,p.seed,p.type1);
    WalkerGame game(demoSprites(),{},course.route(),nullptr,selected);
    game.observeTime({100,23,58}); game.addSteps(356);
    game.observeTime({101,0,1}); game.addSteps(63);
    game.seedRandom(42);
    auto saved=*game.checkpoint();
    saved.items={course.items[0].id,course.items[9].id,0};
    saved.captures={1,2,kEmptyCapture};
    check(game.restore(saved),"restore settled collection");
    p.walker=*game.checkpoint(); p.walker.settings={1,8}; p.generation=7;
    const auto encoded=encodeProfile(p);
    const auto decoded=decodeProfile(encoded);
    check(decoded && encodeProfile(*decoded)==encoded,"byte-exact roundtrip");
    check(decoded->walker.settings.volume==1 && decoded->walker.settings.contrast==8,"settings persisted");
    // Earlier records are 160/184 bytes; verify all five versions and
    // migration through the real file store, not just a synthetic decoder.
    for(unsigned version=1;version<=5;++version) {
        auto old=encoded; old[4]=static_cast<std::uint8_t>(version);
        std::fill(old.begin()+(version==1?140:version==2?142:version==3?150:version==4?169:800),old.end(),0);
        const auto length=version==5?kV5ProfileBytes:version==4?kV4ProfileBytes:kLegacyProfileBytes;
        if(version>=3) old[142]=1;
        std::uint32_t checksum=0xffffffffu;
        for(std::size_t i=0;i<length-4;++i) {
            checksum^=old[i];
            for(int j=0;j<8;++j) checksum=(checksum>>1)^((checksum&1)?0xedb88320u:0u);
        }
        checksum=~checksum;
        for(unsigned i=0;i<4;++i) old[length-4+i]=static_cast<std::uint8_t>(checksum>>(8*i));
        const auto legacy=decodeProfile(old,length);
        check(legacy && legacy->walker.settings.volume==(version==1?2:1) &&
            legacy->walker.settings.contrast==(version==1?4:8) &&
            legacy->walker.walk.totalSteps==p.walker.walk.totalSteps &&
            legacy->sessionFingerprint==(version>=3?1u:0u) &&
            (version>=4?legacy->walker.companion.lastSecond==p.walker.companion.lastSecond:!legacy->walker.companion.lastSecond) &&
            legacy->walker.diary.initialized && legacy->walker.diary.cursor==(version==5?p.walker.diary.cursor:0) && legacy->walker.walk.elapsedHours==(version==5?p.walker.walk.elapsedHours:0),
            "read each prior record without losing progress");
        Files migration;
        auto* f=std::fopen((migration.base+".a").c_str(),"wb");
        check(f && std::fwrite(old.data(),1,length,f)==length,"write old record");
        std::fclose(f);
        LocalProfile loaded;ProfileStore store(migration.base);
        check(store.load(loaded)==LoadProfile::Loaded && loaded.generation==7,"load old file");
        check(store.save(loaded) && loaded.generation==8,"migrate to new generation");
        ProfileStore next(migration.base);
        check(next.load(loaded)==LoadProfile::Loaded && loaded.generation==8 &&
             loaded.walker.walk.totalSteps==p.walker.walk.totalSteps,"mixed old/new slots load newest");
    }
    check(decoded->courseId==22 && decoded->systemSteps==100000 &&
          decoded->walker.walk.steps==63 && decoded->walker.walk.totalSteps==419 &&
          decoded->walker.walk.stepRemainder==19 && decoded->walker.walk.history[0]==356 &&
          decoded->walker.walk.watts==20 && decoded->walker.rng==42,"roundtrip all steps/history/RNG");
    WalkerGame reopened(demoSprites(),{},course.route(),nullptr,selected);
    check(reopened.restore(decoded->walker) && reopened.screen()==Screen::Home &&
          reopened.inventory().count()==2 && reopened.captures().count()==2 &&
          reopened.captures().slots()[0].moves==selected[1].moves,"session entries/captures restored exactly");
    reopened.observeTime({101,0,2});
    reopened.addSteps(1);
    check(reopened.walkState().watts==21,"remainder persists and same day does not roll");
    reopened.observeTime({102,0,0}); check(reopened.walkState().history[0]==64,"rollover after restart");
    auto bad=p;
    bad.walker.items={0,course.items[0].id,0};
    check(!decodeProfile(encodeProfile(bad)),"reject item gaps");
    bad=p; bad.walker.captures={3,kEmptyCapture,kEmptyCapture};
    check(!reopened.restore(bad.walker) && !decodeProfile(encodeProfile(bad)),"reject invalid capture without mutation");
    bad=p; bad.walker.settings.volume=3;
    check(!decodeProfile(encodeProfile(bad)),"reject invalid volume");
    bad=p; bad.walker.walk.stepRemainder=20;
    check(!decodeProfile(encodeProfile(bad)),"invalid remainder");
    bad=p; bad.walker.walk.rolloverHour=24;
    check(!decodeProfile(encodeProfile(bad)),"invalid rollover");
    bad=p; bad.courseId=27;
    check(!decodeProfile(encodeProfile(bad)),"invalid course");
    bad=p; bad.walker.walk.lastHour=INT64_MAX;
    check(!decodeProfile(encodeProfile(bad)),"reject unrepresentable high-water clock");
    bad=p; bad.walker.walk.observeTime({-2,1,0});
    check(decodeProfile(encodeProfile(bad)).has_value(),"valid backward time and signed ordinal");
    auto damaged=encoded; damaged[60]^=1;
    check(!decodeProfile(damaged),"CRC catches corruption");

    // A paid minigame interrupted by restart is not recharged or rewarded.
    auto before=*game.checkpoint();
    game.press(Button::Right); game.press(Button::Right); game.press(Button::Confirm);
    check(game.screen()==Screen::Dowsing && game.walkState().watts==before.walk.watts-3,"paid mini-game");
    auto inFlight=*game.checkpoint();
    check(reopened.restore(inFlight) && reopened.screen()==Screen::Home &&
          reopened.walkState().watts==before.walk.watts-3 && reopened.inventory().count()==2,
          "interrupted game cost and settled items retained");

    StepCounter steps;
    check(steps.sample(50000)==0 && steps.baseline()==50000,"first sample excludes old lifetime");
    check(steps.sample(50039)==39 && steps.sample(50039)==0,"exact delta once");
    StepCounter afterRestart(steps.baseline());
    check(afterRestart.sample(50120)==81,"credit steps while app closed once");
    check(afterRestart.sample(42)==0 && afterRestart.sample(47)==5,"counter reset rebase");

    Files files;
    ProfileStore store(files.base);
    LocalProfile q=p; q.generation=0;
    check(store.load(q)==LoadProfile::Missing,"new store");
    check(store.save(q) && q.generation==1,"initial commit");
    check(store.save(q) && q.generation==1,"identical record skips write");
    q.walker.walk.addSteps(20); q.systemSteps=100020;
    check(store.save(q) && q.generation==2,"second commit");
    auto stale=q; stale.generation=1;
    check(!store.save(stale),"reject stale generation");
    LocalProfile read;
    ProfileStore reader(files.base);
    check(reader.load(read)==LoadProfile::Loaded && read.generation==2 &&
          read.systemSteps==100020,"reload newest complete record and paired baseline");
    auto* f=std::fopen((files.base+".b").c_str(),"wb");
    check(f!=nullptr,"simulate torn write"); std::fputc('P',f); std::fclose(f);
    ProfileStore recover(files.base);
    check(recover.load(read)==LoadProfile::Loaded && read.generation==1 &&
          read.systemSteps==100000 && read.walker.walk.totalSteps==419,"recover prior valid record");
    StepCounter recounter(read.systemSteps);
    read.walker.walk.addSteps(recounter.sample(100020)); read.systemSteps=recounter.baseline();
    check(read.walker.walk.totalSteps==439 && recover.save(read) && read.generation==2,
          "recover exact steps after torn write without double credit");
    std::FILE* a=std::fopen((files.base+".a").c_str(),"wb"); check(a,"open A");std::fputc(0,a);std::fclose(a);
    std::FILE* b=std::fopen((files.base+".b").c_str(),"wb"); check(b,"open B");std::fputc(0,b);std::fclose(b);
    ProfileStore broken(files.base);
    check(broken.load(read)==LoadProfile::Invalid && !broken.save(read),"both invalid: refuse overwrite");
    std::cout<<"All checkpoint, step baseline, recovery and restart tests passed\n";
}
