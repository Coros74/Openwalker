#include "pwx/host/save_file.hpp"
#include "pwx/host/save_write_plan.hpp"
#include "pwx/host/save_transaction.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs=std::filesystem;
using namespace pwx::host;
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
void writeFixture(const fs::path& path,const std::vector<std::uint8_t>& bytes){
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    check(f.good(),"write disposable fixture");
}
struct TempDir {
    fs::path path;
    TempDir(){
        auto id=std::chrono::steady_clock::now().time_since_epoch().count();
        for(unsigned i=0;i<100;++i){
            auto p=fs::temp_directory_path()/("pwx-save-test-"+std::to_string(id)+"-"+std::to_string(i));
            if(fs::create_directory(p)){path=p;break;}
        }
        check(!path.empty(),"create private test directory");
    }
    ~TempDir(){if(!path.empty()){std::error_code e;fs::remove_all(path,e);}}
};
}
int main(int argc,char** argv){
    TempDir temp;
    const auto source=temp.path/"HeartGold.sav",backups=temp.path/"backup";
    std::vector<std::uint8_t> before(kHgssSaveSize);
    for(std::size_t i=0;i<before.size();++i)before[i]=static_cast<std::uint8_t>(i*19u);
    // Disposable raw byte fixture; content checks are tested separately in
    // the native HGSS stage/preview suite.
    writeFixture(source,before);
    std::string error;
    auto read=readHgssSaveFile(source.string(),error);
    check(read&&*read==before&&error.empty(),"read exact raw source image");
    check(!fs::exists(backups),"browsing makes no backup or writes");
    auto saved=createVerifiedHgssBackup(source.string(),before,backups.string(),error);
    check(saved&&error.empty(),"create and verify independent dated backup");
    auto first=readHgssSaveFile(*saved,error);
    check(first&&*first==before,"backup exact readback");
    const auto marker=fs::path(*saved).parent_path()/"verified.txt";
    std::ifstream markerFile(marker,std::ios::binary);
    const std::string markerText((std::istreambuf_iterator<char>(markerFile)),{});
    check(markerText=="OPENWALKER-HGSS-VERIFIED-1\nsize=524288\nsource="+source.string()+"\n","verified completion marker");
    auto second=createVerifiedHgssBackup(source.string(),before,backups.string(),error);
    check(second&&*second!=*saved&&fs::exists(*saved),"second backup never overwrites first");
    auto original=readHgssSaveFile(source.string(),error);
    check(original&&*original==before,"original never modified");
    auto altered=before;altered[123]^=1;
    writeFixture(source,altered); // simulate external emulator edit after preview
    auto stale=createVerifiedHgssBackup(source.string(),before,(temp.path/"stale").string(),error);
    check(!stale&&!fs::exists(temp.path/"stale")&&!error.empty(),"stale preview rejected before backup");
    check(readHgssSaveFile(source.string(),error)==std::optional<std::vector<std::uint8_t>>(altered),"conflicting source retained");
    check(readHgssSaveFile(*saved,error)==std::optional<std::vector<std::uint8_t>>(before),"prior backup remains intact");
    check(!createVerifiedHgssBackup(source.string(),altered,source.string(),error),"backup path cannot overwrite source");
    check(!createVerifiedHgssBackup(source.string(),{},backups.string(),error),"reject invalid snapshot");
    check(!readHgssSaveFile(temp.path.string(),error),"reject directory");
    check(!readHgssSaveFile((temp.path/"missing.sav").string(),error),"reject missing file");
    const auto tiny=temp.path/"tiny.sav",large=temp.path/"large.sav";
    writeFixture(tiny,std::vector<std::uint8_t>(kHgssSaveSize-1));
    writeFixture(large,std::vector<std::uint8_t>(kHgssSaveSize+1));
    check(!readHgssSaveFile(tiny.string(),error)&&!readHgssSaveFile(large.string(),error),"reject wrong file sizes");

    // Port the Android inactive-sector publication plan as a pure C++ host
    // primitive. Never call an actual file writer from this test.
    auto after=before;
    after[0x40000+10]^=1;after[0x40000+0xf700+64]^=2;
    after[0x40000+0xf628-1]^=3;
    const auto plan=makeHgssWritePlan(before,after,error);
    check(plan&&plan->targetSectorOffset==0x40000,"one sector staged");
    auto partial=before;
    for(const auto& range:plan->ranges){
        std::copy_n(after.begin()+range.offset,range.length,partial.begin()+range.offset);
        check(compatibleHgssPartialWrite(before,after,partial),"compatible interrupted write");
        check(std::equal(partial.begin(),partial.begin()+0x40000,before.begin()),"untouched other sector");
    }
    check(partial==after&&plan->ranges[2].length==16&&plan->ranges[3].length==16,
          "body/footer plan reconstructs image exactly");
    partial[4]^=8;check(!compatibleHgssPartialWrite(before,after,partial),"external edit rejected");
    partial=before;partial[0x40000+10]^=4;
    check(!compatibleHgssPartialWrite(before,after,partial),"unrelated partial byte rejected");
    after[2]^=1;check(!makeHgssWritePlan(before,after,error),"cross-sector stage rejected");
    after=before;after[0x40000+0x23000]^=1;
    check(!makeHgssWritePlan(before,after,error),"unrelated region rejected");
    check(!makeHgssWritePlan(before,before,error),"no-op stage rejected");

    if(argc==2){
        // Independent synthetic HGSS fixture from Python's native save
        // tests. Exercise the plan on actual native staged byte images.
        auto fixture=readHgssSaveFile(argv[1],error);
        check(fixture.has_value(),"load native synthetic fixture");
        auto preview=previewHgss(fixture->data(),fixture->size(),error);
        check(preview&&preview->sector==1&&preview->game=="HeartGold","preview fixture active sector");
        const auto departure=stageHgssDeparture(fixture->data(),fixture->size(),{18,30},0,error);
        check(departure.has_value(),"stage synthetic native departure");
        const auto depPlan=makeHgssWritePlan(*fixture,departure->image,error);
        check(depPlan&&depPlan->targetSectorOffset==0,"native departure targets inactive sector");
        auto inMemory=*fixture;
        for(std::size_t n=0;n<depPlan->ranges.size();++n){
            const auto range=depPlan->ranges[n];
            std::copy_n(departure->image.begin()+range.offset,range.length,inMemory.begin()+range.offset);
            check(compatibleHgssPartialWrite(*fixture,departure->image,inMemory),"native compatible partial write");
            auto active=previewHgss(inMemory.data(),inMemory.size(),error);
            check(active&&(n+1==depPlan->ranges.size()?active->sector==0:active->sector==1),
                  "old coherent sector remains until both staged footers published");
        }
        check(inMemory==departure->image,"native departure plan exact image");
        const auto recovery=stageHgssRecovery(departure->image.data(),departure->image.size(),departure->binding,error);
        check(recovery.has_value(),"stage synthetic recovery");
        const auto returnPlan=makeHgssWritePlan(departure->image,recovery->image,error);
        check(returnPlan&&returnPlan->targetSectorOffset==0x40000,"recovery targets other inactive sector");
        for(const auto range:returnPlan->ranges)
            std::copy_n(recovery->image.begin()+range.offset,range.length,inMemory.begin()+range.offset);
        check(inMemory==recovery->image,"native recovery plan exact image");
        auto verified=createVerifiedHgssBackup(argv[1],*fixture,(temp.path/"native-backup").string(),error);
        check(verified&&readHgssSaveFile(*verified,error)==fixture,"verified native fixture backup");
        check(readHgssSaveFile(argv[1],error)==fixture,"synthetic source untouched");
        // Each actual durable publication writes only a disposable copy.
        // Fault at every chunk/flush/footer boundary and after exact readback.
        auto journalRoot=temp.path/"journal";
        auto txBackups=temp.path/"txn-backups";
        const HgssRecipe recipe=HgssDepartureRecipe{{18,30},0};
        auto token=[](unsigned i){auto suffix=std::to_string(i);return std::string(32-suffix.size(),'a')+suffix;};
        unsigned boundaries=0;
        for(unsigned stop=1;stop<=32;++stop){
            const auto copy=temp.path/("copy-"+std::to_string(stop)+".sav");
            writeFixture(copy,*fixture);
            HgssTransaction tx{token(stop),copy.string(),journalRoot.string()};
            check(prepareHgssTransaction(tx,txBackups.string(),*fixture,recipe,error),"prepare verified journal");
            const auto journal=journalRoot/tx.id;
            check(readHgssSaveFile(copy.string(),error)==fixture,"prepare leaves save unchanged");
            check(!prepareHgssTransaction(tx,txBackups.string(),*fixture,recipe,error),"duplicate transaction ID rejected");
            unsigned calls=0;
            auto result=publishHgssTransaction(tx,error,[&](HgssWriteBoundary){return ++calls!=stop;});
            if(result==HgssPublication::Committed){boundaries=calls;check(stop==calls+1,"interrupted each boundary");break;}
            check(result==HgssPublication::Pending,"interruption remains pending");
            auto current=readHgssSaveFile(copy.string(),error);
            check(current&&compatibleHgssPartialWrite(*fixture,departure->image,*current),"interruption compatible with journal");
            check(std::equal(current->begin()+0x40000,current->end(),fixture->begin()+0x40000),"prior active sector byte-for-byte unchanged");
            auto active=previewHgss(current->data(),current->size(),error);
            check(active&&(active->sector==1||*current==departure->image),"previous coherent sector remains readable");
            check(!fs::exists(journal/"committed-0"),"no receipt before completion");
            if(*current==departure->image){
                // Simulate a torn receipt creation, then recover using a fresh
                // immutable receipt file rather than overwriting it.
                writeFixture(journal/"committed-0",{1,2,3});
                writeFixture(copy,*fixture);
                check(publishHgssTransaction(tx,error)==HgssPublication::Rejected,"torn receipt cannot reapply rolled-back save");
                writeFixture(copy,departure->image);
            }
            check(publishHgssTransaction(tx,error)==HgssPublication::Committed,"resume pending transaction");
            check(readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(departure->image),"exact native departure on disk");
            check(publishHgssTransaction(tx,error)==HgssPublication::AlreadyCommitted,"commit receipt idempotent");
            // If the game later advances, retry must not overwrite it.
            auto changed=departure->image;changed[0x3ff00]^=1;writeFixture(copy,changed);
            check(publishHgssTransaction(tx,error)==HgssPublication::AlreadyCommitted,"completed receipt never reapplies after game progress");
            check(readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(changed),"post-commit changes preserved");
        }
        check(boundaries>=12,"all write boundaries exercised");

        const auto conflictPath=temp.path/"conflict.sav";writeFixture(conflictPath,*fixture);
        HgssTransaction conflict{token(100),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(conflict,txBackups.string(),*fixture,recipe,error),"prepare conflict fixture");
        auto conflictDir=journalRoot/conflict.id;
        auto mixed=*fixture;const auto range=depPlan->ranges[0];
        std::copy_n(departure->image.begin()+range.offset,range.length,mixed.begin()+range.offset);
        check(mixed!=*fixture,"partial fixture actually changed");
        writeFixture(conflictPath,mixed);writeFixture(conflictDir/"intent-0",{1,2,3});
        check(publishHgssTransaction(conflict,error)==HgssPublication::Rejected,"partial save without verified intention rejected");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(mixed),"unapproved partial untouched");
        writeFixture(conflictPath,*fixture);
        auto wrong=conflict;wrong.sourcePath=source.string();
        check(publishHgssTransaction(wrong,error)==HgssPublication::Rejected,"wrong source identity rejected");
        wrong=conflict;wrong.id=token(101);
        check(publishHgssTransaction(wrong,error)==HgssPublication::Rejected,"wrong transaction ID rejected");
        auto changedAfter=departure->image;changedAfter[4]^=1;
        writeFixture(conflictDir/"after.sav",changedAfter);
        check(publishHgssTransaction(conflict,error)==HgssPublication::Rejected,"tampered staged image rejected");
        writeFixture(conflictDir/"after.sav",departure->image);
        check(publishHgssTransaction(conflict,error,[](HgssWriteBoundary){return false;})==HgssPublication::Pending,"durable intent recorded");
        mixed=*fixture;mixed[0x40000+4]^=1;writeFixture(conflictPath,mixed);
        check(publishHgssTransaction(conflict,error)==HgssPublication::Rejected,"unrelated edit after intent rejected");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(mixed),"conflict after intent preserved");
        writeFixture(conflictPath,*fixture);
        // Half-written body and footer bytes, not just clean chunk boundaries,
        // are also recoverable under the already durable intent.
        mixed=*fixture;
        for(unsigned i=0;i<3;++i){
            const auto& r=depPlan->ranges[i];
            std::copy_n(departure->image.begin()+r.offset,r.length,mixed.begin()+r.offset);
        }
        const auto footer=depPlan->ranges[3];
        std::copy_n(departure->image.begin()+footer.offset,footer.length/2,mixed.begin()+footer.offset);
        writeFixture(conflictPath,mixed);
        check(publishHgssTransaction(conflict,error)==HgssPublication::Committed,"resumable after torn footer");
        // Rotation is per selected save and only follows a verified new
        // backup. Unowned exports and the oldest still-pending backup survive.
        const auto rollingRoot=temp.path/"rolling-backups",rollingJournal=temp.path/"rolling-journal";
        const auto rollingSave=temp.path/"rolling.sav",otherSave=temp.path/"other.sav";
        writeFixture(rollingSave,*fixture);writeFixture(otherSave,*fixture);
        auto backupCount=[&](){
            unsigned n=0;
            for(const auto& e:fs::directory_iterator(rollingRoot))
                if(fs::is_regular_file(e.path()/"original.sav"))++n;
            return n;
        };
        auto legacy=createVerifiedHgssBackup(rollingSave.string(),*fixture,rollingRoot.string(),error);
        check(legacy.has_value(),"legacy backup without rotation ownership");
        const auto exported=rollingRoot/"player-export.sav";writeFixture(exported,*fixture);
        HgssTransaction interrupted{token(200),rollingSave.string(),rollingJournal.string()};
        check(prepareHgssTransaction(interrupted,rollingRoot.string(),*fixture,recipe,error),"prepare old pending rotation fixture");
        check(publishHgssTransaction(interrupted,error,[](auto){return false;})==HgssPublication::Pending,"create unfinished write");
        HgssTransaction other{token(201),otherSave.string(),rollingJournal.string()};
        check(prepareHgssTransaction(other,rollingRoot.string(),*fixture,recipe,error),"prepare other save backup with same trainer");
        check(publishHgssTransaction(other,error)==HgssPublication::Committed,"commit other save");
        const HgssRecipe rotatingRecipe=HgssDepartureRecipe{{18,30},0,
            HgssRemoteDepartureContext{0,false,false,false,std::string(64,'a')}};
        const HgssPublishGuard rotationGuard=[](const auto&,const auto&,const auto&){return true;};
        for(unsigned n=0;n<12;++n){
            writeFixture(rollingSave,*fixture);
            HgssTransaction tx{token(210+n),rollingSave.string(),rollingJournal.string()};
            check(prepareHgssTransaction(tx,rollingRoot.string(),*fixture,rotatingRecipe,error),"prepare rolling backup");
            check(publishHgssTransaction(tx,error,{},rotationGuard)==HgssPublication::Committed,"commit rolling backup");
        }
        check(backupCount()==13,"ten owned backups, one protected pending, one other save, one legacy");
        check(fs::exists(*legacy)&&fs::exists(exported),"legacy and user export not pruned");
        check(fs::exists(rollingJournal/token(210)/"backup-retired-0"),"prune is explicitly recorded in old journal");
        HgssTransaction rotated{token(210),rollingSave.string(),rollingJournal.string()};
        check(inspectHgssDepartureJournal(rotated,error).has_value(),"rotated departure can still authenticate a return");
        check(publishHgssTransaction(rotated,error,{},rotationGuard)==HgssPublication::AlreadyCommitted,"rotated transaction is still idempotent");
        HgssTransaction badNew{token(250),rollingSave.string(),rollingJournal.string()};
        check(!prepareHgssTransaction(badNew,rollingRoot.string(),*fixture,recipe,error),"failed new backup cannot trigger rotation");
        check(backupCount()==13,"no change after failed new backup");
        writeFixture(rollingSave,*fixture);
        check(publishHgssTransaction(interrupted,error)==HgssPublication::Committed,"old pending backup survived and can resume");

        // Separate actual recovery then return, using real native staging.
        HgssTransaction recover{token(102),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(recover,txBackups.string(),departure->image,HgssRecoveryRecipe{departure->binding},error),"prepare native recovery");
        check(publishHgssTransaction(recover,error)==HgssPublication::Committed,"native recovery publishes");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(recovery->image),"recovery image matches native stage");
        HgssTransaction departAgain{token(103),conflictPath.string(),journalRoot.string()};
        auto again=stageHgssDeparture(recovery->image.data(),recovery->image.size(),{18,30},0,error);
        check(again.has_value(),"new walk after recovery");
        check(prepareHgssTransaction(departAgain,txBackups.string(),recovery->image,recipe,error),"prepare departure after recovery");
        check(publishHgssTransaction(departAgain,error)==HgssPublication::Committed,"second departure");
        HgssRewards rewards{};rewards.steps=500;rewards.watts=25;rewards.uncappedXp=true;rewards.friendshipRolls=2;
        rewards.year=2026;rewards.month=12;rewards.day=15;
        auto returned=stageHgssReturn(again->image.data(),again->image.size(),again->binding,rewards,error);
        check(returned.has_value(),"real reward stage");
        HgssTransaction finish{token(104),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(finish,txBackups.string(),again->image,HgssReturnRecipe{again->binding,rewards},error),"prepare return rewards");
        check(publishHgssTransaction(finish,error)==HgssPublication::Committed,"verified native return");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(returned->image),"return matches native stage");
        HgssTransaction fail{token(105),conflictPath.string(),journalRoot.string()};
        check(!prepareHgssTransaction(fail,source.string(),returned->image,recipe,error),"backup storage failure prevents intent");
        check(publishHgssTransaction(fail,error)==HgssPublication::Rejected,"incomplete prepare cannot publish");
        HgssTransaction damaged{token(106),conflictPath.string(),journalRoot.string()};
        auto isolatedBackup=temp.path/"isolated-backup";
        check(prepareHgssTransaction(damaged,isolatedBackup.string(),returned->image,recipe,error),"prepare isolated backup");
        auto backupDir=fs::directory_iterator(isolatedBackup)->path();
        auto corrupt=returned->image;corrupt[4]^=1;writeFixture(backupDir/"original.sav",corrupt);
        check(publishHgssTransaction(damaged,error)==HgssPublication::Rejected,"modified backup rejected");
        writeFixture(backupDir/"original.sav",returned->image);
        writeFixture(journalRoot/damaged.id/"ready",{0});
        check(publishHgssTransaction(damaged,error)==HgssPublication::Rejected,"damaged ready record rejected");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(returned->image),"failed backup leaves source untouched");
        // The registered-empty recipe has its own identity and cannot be
        // published without the host's authenticated registration guard.
        HgssEmptyRewards empty{};empty.rewards.steps=200;empty.rewards.watts=10;
        empty.rewards.items={17};
        auto noMon=stageHgssEmptyReturn(returned->image.data(),returned->image.size(),again->binding,empty,error);
        check(noMon.has_value(),"stage registered empty return");
        HgssTransaction emptyTx{token(107),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(emptyTx,txBackups.string(),returned->image,HgssEmptyReturnRecipe{again->binding,empty},error),"prepare empty registered return");
        check(publishHgssTransaction(emptyTx,error)==HgssPublication::Rejected,"empty publication requires host guard");
        check(publishHgssTransaction(emptyTx,error,{},[](const auto&,const auto&,const auto&){return false;})==HgssPublication::Rejected,"wrong registration guard rejects");
        const HgssPublishGuard guard=[&](const HgssRecipe& r,const auto& before,const auto& after){
            const auto* e=std::get_if<HgssEmptyReturnRecipe>(&r);
            return e&&e->priorBinding.trainerIdentity==again->binding.trainerIdentity&&
                e->rewards.rewards.steps==200&&e->rewards.rewards.watts==10&&
                before==returned->image&&after==noMon->image;
        };
        check(publishHgssTransaction(emptyTx,error,[](HgssWriteBoundary b){return b!=HgssWriteBoundary::BodiesFlushed;},guard)==HgssPublication::Pending,"empty return interrupted safely");
        check(publishHgssTransaction(emptyTx,error,{},guard)==HgssPublication::Committed,"resume empty return");
        check(publishHgssTransaction(emptyTx,error,{},guard)==HgssPublication::AlreadyCommitted,"empty receipt is idempotent");
        check(readHgssSaveFile(conflictPath.string(),error)==std::optional<std::vector<std::uint8_t>>(noMon->image),"verified empty return exact image");
        // Use a fresh next departure without crediting the preceding empty
        // interval. The occupied and parked rewards must publish together.
        auto next=stageHgssDeparture(returned->image.data(),returned->image.size(),returned->companion,0,error);
        check(next.has_value(),"stage next departure for carryover");
        HgssCarriedRewards carry{again->binding,empty};
        auto combined=stageHgssCombinedReturn(next->image.data(),next->image.size(),next->binding,rewards,carry,error);
        check(combined.has_value()&&combined->wattsAdded==35&&combined->xpAdded==500,"combine empty steps without rewarding companion XP twice");
        auto wrongCarry=carry;
        wrongCarry.priorBinding.trainerIdentity[0]^=1;
        check(!stageHgssCombinedReturn(next->image.data(),next->image.size(),next->binding,rewards,wrongCarry,error),"reject different save carryover");
        wrongCarry=carry;wrongCarry.interval.joined=true;
        check(!stageHgssCombinedReturn(next->image.data(),next->image.size(),next->binding,rewards,wrongCarry,error),"reject occupied carryover");
        writeFixture(conflictPath,next->image);
        HgssTransaction combinedTx{token(108),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(combinedTx,txBackups.string(),next->image,HgssCombinedReturnRecipe{{next->binding,rewards},carry},error),"prepare combined return");
        check(publishHgssTransaction(combinedTx,error)==HgssPublication::Rejected,"carry requires authorization");
        const HgssPublishGuard combinedGuard=[&](const auto& r,const auto& before,const auto& after){
            return std::holds_alternative<HgssCombinedReturnRecipe>(r)&&before==next->image&&after==combined->image;
        };
        check(publishHgssTransaction(combinedTx,error,[](auto b){return b!=HgssWriteBoundary::Footer;},combinedGuard)==HgssPublication::Pending,"interrupt combined write");
        check(publishHgssTransaction(combinedTx,error,{},combinedGuard)==HgssPublication::Committed,"recover combined write");
        check(publishHgssTransaction(combinedTx,error,{},combinedGuard)==HgssPublication::AlreadyCommitted,"combined rewards cannot replay");
        HgssCarrySupplement wireObject{};
        wireObject.parcel={{std::string(64,'a'),again->binding.departureCounter},again->binding.course,empty.rewards};
        const pwx::WalkSaveTag tag{std::string(64,'a'),next->binding.departureCounter};
        auto wire=encodeHgssCarrySupplement(wireObject);
        check(wire&&isHgssCarrySupplement(*wire),"encode authenticated portable carry parcel");
        auto parcel=decodeHgssCarrySupplement(*wire);
        check(parcel&&encodeHgssCarrySupplement(*parcel)==wire,"exact carry codec roundtrip");
        auto incomplete=*wire;incomplete.pop_back();
        check(!decodeHgssCarrySupplement(incomplete),"truncated carry parcel fails closed");
        auto claimed=stageHgssPortableReturn(next->image.data(),next->image.size(),next->binding,rewards,parcel->parcel,tag,error);
        check(claimed&&claimed->wattsAdded==35&&claimed->xpAdded==500,"separate portable carry credited without extra XP");
        auto wrongTag=tag;wrongTag.identity[0]='b';
        check(!stageHgssPortableReturn(next->image.data(),next->image.size(),next->binding,rewards,parcel->parcel,wrongTag,error),"portable carry rejects wrong trainer tag");
        writeFixture(conflictPath,next->image);
        HgssTransaction portableTx{token(109),conflictPath.string(),journalRoot.string()};
        check(prepareHgssTransaction(portableTx,txBackups.string(),next->image,HgssPortableReturnRecipe{{next->binding,rewards},tag,*wire},error),"replay exact portable carry operation");
        const HgssPublishGuard portableGuard=[&](const auto& r,const auto& before,const auto& after){
            const auto* p=std::get_if<HgssPortableReturnRecipe>(&r);
            return p&&p->supplement==*wire&&before==next->image&&after==claimed->image;
        };
        check(publishHgssTransaction(portableTx,error,{},portableGuard)==HgssPublication::Committed&&
            publishHgssTransaction(portableTx,error,{},portableGuard)==HgssPublication::AlreadyCommitted,"portable parcel credited exactly once");
        check(readHgssSaveFile(argv[1],error)==fixture,"independent original synthetic fixture unchanged");

    }
    std::cout<<"Read-only save I/O, exclusive verified backups, native publication and recovery passed.\n";
}
