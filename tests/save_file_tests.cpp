#include "pwx/host/save_file.hpp"
#include "pwx/host/save_write_plan.hpp"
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
    }
    std::cout<<"Read-only save I/O, exclusive verified backups and inactive-body/footer plan passed.\n";
}
