#include "pwx/session.hpp"
#include "pwx/ui_theme.hpp"
#include "pwx/sound_theme.hpp"
#include <map>
#include <vector>
#include <limits>

namespace pwx {
namespace {
// A bounded parser for the deliberately small interchange schema. Numeric
// fields are unsigned integers; name fields use the LCD's printable ASCII.
struct Json {
    enum class Kind { Null, Boolean, Number, String, Array, Object } kind=Kind::Null;
    std::uint32_t number=0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string,Json> obj;
    const Json* at(std::string_view key) const {
        const auto it=obj.find(std::string(key));
        return it==obj.end()?nullptr:&it->second;
    }
};
class Parser {
public:
    explicit Parser(std::string_view text):text_(text){}
    bool parse(Json& root) { if(!value(root,0)) return false; ws(); return pos_==text_.size(); }
private:
    std::string_view text_;
    std::size_t pos_=0,nodes_=0;
    void ws() { while(pos_<text_.size() && (text_[pos_]==' ' || text_[pos_]=='\n' || text_[pos_]=='\r' || text_[pos_]=='\t')) ++pos_; }
    bool take(char c) { ws(); if(pos_>=text_.size() || text_[pos_]!=c) return false; ++pos_; return true; }
    bool literal(std::string_view token) {
        if(text_.substr(pos_,token.size())!=token) return false;
        pos_+=token.size(); return true;
    }
    bool string(std::string& out) {
        if(!take('"')) return false;
        while(pos_<text_.size()) {
            unsigned char c=text_[pos_++];
            if(c=='"') return true;
            if(c<32) return false;
            if(c=='\\') {
                if(pos_>=text_.size()) return false;
                c=text_[pos_++];
                switch(c) {
                    case '"': case '\\': case '/': break;
                    case 'b': c='\b'; break; case 'f': c='\f'; break;
                    case 'n': c='\n'; break; case 'r': c='\r'; break; case 't': c='\t'; break;
                    case 'u': {
                        // All defined schema strings are printable ASCII. An
                        // escaped ASCII code point is equivalent to its byte.
                        unsigned code=0;
                        for(int i=0;i<4;++i) {
                            if(pos_>=text_.size()) return false;
                            const char h=text_[pos_++];
                            const int n=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;
                            if(n<0) return false;
                            code=code*16+static_cast<unsigned>(n);
                        }
                        if(code>127) return false;
                        c=static_cast<unsigned char>(code); break;
                    }
                    default: return false;
                }
            }
            if(c>=128 || out.size()>=8192) return false;
            out.push_back(static_cast<char>(c));
        }
        return false;
    }
    bool value(Json& out,unsigned depth) {
        ws(); if(pos_>=text_.size() || depth>16 || ++nodes_>2048) return false;
        const char c=text_[pos_];
        if(c=='"') { out.kind=Json::Kind::String; return string(out.str); }
        if(c=='n') return literal("null");
        if(c=='t'||c=='f') { out.kind=Json::Kind::Boolean; out.number=c=='t'; return literal(c=='t'?"true":"false"); }
        if(c>='0'&&c<='9') {
            out.kind=Json::Kind::Number;
            if(c=='0') { ++pos_; return true; }
            std::uint64_t n=0;
            while(pos_<text_.size() && text_[pos_]>='0' && text_[pos_]<='9') {
                n=n*10+static_cast<unsigned>(text_[pos_++]-'0');
                if(n>UINT32_MAX) return false;
            }
            out.number=static_cast<std::uint32_t>(n); return true;
        }
        if(c=='[') {
            ++pos_; out.kind=Json::Kind::Array;
            if(take(']')) return true;
            do { out.arr.emplace_back(); if(!value(out.arr.back(),depth+1)) return false; }
            while(take(','));
            return take(']');
        }
        if(c=='{') {
            ++pos_; out.kind=Json::Kind::Object;
            if(take('}')) return true;
            do {
                std::string key;
                if(!string(key) || key.size()>64 || !take(':')) return false;
                auto result=out.obj.emplace(std::move(key),Json{});
                if(!result.second || !value(result.first->second,depth+1)) return false;
            } while(take(','));
            return take('}');
        }
        return false;
    }
};
bool label(const Json* v,std::string& out,std::size_t max=22) {
    if(!v || v->kind!=Json::Kind::String || v->str.empty() || v->str.size()>max) return false;
    for(unsigned char c:v->str) if(c<32 || c>126) return false;
    out=v->str; return true;
}
bool hexToken(const Json* v,std::string& out,std::size_t length) {
    if(!label(v,out,length) || out.size()!=length) return false;
    for(char c:out) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
    return true;
}
template<class T> bool number(const Json* v,T& out,std::uint32_t max=std::numeric_limits<T>::max()) {
    if(!v || v->kind!=Json::Kind::Number || v->number>max) return false;
    out=static_cast<T>(v->number); return true;
}
template<class T> bool optionalNumber(const Json& v,const char* key,T& out,std::uint32_t max=std::numeric_limits<T>::max()) {
    const auto* p=v.at(key);
    return !p || number(p,out,max);
}
bool encounter(const Json& v,Encounter& e,std::string& name,bool rule) {
    if(v.kind!=Json::Kind::Object || !number(v.at("species"),e.species) || !e.species ||
       !label(v.at("name"),name) || !number(v.at("level"),e.level) || !e.level ||
       !optionalNumber(v,"held_item",e.heldItem) || !optionalNumber(v,"form",e.form) ||
       !optionalNumber(v,"gender",e.gender)) return false;
    if(const auto* moves=v.at("moves")) {
        if(moves->kind!=Json::Kind::Array || moves->arr.size()!=e.moves.size()) return false;
        for(std::size_t i=0;i<e.moves.size();++i) if(!number(&moves->arr[i],e.moves[i])) return false;
    }
    if(rule && (!number(v.at("minimum_steps"),e.minimumSteps) || !number(v.at("chance"),e.chance,100))) return false;
    if(const auto* shiny=v.at("shiny")) { if(shiny->kind!=Json::Kind::Boolean) return false; e.shiny=shiny->number!=0; }
    if(const auto* fixed=v.at("fixed_facing")) { if(fixed->kind!=Json::Kind::Boolean) return false; e.fixedFacing=fixed->number!=0; }
    e.name=name; return true;
}
template<class Pixels> bool pixels(const Json* json,Pixels& out) {
    if(!json || json->kind!=Json::Kind::String || json->str.size()!=out.size()) return false;
    for(std::size_t i=0;i<out.size();++i) {
        const char c=json->str[i];
        if(c=='.') out[i]=Shade::Transparent;
        else if(c>='0' && c<='3') out[i]=static_cast<Shade>(c-'0');
        else return false;
    }
    return true;
}
template<class Frames> bool frames(const Json* json,Frames& out,bool& present) {
    if(!json) return true;
    if(json->kind!=Json::Kind::Array || json->arr.size()!=2) return false;
    if(!pixels(&json->arr[0],out[0]) || !pixels(&json->arr[1],out[1])) return false;
    present=true; return true;
}
template<class Art> bool art(const Json& owner,Art& a) {
    const auto* v=owner.at("art");
    return !v || (v->kind==Json::Kind::Object &&
        frames(v->at("large"),a.large,a.hasLarge) && frames(v->at("small"),a.small,a.hasSmall));
}
template<class P> SpriteView sprite(const P& p,int w,int h) { return {w,h,p.data(),p.size()}; }
void quote(std::string& s,std::string_view v) {
    s+='"';
    for(char c:v) { if(c=='"' || c=='\\') s+='\\'; s+=c; }
    s+='"';
}
void field(std::string& s,std::string_view key,std::string_view v) { quote(s,key);s+=':';quote(s,v); }
template<class T> void field(std::string& s,std::string_view key,T n) {
    quote(s,key); s+=':'; s+=std::to_string(n);
}
bool present(SpriteView frame){return frame.pixels||frame.width||frame.height||frame.count;}
bool spritePixels(SpriteView frame,int w,int h,std::string& out){
    if(!frame.valid()||frame.width!=w||frame.height!=h||frame.count!=static_cast<std::size_t>(w*h))return false;
    out.clear();out.reserve(frame.count);
    for(std::size_t i=0;i<frame.count;++i){
        const auto shade=static_cast<unsigned>(frame.pixels[i]);
        if(shade>3&&frame.pixels[i]!=Shade::Transparent)return false;
        out+=frame.pixels[i]==Shade::Transparent?'.':static_cast<char>('0'+shade);
    }
    return true;
}
bool appendCreatureArt(std::string& s,const SessionCreatureArt& art){
    bool opened=false;
    auto pair=[&](const std::array<SpriteView,2>& frames,const char* name,int w,int h){
        if(!present(frames[0])&&!present(frames[1]))return true;
        std::string a,b;
        if(!spritePixels(frames[0],w,h,a)||!spritePixels(frames[1],w,h,b))return false;
        s+=opened?",":",\"art\":{";
        opened=true;quote(s,name);s+=":[";quote(s,a);s+=',';quote(s,b);s+=']';return true;
    };
    if(!pair(art.large,"large",kPokemonWidth,kPokemonHeight)||!pair(art.small,"small",kSmallWidth,kSmallHeight))return false;
    if(opened)s+='}';
    return true;
}
void writeEncounter(std::string& s,const Encounter& e) {
    s+='{';field(s,"species",e.species);s+=',';field(s,"name",e.name);s+=',';field(s,"level",e.level);
    s+=',';field(s,"held_item",e.heldItem);s+=',';field(s,"form",e.form);s+=',';field(s,"gender",e.gender);
    s+=",\"moves\":[";
    for(std::size_t i=0;i<e.moves.size();++i) { if(i)s+=',';s+=std::to_string(e.moves[i]); }
    s+="],\"shiny\":";s+=e.shiny?"true":"false";if(e.fixedFacing) s+=",\"fixed_facing\":true";s+=',';field(s,"minimum_steps",e.minimumSteps);s+=',';field(s,"chance",e.chance);s+='}';
}
}
std::unique_ptr<UiTheme> parseUiTheme(std::string_view json,std::string& error) {
    error.clear();
    const auto fail=[&](const char* why)->std::unique_ptr<UiTheme>{error=why;return {};};
    if(json.empty() || json.size()>kMaxUiThemeBytes)return fail("theme file size outside limit");
    Json root;
    std::uint32_t schema=0;
    if(!Parser(json).parse(root) || root.kind!=Json::Kind::Object || root.obj.size()!=2 ||
       !number(root.at("schema"),schema) || schema!=1)return fail("invalid UI theme schema");
    const auto* icons=root.at("icons");
    if(!icons || icons->kind!=Json::Kind::Object || icons->obj.size()>kUiIconCount)return fail("invalid UI icon table");
    auto theme=std::make_unique<UiTheme>();
    for(const auto& entry:icons->obj){
        std::size_t i=0;
        while(i<kUiIconCount && kUiIconSpecs[i].name!=entry.first)++i;
        if(i==kUiIconCount)return fail("unknown UI icon slot");
        const auto& spec=kUiIconSpecs[i];
        auto& frame=theme->pixels_[i];frame.resize(static_cast<std::size_t>(spec.width*spec.height));
        if(!pixels(&entry.second,frame))return fail("invalid UI icon dimensions or pixels");
    }
    return theme;
}
std::unique_ptr<SoundTheme> parseSoundTheme(std::string_view json,std::string& error) {
    error.clear();
    const auto fail=[&](const char* why)->std::unique_ptr<SoundTheme>{error=why;return {};};
    if(json.empty()||json.size()>kMaxSoundThemeBytes)return fail("sound theme file size outside limit");
    Json root;
    unsigned schema=0;
    std::string format;
    if(!Parser(json).parse(root)||root.kind!=Json::Kind::Object||root.obj.size()!=3||
       !number(root.at("schema"),schema)||schema!=1||
       !label(root.at("format"),format,32)||format!="native-duration-pitch-pairs")
        return fail("invalid sound theme schema");
    const auto* scores=root.at("scores");
    if(!scores||scores->kind!=Json::Kind::Object||scores->obj.size()>kSoundCueCount)
        return fail("invalid sound score table");
    auto theme=std::make_unique<SoundTheme>();
    for(const auto& entry:scores->obj){
        std::size_t i=0;
        while(i<kSoundNames.size()&&kSoundNames[i]!=entry.first)++i;
        if(i==kSoundNames.size())return fail("unknown sound score slot");
        if(entry.second.kind!=Json::Kind::Array||entry.second.arr.size()>240)
            return fail("invalid sound score bytes");
        std::vector<std::uint8_t> bytes(entry.second.arr.size());
        for(std::size_t j=0;j<bytes.size();++j)
            if(!number(&entry.second.arr[j],bytes[j]))return fail("sound score byte outside range");
        if(!decodeNativeScore(bytes,theme->sequences_[i]))return fail("invalid or excessive sound score");
    }
    return theme;
}
std::unique_ptr<WalkSession> parseWalkSession(std::string_view json,std::string& error,bool trustedLocal) {
    error.clear();
    const auto fail=[&](const char* why)->std::unique_ptr<WalkSession>{error=why;return {};};
    if(json.empty() || json.size()>kMaxSessionBytes) return fail("session file size outside limit");
    Json root;
    if(!Parser(json).parse(root) || root.kind!=Json::Kind::Object) return fail("invalid session JSON");
    std::uint32_t schema=0;
    if(!number(root.at("schema"),schema) || schema!=1) return fail("unsupported session schema");
    auto session=std::unique_ptr<WalkSession>(new WalkSession);
    const auto* route=root.at("route");
    const auto* trainer=root.at("trainer");
    if(!label(root.at("catalog"),session->catalog_,80) ||
       !route || route->kind!=Json::Kind::Object || !label(route->at("id"),session->routeId_,80) ||
       !label(route->at("name"),session->routeName_) ||
       !trainer || trainer->kind!=Json::Kind::Object || !label(trainer->at("name"),session->trainer_))
        return fail("invalid route, content namespace or trainer");
    if(const auto* records=trainer->at("records")){
        if(records->kind!=Json::Kind::Array||records->arr.size()>kPeerRecordLimit)return fail("invalid trainer records");
        const auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
        for(const auto& record:records->arr){
            std::string type;std::uint16_t version=0;
            const auto* payload=record.at("hex");
            if(record.kind!=Json::Kind::Object||!label(record.at("type"),type,80)||
               !number(record.at("version"),version)||!version||!payload||payload->kind!=Json::Kind::String||
               payload->str.empty()||payload->str.size()>2*kPeerPayloadLimit||(payload->str.size()&1))
                return fail("invalid trainer record");
            std::vector<std::uint8_t> bytes;
            for(std::size_t n=0;n<payload->str.size();n+=2){
                const int a=nibble(payload->str[n]),b=nibble(payload->str[n+1]);
                if(a<0||b<0)return fail("invalid trainer record bytes");
                bytes.push_back(static_cast<std::uint8_t>(a*16+b));
            }
            if(!session->trainerRecords_.append(type,version,bytes.data(),bytes.size()))return fail("duplicate or oversized trainer record");
        }
    }
    session->speciesNamespace_=session->catalog_;
    if(const auto* ns=root.at("species_namespace"))
        if(!label(ns,session->speciesNamespace_,80)) return fail("invalid species namespace");
    if(const auto* img=route->at("art")) {
        if(!pixels(img,session->routeArt_)) return fail("route art must be 32x24 indexed pixels");
        session->hasRouteArt_=true;
    }
    const auto* itemList=route->at("items");
    if(!itemList || itemList->kind!=Json::Kind::Array || itemList->arr.empty() || itemList->arr.size()>kMaxSessionItems)
        return fail("invalid item table length");
    session->itemCount_=itemList->arr.size();
    for(std::size_t i=0;i<session->itemCount_;++i) {
        const auto& r=itemList->arr[i];auto& it=session->items_[i];
        if(r.kind!=Json::Kind::Object || !number(r.at("id"),it.id) || !it.id ||
           !label(r.at("name"),session->itemNames_[i]) || !number(r.at("minimum_steps"),it.minimumSteps) ||
           !number(r.at("chance"),it.chance,100)) return fail("invalid item rule");
        it.name=session->itemNames_[i];
        for(std::size_t j=0;j<i;++j) if(session->items_[j].id==it.id && session->items_[j].name!=it.name)
            return fail("conflicting item labels");
    }
    const auto& fallback=session->items_[session->itemCount_-1];
    if(fallback.minimumSteps!=0 || fallback.chance!=100) return fail("final item must be guaranteed fallback");
    const auto* entries=root.at("encounters");
    if(!entries || entries->kind!=Json::Kind::Array || entries->arr.size()!=3) return fail("session needs three selected encounters");
    for(std::size_t i=0;i<3;++i) {
        if(!encounter(entries->arr[i],session->encounters_[i],session->encounterNames_[i],true) ||
           !art(entries->arr[i],session->encounterArt_[i])) return fail("invalid encounter or sprite pair");
    }
    if(session->encounters_[2].minimumSteps!=0 || session->encounters_[2].chance!=100)
        return fail("group C must be guaranteed fallback");
    const auto* companion=root.at("companion");
    if(!companion) return fail("companion must be a record or null");
    if(companion->kind!=Json::Kind::Null) {
        if(!encounter(*companion,session->companion_,session->companionName_,false) ||
           !art(*companion,session->companionArt_) || !optionalNumber(*companion,"friendship",session->friendship_)) return fail("invalid companion or sprite pair");
        session->hasCompanion_=true;
    }
    if(const auto* transfer=root.at("transfer")) {
        std::uint32_t version=0;
        WalkTransferBinding binding;
        const auto* preview=root.at("host_preview");
        if(!session->hasCompanion_ || (preview && (preview->kind!=Json::Kind::Boolean || preview->number)) ||
           transfer->kind!=Json::Kind::Object || transfer->obj.size()!=3 ||
           !number(transfer->at("schema"),version) || version!=1 ||
           !hexToken(transfer->at("walk_id"),binding.walkId,32) ||
           !hexToken(transfer->at("departure_sha256"),binding.departureHash,64))
            return fail("invalid activated walk binding");
        session->transfer_=std::move(binding);
    }
    if(const auto* tag=root.at("save_tag")){
        std::uint32_t version=0;
        WalkSaveTag binding;
        if(session->catalog_!="hgss"||tag->kind!=Json::Kind::Object||tag->obj.size()!=3||
           !number(tag->at("schema"),version)||version!=1||
           !hexToken(tag->at("identity"),binding.identity,64)||
           binding.identity.find_first_not_of('0')==std::string::npos||
           !number(tag->at("departure_counter"),binding.departureCounter))
            return fail("invalid save registration tag");
        session->saveTag_=std::move(binding);
    }
    if(const auto* rules=root.at("walk_rules")) {
        std::uint32_t version=0;
        if(!session->transfer_ || rules->kind!=Json::Kind::Object || rules->obj.size()!=2 ||
           !number(rules->at("schema"),version) || version!=1)
            return fail("invalid activated walk rules");
        const auto* noSleep=rules->at("no_sleep");
        if(!noSleep || noSleep->kind!=Json::Kind::Boolean || !noSleep->number)
            return fail("invalid activated no-sleep rule");
        session->noSleep_=true;
    }
    if(const auto* rules=root.at("local_walk_rules")){
        std::uint32_t schema=0;
        if(!trustedLocal||session->transfer_||!session->hasCompanion_||
           rules->kind!=Json::Kind::Object||rules->obj.size()!=4||
           !number(rules->at("schema"),schema)||schema!=1)
            return fail("invalid local walk rules");
        const auto flag=[&](const char* key,bool& out){
            const auto* node=rules->at(key);
            if(!node||node->kind!=Json::Kind::Boolean)return false;
            out=node->number!=0;return true;
        };
        auto& local=session->localRules_;
        if(!flag("no_sleep",local.noSleep)||!flag("uncapped_xp",local.uncappedXp)||
           !flag("walking_friendship",local.walkingFriendship))
            return fail("invalid local enhancement flag");
        session->noSleep_=local.noSleep;
    }
    if(const auto* rules=root.at("empty_walk_rules")){
        std::uint32_t schema=0;
        const auto* noSleep=rules->at("no_sleep");
        if(session->hasCompanion_||session->transfer_||rules->kind!=Json::Kind::Object||
           rules->obj.size()!=2||!number(rules->at("schema"),schema)||schema!=1||
           !noSleep||noSleep->kind!=Json::Kind::Boolean||!noSleep->number)
            return fail("invalid empty walk rules");
        session->noSleep_=true;
    }
    session->document_=std::string(json);
    std::uint64_t h=UINT64_C(14695981039346656037);
    for(unsigned char c:json) h=(h^c)*UINT64_C(1099511628211);
    session->fingerprint_=h?h:1;
    return session;
}
SessionView WalkSession::view() const noexcept {
    auto sprites=demoSprites();
    if(hasRouteArt_) sprites.route=sprite(routeArt_,kRouteWidth,kRouteHeight);
    for(std::size_t f=0;f<2;++f) {
        if(companionArt_.hasLarge) sprites.pokemon[f]=sprite(companionArt_.large[f],kPokemonWidth,kPokemonHeight);
        if(companionArt_.hasSmall) sprites.small[f]=sprite(companionArt_.small[f],kSmallWidth,kSmallHeight);
        else if(companionArt_.hasLarge) sprites.small[f]={}; // downsample the custom large frame
        for(std::size_t i=0;i<3;++i) if(encounterArt_[i].hasSmall)
            sprites.wildSmall[i][f]=sprite(encounterArt_[i].small[f],kSmallWidth,kSmallHeight);
        if(encounterArt_[2].hasLarge) sprites.joiningLarge[f]=sprite(encounterArt_[2].large[f],kPokemonWidth,kPokemonHeight);
    }
    return {sprites,{routeName_,items_.data(),itemCount_},encounters_,trainer_,companion_,hasCompanion_,friendship_,speciesNamespace_,noSleep_,transfer_.has_value()};
}
std::optional<WalkReturnData> parseWalkReturnResult(std::string_view document) {
    Json root;
    unsigned schema=0;
    std::string kind;
    WalkReturnData r;
    if(document.size()>2048||!Parser(document).parse(root)||root.obj.size()!=9||
        !number(root.at("schema"),schema)||schema!=1||!label(root.at("kind"),kind)||kind!="walk_result"||
        !hexToken(root.at("walk_id"),r.walkId,32)||!hexToken(root.at("departure_sha256"),r.departureHash,64)||
        !number(root.at("total_steps"),r.steps,9999999)||!number(root.at("watts"),r.watts,9999))return {};
    auto list=[&](std::string_view key,std::vector<unsigned>& dest,unsigned count,unsigned max){
        auto a=root.at(key);if(!a||a->kind!=Json::Kind::Array||a->arr.size()>count)return false;
        for(const auto& entry:a->arr){unsigned n=0;if(!number(&entry,n,max))return false;dest.push_back(n);}
        return true;
    };
    if(!list("items",r.items,3,65535)||!list("friend_gifts",r.friendGifts,10,65535)||
        !list("captures",r.captures,3,2))return {};
    return r;
}
std::optional<std::string> makeWalkReturnResult(const WalkSession& session,
    const WalkerCheckpoint& checkpoint,std::uint64_t checkpointSessionFingerprint,std::string& error) {
    error.clear();
    if(!session.transfer() || checkpointSessionFingerprint!=session.fingerprint() ||
       !checkpoint.walkingPokemon || checkpoint.companion.generated) {
        error="checkpoint does not belong to an activated outgoing walk"; return std::nullopt;
    }
    // Reuse the same checkpoint validation as restart; validate route item
    // IDs, selected capture indices, counters, and all settled state.
    auto verifier=std::make_unique<WalkerGame>(session.view());
    if(!verifier->restore(checkpoint) || checkpoint.walk.totalSteps>9999999 ||
       checkpoint.walk.watts>9999) {
        error="invalid settled return checkpoint"; return std::nullopt;
    }
    const auto& binding=*session.transfer();
    std::string s="{\"schema\":1,\"kind\":\"walk_result\",";
    field(s,"walk_id",std::string_view(binding.walkId));s+=',';
    field(s,"departure_sha256",std::string_view(binding.departureHash));s+=',';
    field(s,"total_steps",checkpoint.walk.totalSteps);s+=',';
    field(s,"watts",checkpoint.walk.watts);
    const auto appendList=[&](std::string_view name,const auto& values,unsigned empty) {
        s+=',';quote(s,name);s+=":[";
        bool first=true;
        for(auto value:values) if(value!=empty) {
            if(!first) s+=',';
            s+=std::to_string(value);first=false;
        }
        s+=']';
    };
    appendList("items",checkpoint.items,0);
    appendList("captures",checkpoint.captures,kEmptyCapture);
    appendList("friend_gifts",checkpoint.peer.gifts,0);
    s+='}';
    return s;
}
std::string makeSelectedSessionJson(std::string_view catalog,std::string_view routeId,
    std::string_view trainer,const Encounter& companion,std::uint8_t friendship,
    RouteData route,const SessionEncounters& encounters,SpriteView routeArt,const SelectedSessionArt* art) {
    std::string s="{\"schema\":1,";
    field(s,"catalog",catalog);s+=",\"trainer\":{";
    field(s,"name",trainer);s+="},\"route\":{";
    field(s,"id",routeId);s+=',';field(s,"name",route.name);s+=",\"items\":[";
    for(std::size_t i=0;i<route.itemCount;++i) {
        if(i)s+=',';
        const auto& it=route.items[i];s+='{';field(s,"id",it.id);s+=',';field(s,"name",it.name);
        s+=',';field(s,"minimum_steps",it.minimumSteps);s+=',';field(s,"chance",it.chance);s+='}';
    }
    s+="]";
    if(present(routeArt)) {
        std::string pixels;
        if(!spritePixels(routeArt,kRouteWidth,kRouteHeight,pixels))return {};
        s+=',';field(s,"art",std::string_view(pixels));
    }
    s+="},\"encounters\":[";
    for(std::size_t i=0;i<3;++i) {
        if(i)s+=',';
        writeEncounter(s,encounters[i]);
        if(art){s.pop_back();if(!appendCreatureArt(s,art->encounters[i]))return {};s+='}';}
    }
    s+="],\"companion\":";
    writeEncounter(s,companion);s.pop_back();
    if(art&&!appendCreatureArt(s,art->companion))return {};
    s+=',';field(s,"friendship",friendship);s+="}}";
    return s;
}
bool appendWalkSaveTag(std::string& document,const WalkSaveTag& tag){
    if(document.empty()||document.back()!='}'||tag.identity.size()!=64||
       tag.identity.find_first_not_of("0123456789abcdef")!=std::string::npos||
       tag.identity.find_first_not_of('0')==std::string::npos)return false;
    const auto suffix=",\"save_tag\":{\"schema\":1,\"identity\":\""+tag.identity+
        "\",\"departure_counter\":"+std::to_string(tag.departureCounter)+"}";
    if(document.size()+suffix.size()>kMaxSessionBytes)return false;
    document.insert(document.size()-1,suffix);return true;
}
bool appendSessionTrainerRecords(std::string& document,const PeerExtensions& records){
    if(!records.valid())return false;
    if(!records.count)return true;
    // The canonical serializer puts trainer first and route immediately
    // after; do not accept arbitrary JSON text at this write boundary.
    const auto position=document.find("},\"route\":");
    if(position==std::string::npos)return false;
    std::string out=",\"records\":[";
    constexpr char hex[]="0123456789abcdef";
    for(std::size_t i=0;i<records.count;++i){
        const auto item=records.at(i);
        if(i)out+=',';
        out+='{';field(out,"type",item.type);out+=',';field(out,"version",item.version);out+=",\"hex\":\"";
        for(std::size_t n=0;n<item.size;++n){out+=hex[item.bytes[n]>>4];out+=hex[item.bytes[n]&15];}
        out+="\"}";
    }
    out+=']';
    if(document.size()+out.size()>kMaxSessionBytes)return false;
    document.insert(position,out);return true;
}
std::optional<EmptyWalkStart> startEmptyWalk(const WalkSession& completed,
    const WalkerCheckpoint& settled,std::uint64_t completedFingerprint,std::string& error) {
    error.clear();
    // Validate the supplied checkpoint against its actual immutable content
    // before copying any state. Never repurpose a demo or name as authority:
    // the caller separately authenticates and commits the preceding return.
    auto verifier=std::make_unique<WalkerGame>(completed.view());
    if(completedFingerprint!=completed.fingerprint()||!verifier->restore(settled)){error="Invalid completed walk checkpoint.";return {};}
    const auto v=completed.view();
    // Serialize only the data the walker needs for the retained course.
    // A prior outgoing companion, host-preview flag, or transfer token must
    // never be carried forward. Preserve species namespace as well as art.
    if(!v.route.itemCount||!validEncounters(v.encounters)){
        error="Completed session lacks a valid retained route.";return {};
    }
    SelectedSessionArt art{};
    for(std::size_t group=0;group<3;++group){
        art.encounters[group].small=v.sprites.wildSmall[group];
    }
    art.encounters[2].large=v.sprites.joiningLarge;
    auto document=makeSelectedSessionJson(completed.catalog(),completed.routeId(),v.trainerName,
        v.companion, v.friendship,v.route,v.encounters,v.sprites.route,&art);
    if(document.empty()||!appendSessionTrainerRecords(document,completed.trainerRecords())){error="Unable to retain empty route artwork or trainer records.";return {};}
    const auto pos=document.rfind(",\"companion\":");
    if(pos==std::string::npos){error="Unable to retain empty route.";return {};}
    document.resize(pos);
    document+=",\"companion\":null,";
    field(document,"species_namespace",completed.speciesNamespace());
    if(v.noSleep)document+=",\"empty_walk_rules\":{\"schema\":1,\"no_sleep\":true}";
    document+='}';
    if(completed.saveTag()&&!appendWalkSaveTag(document,*completed.saveTag())){
        error="Unable to retain save registration tag.";return {};
    }
    auto empty=parseWalkSession(document,error);
    if(!empty)return {};
    WalkerCheckpoint next{};
    next.walk=settled.walk;
    // The previous totals were credited by the host already. Calendar
    // history survives; a new reward interval must never include them.
    next.walk.totalSteps=0;
    next.walk.watts=0;
    next.walk.elapsedHours=0;
    next.walk.hourlySteps=0;
    next.rng=settled.rng;
    next.settings=settled.settings;
    next.walkingPokemon=false;
    next.companion.lastSecond=settled.companion.lastSecond;
    next.peer=settled.peer;
    next.peer.gifts={};
    next.peer.history={}; // already transferred; retain the daily peer replay guard
    auto check=std::make_unique<WalkerGame>(empty->view());
    if(!check->restore(next)){error="Invalid empty walk checkpoint.";return {};}
    return EmptyWalkStart{std::move(empty),std::move(next)};
}
std::optional<EmptyWalkReturnData> emptyWalkReturnData(const WalkSession& session,
    const WalkerCheckpoint& checkpoint,std::uint64_t fingerprint,std::string& error){
    error.clear();
    if(session.transfer()||session.view().walkingPokemon||fingerprint!=session.fingerprint()||
        (checkpoint.walkingPokemon!=checkpoint.companion.generated)){
        error="Checkpoint does not belong to a retained empty route.";return {};
    }
    auto verifier=std::make_unique<WalkerGame>(session.view());
    if(!verifier->restore(checkpoint)||checkpoint.walk.totalSteps>9999999||checkpoint.walk.watts>9999){
        error="Invalid empty stroll checkpoint.";return {};
    }
    EmptyWalkReturnData data{};
    data.steps=checkpoint.walk.totalSteps;data.watts=checkpoint.walk.watts;
    data.joined=checkpoint.companion.generated;
    for(auto i:checkpoint.items)if(i)data.items.push_back(i);
    for(auto i:checkpoint.peer.gifts)if(i)data.friendGifts.push_back(i);
    for(auto i:checkpoint.captures)if(i!=kEmptyCapture)data.captures.push_back(i);
    if(!data.joined&&(!data.captures.empty()||!data.friendGifts.empty())){
        error="Empty stroll has rewards that require a companion.";return {};
    }
    return data;
}
std::string makeDemoSessionJson(std::string_view catalog,std::string_view routeId,
    RouteData route,const SessionEncounters& encounters,SpriteView routeArt) {
    // Keep existing demo document byte-identical for legacy fingerprint caches.
    Encounter companion{1,"DEMO POKEMON",5};
    auto s=makeSelectedSessionJson(catalog,routeId,"DEMO",companion,70,route,encounters,routeArt);
    if(s.empty())return {};
    auto pos=s.rfind(",\"companion\":");
    s.resize(pos);
    s+=",\"companion\":{\"species\":1,\"name\":\"DEMO POKEMON\",\"level\":5}}";
    return s;
}
}
