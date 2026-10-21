#include "engine/net/WireCodec.hpp"
#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <stdexcept>

namespace engine::net {
namespace {
constexpr std::size_t maxFrame=16*1024*1024, maxString=65536, maxItems=10000;
bool valid(const Message& m) {
    if (m.type.empty() || m.type.size()>32 || m.type.find_first_of(" \n\r\0",0,4)!=std::string::npos ||
        m.fields.size()>64 || m.entities.size()>maxItems || m.peers.size()>maxItems) return false;
    std::set<uint32_t> ids;
    std::size_t budget=m.type.size()+64;
    for (const auto& f:m.fields) {
        if (f.size()>maxString || f.find_first_of(" \n\r\t\0",0,5)!=std::string::npos) return false;
        budget+=f.size()+4;
    }
    for (const auto& e:m.entities) {
        if (!ids.insert(e.id).second || static_cast<unsigned>(e.kind)>2 || e.extra.size()>maxString ||
            e.extra.find_first_of("\n\r\0",0,3)!=std::string::npos || e.width<0 || e.height<0) return false;
        budget+=e.extra.size()+40;
        if (budget>maxFrame) return false;
        for (float f:{e.x,e.y,e.width,e.height,e.velocityX,e.velocityY}) if (!std::isfinite(f)) return false;
    }
    ids.clear();
    for (const auto& p:m.peers) {
        if (!ids.insert(p.id).second || p.host.size()>maxString || p.host.find_first_of(" \r\n\0",0,4)!=std::string::npos ||
            p.peerPort<0 || p.peerPort>65535 || p.timePort<0 || p.timePort>65535) return false;
        budget+=p.host.size()+16;
        if(budget>maxFrame) return false;
    }
    return true;
}
void u32(std::string& out,uint32_t value) { for (int i=0;i<4;++i) out.push_back(static_cast<char>((value>>(i*8))&255)); }
void str(std::string& out,const std::string& value) { u32(out,static_cast<uint32_t>(value.size())); out+=value; }
void flt(std::string& out,float value) {
    static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559,"Wire floats require IEEE binary32");
    uint32_t bits; std::memcpy(&bits,&value,4); u32(out,bits);
}
struct Reader {
    const std::string& in; std::size_t pos;
    uint32_t integer() {
        if (in.size()-pos<4) throw std::out_of_range("Truncated integer");
        uint32_t result=0;
        for (int i=0;i<4;++i) result|=static_cast<uint32_t>(static_cast<unsigned char>(in[pos++]))<<(i*8);
        return result;
    }
    std::string string() {
        auto n=integer();
        if (n>maxString || n>in.size()-pos) throw std::out_of_range("Invalid string length");
        auto result=in.substr(pos,n); pos+=n; return result;
    }
    float real() { auto bits=integer(); float value; std::memcpy(&value,&bits,4); return value; }
    uint32_t count(uint32_t limit) { auto n=integer(); if (n>limit) throw std::out_of_range("Invalid item count"); return n; }
};
}
const char* formatName(WireFormat f) { return f==WireFormat::Binary?"binary":"text"; }
std::optional<WireFormat> parseFormat(const std::string& name) {
    if (name=="text") return WireFormat::Text;
    if (name=="binary") return WireFormat::Binary;
    return std::nullopt;
}
std::string encodeWire(const Message& m,WireFormat format) {
    if (!valid(m)) throw std::invalid_argument("Invalid network record");
    if (format==WireFormat::Text) {
        auto out=encode(m);
        if (out.size()>maxFrame) throw std::length_error("Frame too large");
        return out;
    }
    // ASCII topic, NUL, magic/version, then explicitly little-endian fields.
    std::string out=m.type; out.push_back('\0'); out.append("M3B\1",4);
    u32(out,static_cast<uint32_t>(m.fields.size()));
    for (const auto& f:m.fields) str(out,f);
    u32(out,static_cast<uint32_t>(m.entities.size()));
    for (const auto& e:m.entities) {
        u32(out,e.id); u32(out,static_cast<uint32_t>(e.kind));
        for (float f:{e.x,e.y,e.width,e.height,e.velocityX,e.velocityY}) flt(out,f);
        u32(out,e.rgba); str(out,e.extra);
    }
    u32(out,static_cast<uint32_t>(m.peers.size()));
    for (const auto& p:m.peers) { u32(out,p.id); str(out,p.host); u32(out,p.peerPort); u32(out,p.timePort); }
    if (out.size()>maxFrame) throw std::length_error("Frame too large");
    return out;
}
std::optional<Message> decodeWire(const std::string& bytes) {
    if (bytes.size()>maxFrame) return std::nullopt;
    const auto marker=bytes.find('\0');
    if (marker==std::string::npos) {
        auto result=decode(bytes);
        return result && valid(*result)?result:std::nullopt;
    }
    if (marker==0 || marker>32 || bytes.size()-marker<5 || bytes.compare(marker+1,4,std::string("M3B\1",4))!=0) return std::nullopt;
    try {
        Message m; m.type=bytes.substr(0,marker);
        Reader r{bytes,marker+5};
        auto n=r.count(64); for (uint32_t i=0;i<n;++i) m.fields.push_back(r.string());
        n=r.count(maxItems);
        for (uint32_t i=0;i<n;++i) {
            EntityState e; e.id=r.integer(); auto kind=r.integer(); if (kind>2) return std::nullopt;
            e.kind=static_cast<EntityKind>(kind);
            e.x=r.real(); e.y=r.real(); e.width=r.real(); e.height=r.real();
            e.velocityX=r.real(); e.velocityY=r.real(); e.rgba=r.integer(); e.extra=r.string();
            m.entities.push_back(std::move(e));
        }
        n=r.count(maxItems);
        for (uint32_t i=0;i<n;++i) {
            PeerInfo p; p.id=r.integer(); p.host=r.string();
            const auto peer=r.integer(), time=r.integer(); if (peer>65535 || time>65535) return std::nullopt;
            p.peerPort=peer; p.timePort=time; m.peers.push_back(std::move(p));
        }
        if (r.pos!=bytes.size() || !valid(m)) return std::nullopt;
        return m;
    } catch (const std::out_of_range&) { return std::nullopt; }
}
}
