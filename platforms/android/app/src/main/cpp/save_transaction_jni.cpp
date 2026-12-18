#include <jni.h>
#include "pwx/host/save_preview.hpp"
#include "pwx/hgss/routes.hpp"
#include "pwx/session.hpp"
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace {
using namespace pwx;
using namespace pwx::host;
using Bytes=std::vector<std::uint8_t>;
constexpr std::size_t bindingBytes=23+136+7*4;
void error(JNIEnv* env,const char* text){
    if(!env->ExceptionCheck())env->ThrowNew(env->FindClass("java/lang/IllegalArgumentException"),text);
}
Bytes bytes(JNIEnv* env,jbyteArray array,std::size_t maximum,bool exact=true){
    if(!array)throw std::runtime_error("Missing transaction data.");
    auto n=env->GetArrayLength(array);
    if(n<0||static_cast<std::size_t>(n)>maximum||(exact&&static_cast<std::size_t>(n)!=maximum))
        throw std::runtime_error("Invalid transaction data size.");
    Bytes b(static_cast<std::size_t>(n));
    if(n)env->GetByteArrayRegion(array,0,n,reinterpret_cast<jbyte*>(b.data()));
    if(env->ExceptionCheck())throw std::runtime_error("Unable to read transaction data.");
    return b;
}
jbyteArray javaBytes(JNIEnv* env,const Bytes& b){
    auto a=env->NewByteArray(static_cast<jsize>(b.size()));
    if(a&&!b.empty())env->SetByteArrayRegion(a,0,static_cast<jsize>(b.size()),reinterpret_cast<const jbyte*>(b.data()));
    return a;
}
void append(Bytes& bytes,std::uint32_t n){
    for(unsigned i=0;i<4;i++)bytes.push_back(static_cast<std::uint8_t>(n>>(8*i)));
}
std::uint32_t take(const Bytes& bytes,std::size_t& offset){
    std::uint32_t n=0;for(unsigned i=0;i<4;i++)n|=std::uint32_t(bytes[offset++])<<(8*i);return n;
}
Bytes encode(const HgssWalkBinding& b){
    Bytes out(b.trainerIdentity.begin(),b.trainerIdentity.end());
    out.insert(out.end(),b.originalPk4.begin(),b.originalPk4.end());
    for(auto n:{b.original.box,b.original.slot,b.course,b.priorState,b.priorBox,b.priorCourse})append(out,n);
    append(out,b.departureCounter);return out;
}
HgssWalkBinding decode(const Bytes& bytes){
    if(bytes.size()!=bindingBytes)throw std::runtime_error("Invalid saved binding.");
    HgssWalkBinding b{};
    std::copy_n(bytes.data(),23,b.trainerIdentity.data());std::copy_n(bytes.data()+23,136,b.originalPk4.data());
    std::size_t o=159;b.original={take(bytes,o),take(bytes,o)};b.course=take(bytes,o);
    b.priorState=take(bytes,o);b.priorBox=take(bytes,o);b.priorCourse=take(bytes,o);b.departureCounter=take(bytes,o);
    return b;
}
std::vector<unsigned> integers(JNIEnv* env,jintArray array,unsigned maximum){
    if(!array||env->GetArrayLength(array)>static_cast<jsize>(maximum))throw std::runtime_error("Invalid reward inventory.");
    auto size=env->GetArrayLength(array);
    std::vector<jint> data(static_cast<std::size_t>(size));
    if(size)env->GetIntArrayRegion(array,0,size,data.data());
    if(env->ExceptionCheck())throw std::runtime_error("Unable to read reward inventory.");
    std::vector<unsigned> result;
    for(auto n:data){if(n<0)throw std::runtime_error("Negative reward.");result.push_back(static_cast<unsigned>(n));}
    return result;
}
Encounter companion(const HgssCompanion& c){
    Encounter e{static_cast<std::uint16_t>(c.display.species),c.display.name,
        static_cast<std::uint16_t>(c.display.level),static_cast<std::uint16_t>(c.heldItem),
        static_cast<std::uint8_t>(c.display.form),static_cast<std::uint8_t>(c.display.gender)};
    for(unsigned i=0;i<4;i++)e.moves[i]=static_cast<std::uint16_t>(c.moves[i]);
    e.shiny=c.display.shiny;return e;
}
}
extern "C" {
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_depart(JNIEnv* env,jclass,
    jbyteArray source,jint box,jint slot,jint course,jint seed){
    try{
        if(box<1||slot<1||course<0||seed<0||seed>=86400)throw std::runtime_error("Invalid departure selection.");
        auto input=bytes(env,source,kHgssSaveSize);std::string why;
        auto staged=stageHgssDeparture(input.data(),input.size(),{static_cast<unsigned>(box),static_cast<unsigned>(slot)},static_cast<unsigned>(course),why);
        if(!staged)throw std::runtime_error(why);
        auto preview=previewHgss(input.data(),input.size(),why);auto route=hgss::course(static_cast<unsigned>(course));
        if(!preview||!route)throw std::runtime_error("Invalid native departure session.");
        if(preview->language!=2||preview->gender>1)throw std::runtime_error("Real local walks currently support English HGSS saves only.");
        auto& c=staged->companion;
        auto entries=hgss::selectEncounters(*route,static_cast<std::uint32_t>(seed),static_cast<std::uint8_t>(c.type1),static_cast<std::uint8_t>(c.type2));
        auto session=makeSelectedSessionJson("hgss",std::to_string(course),preview->trainerName,companion(c),
            static_cast<std::uint8_t>(c.friendship),route->route(),entries,placeholderBackground(route->backgroundId));
        if(!appendSessionTrainerRecords(session,snapshotHgssTrainerRecords(input.data(),input.size()))||!parseWalkSession(session,why))throw std::runtime_error(why);
        auto out=env->NewObjectArray(3,env->FindClass("[B"),nullptr);
        if(!out)return nullptr;
        auto put=[&](int i,const Bytes& data){auto a=javaBytes(env,data);if(a){env->SetObjectArrayElement(out,i,a);env->DeleteLocalRef(a);}};
        put(0,staged->image);put(1,encode(staged->binding));put(2,Bytes(session.begin(),session.end()));
        return env->ExceptionCheck()?nullptr:out;
    }catch(const std::exception& e){error(env,e.what());return nullptr;}
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_recover(JNIEnv* env,jclass,jbyteArray source,jbyteArray binding){
    try{
        auto input=bytes(env,source,kHgssSaveSize);auto b=decode(bytes(env,binding,bindingBytes));std::string why;
        auto result=stageHgssRecovery(input.data(),input.size(),b,why);
        if(!result)throw std::runtime_error(why);
        return javaBytes(env,result->image);
    }catch(const std::exception& e){error(env,e.what());return nullptr;}
}
static jbyteArray stageOccupied(JNIEnv* env,
    jbyteArray source,jbyteArray binding,jint steps,jint watts,jintArray items,jintArray gifts,jintArray captures,
    jboolean uncapped,jint rolls,jint seed,jintArray nature,jint year,jint month,jint day,jintArray summary,jbyteArray supplement,const HgssCarriedRewards* carry,jstring verifiedTag=nullptr){
    try{
        if(steps<0||watts<0||rolls< -1||seed<0||year<0||month<0||day<0)throw std::runtime_error("Invalid reward parameters.");
        auto input=bytes(env,source,kHgssSaveSize);auto b=decode(bytes(env,binding,bindingBytes));
        HgssRewards r{};r.steps=steps;r.watts=watts;r.items=integers(env,items,3);r.friendGifts=integers(env,gifts,10);
        const auto payload=supplement?bytes(env,supplement,verifiedTag?8192:4096,false):Bytes{};
        auto portable=decodeHgssCarrySupplement(payload);
        if(isHgssCarrySupplement(payload)&&(!portable||!verifiedTag||carry))
            throw std::runtime_error("The carried rewards could not be authenticated.");
        r.trainerCards=portable?portable->occupiedCards:decodeHgssTrainerCards(payload);
        r.captures=integers(env,captures,3);r.uncappedXp=uncapped;
        if(rolls>=0)r.friendshipRolls=static_cast<unsigned>(rolls);
        r.encounterSeed=seed;r.year=year;r.month=month;r.day=day;
        auto draws=integers(env,nature,3);
        if(draws.size()!=3)throw std::runtime_error("Missing host nature draws.");
        std::copy(draws.begin(),draws.end(),r.natureStarts.begin());
        WalkSaveTag tag;
        if(portable){
            const char* raw=env->GetStringUTFChars(verifiedTag,nullptr);
            if(!raw)throw std::runtime_error("Could not identify the save.");
            tag={raw,b.departureCounter};env->ReleaseStringUTFChars(verifiedTag,raw);
        }
        std::string why;auto result=portable?stageHgssPortableReturn(input.data(),input.size(),b,r,portable->parcel,tag,why):
            carry?stageHgssCombinedReturn(input.data(),input.size(),b,r,*carry,why):
            stageHgssReturn(input.data(),input.size(),b,r,why);
        if(!result)throw std::runtime_error(why);
        if(summary){
            if(env->GetArrayLength(summary)!=7)throw std::runtime_error("Invalid return summary buffer.");
            jint data[7]={static_cast<jint>(result->wattsAdded),static_cast<jint>(result->oldLevel),static_cast<jint>(result->newLevel),0,0,0,static_cast<jint>(result->xpAdded)};
            for(std::size_t i=0;i<result->capturedSpecies.size();++i)data[3+i]=static_cast<jint>(result->capturedSpecies[i]);
            env->SetIntArrayRegion(summary,0,7,data);
            if(env->ExceptionCheck())return nullptr;
        }
        return javaBytes(env,result->image);
    }catch(const std::exception& e){error(env,e.what());return nullptr;}
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_stageReturnWithTrainer(JNIEnv* env,jclass,
    jbyteArray source,jbyteArray binding,jint steps,jint watts,jintArray items,jintArray gifts,jintArray captures,
    jboolean uncapped,jint rolls,jint seed,jintArray nature,jint year,jint month,jint day,jintArray summary,jbyteArray supplement){
    return stageOccupied(env,source,binding,steps,watts,items,gifts,captures,
        uncapped,rolls,seed,nature,year,month,day,summary,supplement,nullptr);
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_stagePortableReturn(JNIEnv* env,jclass,
    jbyteArray source,jbyteArray binding,jint steps,jint watts,jintArray items,jintArray gifts,jintArray captures,
    jboolean uncapped,jint rolls,jint seed,jintArray nature,jint year,jint month,jint day,jintArray summary,jbyteArray supplement,jstring tag){
    return stageOccupied(env,source,binding,steps,watts,items,gifts,captures,
        uncapped,rolls,seed,nature,year,month,day,summary,supplement,nullptr,tag);
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_stageReturnWithCarry(JNIEnv* env,jclass,
    jbyteArray source,jbyteArray binding,jint steps,jint watts,jintArray items,jintArray gifts,jintArray captures,
    jboolean uncapped,jint rolls,jint seed,jintArray nature,jint year,jint month,jint day,jintArray summary,jbyteArray supplement,
    jbyteArray prior,jint previousSteps,jint previousWatts,jintArray previousItems,
    jintArray previousGifts,jbyteArray previousSupplement){
    try{
        if(previousSteps<0||previousWatts<0)throw std::runtime_error("Invalid carried walk rewards.");
        HgssCarriedRewards carry{};carry.priorBinding=decode(bytes(env,prior,bindingBytes));
        auto& r=carry.interval.rewards;
        r.steps=previousSteps;r.watts=previousWatts;r.items=integers(env,previousItems,3);
        r.friendGifts=integers(env,previousGifts,10);r.year=year;r.month=month;r.day=day;
        if(previousSupplement)r.trainerCards=decodeHgssTrainerCards(bytes(env,previousSupplement,4096,false));
        return stageOccupied(env,source,binding,steps,watts,items,gifts,captures,
        uncapped,rolls,seed,nature,year,month,day,summary,supplement,&carry);
    }catch(const std::exception& e){error(env,e.what());return nullptr;}
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_attachPortableTrainerCards(JNIEnv* env,jclass,
    jbyteArray carry,jbyteArray cards){
    try{
        auto decoded=decodeHgssCarrySupplement(bytes(env,carry,8192,false));
        if(!decoded||!decoded->occupiedCards.empty())return nullptr;
        if(cards)decoded->occupiedCards=decodeHgssTrainerCards(bytes(env,cards,4096,false));
        auto exact=encodeHgssCarrySupplement(*decoded);
        return exact?javaBytes(env,*exact):nullptr;
    }catch(...){return nullptr;}
}
JNIEXPORT jint JNICALL Java_org_openwalker_app_NativeSaveTransaction_compareRegisteredSave(JNIEnv* env,jclass,
    jbyteArray prior,jbyteArray selected){
    try{
        const auto previous=decode(bytes(env,prior,bindingBytes)),next=decode(bytes(env,selected,bindingBytes));
        if(previous.trainerIdentity!=next.trainerIdentity)return 1;
        const auto age=std::uint32_t(next.departureCounter-previous.departureCounter);
        return age>=2&&age<0x80000000u?0:-1;
    }catch(const std::exception& e){error(env,e.what());return -1;}
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_NativeSaveTransaction_stageEmptyReturnWithTrainer(JNIEnv* env,jclass,
    jbyteArray source,jbyteArray binding,jint steps,jint watts,jintArray items,jintArray gifts,jintArray captures,
    jboolean joined,jint seed,jintArray nature,jint joinNature,jint captureSeed,jint year,jint month,jint day,jintArray summary,jbyteArray supplement){
    try{
        if(steps<0||watts<0||seed<0||joinNature<0||captureSeed<0||year<0||month<0||day<0)
            throw std::runtime_error("Invalid empty reward parameters.");
        auto input=bytes(env,source,kHgssSaveSize);auto prior=decode(bytes(env,binding,bindingBytes));
        HgssEmptyRewards empty{};auto& r=empty.rewards;
        r.steps=steps;r.watts=watts;r.items=integers(env,items,3);r.friendGifts=integers(env,gifts,10);
        if(supplement)r.trainerCards=decodeHgssTrainerCards(bytes(env,supplement,4096,false));
        r.captures=integers(env,captures,3);r.encounterSeed=seed;r.year=year;r.month=month;r.day=day;
        empty.joined=joined;empty.joiningNatureStart=joinNature;empty.captureSeed=captureSeed;
        auto draws=integers(env,nature,3);if(draws.size()!=3)throw std::runtime_error("Missing host nature draws.");
        std::copy(draws.begin(),draws.end(),r.natureStarts.begin());
        std::string why;auto result=stageHgssEmptyReturn(input.data(),input.size(),prior,empty,why);
        if(!result)throw std::runtime_error(why);
        if(summary){
            if(env->GetArrayLength(summary)!=8)throw std::runtime_error("Invalid empty return summary.");
            jint data[8]={static_cast<jint>(result->wattsAdded),0,0,0,0,0,0,0};
            for(std::size_t i=0;i<result->capturedSpecies.size();++i)data[i==3?7:3+i]=static_cast<jint>(result->capturedSpecies[i]);
            env->SetIntArrayRegion(summary,0,8,data);
            if(env->ExceptionCheck())return nullptr;
        }
        return javaBytes(env,result->image);
    }catch(const std::exception& e){error(env,e.what());return nullptr;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeSaveTransaction_validSession(JNIEnv* env,jclass,jbyteArray json){
    try{auto data=bytes(env,json,kMaxSessionBytes,false);std::string why;
        return parseWalkSession(std::string_view(reinterpret_cast<const char*>(data.data()),data.size()),why)!=nullptr;
    }catch(...){return JNI_FALSE;}
}
}
