#include "engine/net/WireCodec.hpp"
#include "engine/net/Protocol.hpp"
#include "engine/net/SceneReplication.hpp"
#include "ZmqHelpers.hpp"
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace engine::net;
using namespace engine::object;
using Clock=std::chrono::steady_clock;
namespace {
double micros(Clock::time_point start) { return std::chrono::duration<double,std::micro>(Clock::now()-start).count(); }
struct Options { bool client=false; int port=34000,clients=4,statics=100,movers=100,iterations=1000,warmup=50,index=0; WireFormat format=WireFormat::Text; };
Options options(int argc,char** argv) {
    Options o;
    for(int i=1;i<argc;++i) {
        std::string flag=argv[i];
        if(flag=="--client") { o.client=true; continue; }
        if(i+1==argc) throw std::invalid_argument("Missing argument value");
        std::string value=argv[++i];
        if(flag=="--format") { auto f=parseFormat(value); if(!f) throw std::invalid_argument("Unknown format"); o.format=*f; }
        else if(flag=="--port") o.port=std::stoi(value);
        else if(flag=="--clients") o.clients=std::stoi(value);
        else if(flag=="--static") o.statics=std::stoi(value);
        else if(flag=="--moving") o.movers=std::stoi(value);
        else if(flag=="--iterations") o.iterations=std::stoi(value);
        else if(flag=="--warmup") o.warmup=std::stoi(value);
        else if(flag=="--index") o.index=std::stoi(value);
        else throw std::invalid_argument("Unknown option");
    }
    if(o.clients<1||o.clients>32||o.statics<0||o.movers<1||o.statics+o.movers+o.clients>10000||
       o.iterations<1||o.warmup<0||o.port<1024||o.port+o.clients>65535||o.index<0||o.index>=o.clients)
        throw std::invalid_argument("Invalid benchmark condition");
    return o;
}
std::string digest(const Scene& s) {
    // State-derived checksum, independent of encoding and packet bytes.
    long double sum=0;
    for(auto id:s.view<Transform>()) { const auto& t=s.get<Transform>(id); sum+=id*0.125L+t.x*3.0L+t.y*7.0L+t.width+t.height; }
    std::ostringstream out; out<<std::fixed<<std::setprecision(4)<<sum; return out.str();
}
void send(zmq::socket_t& socket,const std::string& bytes) {
    if(!detail::sendText(socket,bytes)) throw std::runtime_error("Send failed");
}
std::string receive(zmq::socket_t& socket) {
    auto bytes=detail::recvText(socket,10000);
    if(!bytes) throw std::runtime_error("Benchmark receive timeout");
    return *bytes;
}
void worker(const Options& o) {
    zmq::context_t context(1); auto socket=detail::makeSocket(context,zmq::socket_type::req);
    socket.set(zmq::sockopt::sndtimeo,10000);
    socket.connect(endpoint("127.0.0.1",o.port+o.index)); send(socket,"READY");
    Scene scene;
    std::int64_t previous=-1;
    std::size_t expectedCount=0;
    for(;;) {
        auto bytes=receive(socket);
        if(bytes=="DONE") return;
        auto message=decodeWire(bytes);
        if(!message) throw std::runtime_error("Worker could not decode snapshot");
        const auto seq=message->fieldInt(0,-2);
        if(seq!=previous+1) throw std::runtime_error("Missing or reordered benchmark iteration");
        previous=seq;
        if(seq==0) expectedCount=message->entities.size();
        for(const auto& e:message->entities) applyReplica(scene,e);
        if(scene.size()!=expectedCount) throw std::runtime_error("Worker scene membership differs");
        send(socket,"ACK "+std::to_string(seq)+" "+digest(scene));
    }
}
void server(const Options& o) {
    zmq::context_t context(1);
    std::vector<zmq::socket_t> sockets;
    for(int i=0;i<o.clients;++i) {
        sockets.push_back(detail::makeSocket(context,zmq::socket_type::rep));
        sockets.back().set(zmq::sockopt::sndtimeo,10000);
        sockets.back().bind(endpoint("127.0.0.1",o.port+i));
    }
    for(auto& socket:sockets) if(receive(socket)!="READY") throw std::runtime_error("Worker readiness failed");
    Scene scene;
    Message manifest{"MANIFEST",{"0"},{},{}};
    for(int i=0;i<o.statics+o.movers+o.clients;++i) {
        EntityState e;
        if(i<o.statics) { e.id=0x40000000U+i; e.kind=EntityKind::Object; }
        else if(i<o.statics+o.movers) { e.id=0x80000000U+i-o.statics; e.kind=EntityKind::Platform; }
        else { e.id=i-o.statics-o.movers+1; e.kind=EntityKind::Player; }
        e.x=static_cast<float>(i*17%3800); e.y=static_cast<float>(i*31%1000); e.width=120; e.height=30;
        applyReplica(scene,e); manifest.entities.push_back(e);
        if(e.kind==EntityKind::Platform) scene.set(e.id,MovementPath{e.x,e.y,e.x+300,e.y+100,4'000'000});
    }
    const auto setupStart=Clock::now();
    auto initial=encodeWire(manifest,o.format);
    for(auto& socket:sockets) send(socket,initial);
    auto verify=[&](std::int64_t seq) {
        const auto expected="ACK "+std::to_string(seq)+" "+digest(scene);
        for(auto& socket:sockets) if(receive(socket)!=expected) throw std::runtime_error("Applied state checksum or sequence mismatch");
    };
    verify(0);
    const double setupUs=micros(setupStart);
    double sceneUs=0,encodeUs=0,transportUs=0,elapsedMs=0;
    std::uint64_t payloadBytes=0;
    Clock::time_point measuredStart;
    const int total=o.warmup+o.iterations;
    for(int seq=1;seq<=total;++seq) {
        const bool measured=seq>o.warmup;
        if(seq==o.warmup+1) measuredStart=Clock::now();
        auto start=Clock::now();
        Message snapshot{"WORLD",{std::to_string(seq)},{},{}};
        for(auto id:scene.view<Replica,Transform>()) {
            const auto kind=scene.get<Replica>(id).kind;
            if(kind==EntityKind::Object) continue;
            auto& t=scene.get<Transform>(id);
            if(auto* path=scene.find<MovementPath>(id)) t=path->at(static_cast<std::int64_t>(seq)*16667,t.width,t.height);
            else t.x=static_cast<float>((seq+id*20)%3800);
            snapshot.entities.push_back(captureReplica(scene,id));
        }
        const double simulation=micros(start);
        start=Clock::now(); auto bytes=encodeWire(snapshot,o.format); const double encoding=micros(start);
        start=Clock::now(); for(auto& socket:sockets) send(socket,bytes); verify(seq); const double exchange=micros(start);
        if(measured) { sceneUs+=simulation; encodeUs+=encoding; transportUs+=exchange; payloadBytes+=bytes.size()*o.clients; }
    }
    elapsedMs=micros(measuredStart)/1000;
    for(auto& socket:sockets) send(socket,"DONE");
    std::cout<<std::setprecision(12)<<"{\"format\":\""<<formatName(o.format)<<"\",\"clients\":"<<o.clients
        <<",\"static\":"<<o.statics<<",\"moving\":"<<o.movers<<",\"iterations\":"<<o.iterations
        <<",\"warmup\":"<<o.warmup<<",\"elapsed_ms\":"<<elapsedMs<<",\"setup_ms\":"<<setupUs/1000
        <<",\"scene_ms\":"<<sceneUs/1000<<",\"encode_ms\":"<<encodeUs/1000<<",\"exchange_ms\":"<<transportUs/1000
        <<",\"payload_bytes\":"<<payloadBytes<<",\"applied_updates\":"<<o.iterations*o.clients
        <<",\"errors\":0,\"final_state_verified\":true,\"build\":\""<<M3_BUILD_TYPE<<"\"}\n";
}
}
int main(int argc,char** argv) {
    try { auto o=options(argc,argv); if(o.client) worker(o); else server(o); return 0; }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
