#pragma once
#include "local_profile.hpp"
#include "pwx/host/save_preview.hpp"
#include "result_supplement.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <sys/stat.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace ow::local {
using namespace pwx::platform;
struct Registration {std::string id;std::uint32_t sequence=0;};
inline std::string marker(const std::string& root){return root+"/registered-local-walk";}
inline bool validId(std::string_view id){
    return id.size()==32&&id.find_first_not_of("0123456789abcdef")==std::string_view::npos;
}
inline std::string folder(const std::string& root,const std::string& id){return root+"/local-walks/"+id;}
inline std::string base(const std::string& root,const std::string& id,std::uint32_t seq){
    return folder(root,id)+(seq?"/empty-"+std::to_string(seq):"/walker");
}
inline std::optional<Registration> read(const std::string& root,std::string& error){
    error.clear();const auto path=marker(root);
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f){
        if(errno!=ENOENT||profileFilePresent(path+".bak")||profileFilePresent(path+".new"))
            error="Cannot read local registration.";
        return {};
    }
    char data[45]{};auto n=std::fread(data,1,sizeof(data),f);
    const bool ok=!std::ferror(f)&&std::fgetc(f)==EOF;std::fclose(f);
    if(!ok||n<34||n>43||data[32]!=':'||!validId(std::string_view(data,32))){error="Local registration marker is damaged.";return {};}
    std::uint64_t seq=0;
    for(std::size_t i=33;i<n;++i){
        if(data[i]<'0'||data[i]>'9'){error="Local registration sequence is invalid.";return {};}
        seq=seq*10+static_cast<unsigned>(data[i]-'0');
    }
    if(!seq||seq>UINT32_MAX||std::to_string(seq)!=std::string(data+33,n-33)){error="Invalid local registration sequence.";return {};}
    return Registration{std::string(data,32),static_cast<std::uint32_t>(seq)};
}
struct Retained {std::unique_ptr<pwx::WalkSession> session;LocalProfile profile;};
inline std::optional<Retained> load(const std::string& root,const Registration& r,std::string& error){
    Retained out{};const auto path=base(root,r.id,r.sequence);ProfileStore store(path);
    if(!validId(r.id)||store.load(out.profile)!=LoadProfile::Loaded){
        error="Local registration checkpoint is missing.";return {};
    }
    out.session=prepareSession(out.profile,true,path.c_str(),nullptr,false,{},error);
    if(!out.session||out.profile.sessionFingerprint!=out.session->fingerprint()||
       (r.sequence?out.session->transfer().has_value()||out.session->view().walkingPokemon:
        !out.session->transfer()||out.session->transfer()->walkId!=r.id)){
        error="Local registration session differs.";return {};
    }
    return out;
}
inline bool clean(const std::string& root,std::string& error){
    auto r=read(root,error);
    if(!r)return error.empty();
    const auto pending=folder(root,r->id)+"/empty-return-"+std::to_string(r->sequence)+"/journal.json";
    if(profileFilePresent(pending)||profileFilePresent(pending+".bak")||profileFilePresent(pending+".new")){
        error="A registered return still needs recovery.";return false;
    }
    auto p=load(root,*r,error);
    return p&&cleanEmptyInterval(*p->session,p->profile)&&
        pwx::host::pendingHgssTrainerCards(p->profile.walker.peer).empty();
}
inline std::optional<std::string> result(const std::string& root,const std::string& id,std::uint32_t seq,std::string& error){
    auto p=load(root,Registration{id,seq},error);if(!p)return {};
    const auto supplement=pwx::host::encodeHgssTrainerCards(pwx::host::pendingHgssTrainerCards(p->profile.walker.peer));
    if(!seq){
        auto json=pwx::makeWalkReturnResult(*p->session,p->profile.walker,p->profile.sessionFingerprint,error);
        if(json)ow::appendReturnSupplement(*json,supplement);
        return json;
    }
    const auto data=pwx::emptyWalkReturnData(*p->session,p->profile.walker,p->profile.sessionFingerprint,error);
    auto original=load(root,Registration{id,0},error);
    if(!data||!original||!original->session->transfer())return {};
    const auto list=[](const auto& values){
        std::string out="[";
        for(auto value:values){if(out.size()>1)out+=',';out+=std::to_string(value);}
        return out+"]";
    };
    const auto& binding=*original->session->transfer();
    auto json="{\"schema\":2,\"kind\":\"empty_walk_result\",\"empty_sequence\":"+
        std::to_string(seq)+",\"joined\":"+(data->joined?"true":"false")+
        ",\"walk_id\":\""+binding.walkId+"\",\"departure_sha256\":\""+binding.departureHash+
        "\",\"total_steps\":"+std::to_string(data->steps)+",\"watts\":"+std::to_string(data->watts)+
        ",\"items\":"+list(data->items)+",\"friend_gifts\":"+list(data->friendGifts)+
        ",\"captures\":"+list(data->captures)+"}";
    ow::appendReturnSupplement(json,supplement);
    return json;
}
inline std::optional<std::string> replaceableResult(const std::string& root,std::string& error){
    auto r=read(root,error);if(!r)return {};
    const auto pending=folder(root,r->id)+"/empty-return-"+std::to_string(r->sequence)+"/journal.json";
    if(profileFilePresent(pending)||profileFilePresent(pending+".bak")||profileFilePresent(pending+".new")){
        error="A registered return still needs recovery.";return {};
    }
    auto p=load(root,*r,error);
    if(!p||p->profile.walker.walkingPokemon||p->profile.walker.companion.generated)return {};
    return result(root,r->id,r->sequence,error);
}
inline bool successor(const std::string& root,const std::string& id,std::uint32_t seq,std::string_view frozen,std::string& error){
    if(!validId(id)||seq==UINT32_MAX){error="Invalid local successor identity.";return false;}
    if(seq||!frozen.empty()){
        auto exact=result(root,id,seq,error);
        if(!exact||*exact!=frozen){error="Registered receipt differs from frozen local checkpoint.";return false;}
    }
    auto prior=load(root,Registration{id,seq},error);
    return prior&&retainEmptySuccessor(base(root,id,seq),*prior->session,prior->profile,base(root,id,seq+1),error);
}
inline bool retire(const std::string& root,std::string& error,const std::string* exact=nullptr){
    auto r=read(root,error);if(!r)return error.empty();
    if(exact){
        auto now=replaceableResult(root,error);
        if(!now||*now!=*exact){error="Previous local rewards changed. Original files preserved.";return false;}
    }else if(!clean(root,error)){if(error.empty())error="Previous local registration still has rewards.";return false;}
    const auto destination=folder(root,r->id)+"/superseded-registration-"+std::to_string(r->sequence);
    if(profileFilePresent(destination)||std::rename(marker(root).c_str(),destination.c_str())!=0){
        error="Cannot archive local registration.";return false;
    }
#ifndef _WIN32
    for(const auto& p:{root,folder(root,r->id)}){
        const auto fd=open(p.c_str(),O_RDONLY|O_DIRECTORY);
        if(fd<0)return false;
        const bool ok=fsync(fd)==0;if(close(fd)!=0||!ok)return false;
    }
#endif
    return true;
}
}
