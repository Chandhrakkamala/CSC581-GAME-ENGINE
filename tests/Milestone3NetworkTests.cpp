#include "engine/net/GameServer.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/net/SceneReplication.hpp"
#include "engine/net/WireCodec.hpp"
#include <zmq.hpp>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <thread>

using namespace engine::net;
using namespace std::chrono_literals;
namespace {
void check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
template<class F> bool wait(F condition,std::chrono::milliseconds timeout=5000ms) {
    auto end=std::chrono::steady_clock::now()+timeout;
    do { if (condition()) return true; std::this_thread::sleep_for(3ms); } while(std::chrono::steady_clock::now()<end);
    return condition();
}
void codecContract() {
    const std::string literal="WORLD 123 7 cs\nE 3 0 120.5 -4.25 40 56 300 -720.125 4ae1ffff facing=1";
    auto m=decodeWire(literal);
    check(m&&m->entities.size()==1&&m->entities[0].x==120.5f&&m->entities[0].velocityY==-720.125f,"independent text example");
    auto binary=encodeWire(*m,WireFormat::Binary);
    check(binary.rfind("WORLD",0)==0,"binary preserves subscription topic");
    auto decoded=decodeWire(binary);
    check(decoded&&decoded->entities[0].rgba==0x4AE1FFFF&&decoded->entities[0].extra=="facing=1","binary semantic example");
    Message empty{"WORLD",{}, {},{}};
    std::string expected("WORLD\0M3B\1",10); expected.append(12,'\0');
    check(encodeWire(empty,WireFormat::Binary)==expected,"independent binary framing fixture");
    for (std::size_t n=6;n<binary.size();++n) check(!decodeWire(binary.substr(0,n)),"truncated binary rejected");
    auto bad=binary; bad[9]=2; check(!decodeWire(bad),"unknown binary version rejected");
    check(!decodeWire(literal+"\nE 3 0 0 0 1 1 0 0 ffffffff"),"duplicate identity rejected");
    check(!decodeWire("WORLD 1 2 cs\nE 1 0 nan 0 1 1 0 0 ffffffff"),"nonfinite transform rejected");
}
struct RunningServer {
    GameServer server;
    std::exception_ptr failure;
    std::thread thread;
    RunningServer(WireFormat format,int base,int delay=0):server([&] {
        ServerConfig c; c.format=format; c.bindAddress="127.0.0.1"; c.verbose=false;
        c.ports={base,base+1,base+100,base+200,base+300}; c.levelVersion="test-m3";
        c.clientTimeoutMs=500; c.replyDelayMs=delay;
        c.platforms={{0x80000001U,0,100,600,100,100,20,4'000'000,0xFFFFFFFF}};
        return c;
    }()) {
        server.scene().create(0x200000001ULL); // actual non-rendered level object
        server.scene().set(0x200000001ULL,engine::object::Transform{0,0,10,10});
        server.scene().create(1); // Level definitions may occupy a low network ID.
        server.scene().set(1,engine::object::Transform{20,0,10,10});
        thread=std::thread([&]{ try { server.run(); } catch (...) { failure=std::current_exception(); } });
    }
    ~RunningServer() { server.stop(); thread.join(); }
};
struct Client {
    engine::time::Timeline real{engine::time::systemClock()};
    engine::time::Timeline game{real,engine::time::kGameTicAtNormalSpeed};
    std::unique_ptr<NetworkSession> session;
    Client(WireFormat format,int base) {
        SessionConfig c; c.format=format; c.bindAddress="127.0.0.1"; c.levelVersion="test-m3";
        c.ports={base,base+1,base+100,base+200,base+300};
        session=makeClientSession(c); session->start(game);
    }
    ~Client() { session->stop(); }
    void move(float x) { EntityState e; e.x=x; e.y=300; e.width=48; e.height=64; session->setLocalState(e); session->sendNow(); }
    std::size_t players() { std::size_t n=0; for(const auto& e:session->remoteEntities()) if(e.kind==EntityKind::Player) ++n; return n; }
};
void replication(WireFormat format,int base) {
    RunningServer run(format,base);
    std::vector<std::unique_ptr<Client>> clients;
    for (int i=0;i<5;++i) { clients.push_back(std::make_unique<Client>(format,base)); clients.back()->move(100.0f*i); }
    check(wait([&] { for(const auto& c:clients) if(c->players()!=4) return false; return true; }),"five distinct clients reconstruct scene");
    for (const auto& client : clients) check(client->session->localId()!=1,"player allocation preserves level identity");
    const auto moved=clients[0]->session->localId();
    const auto propagationStart=std::chrono::steady_clock::now();
    clients[0]->move(777);
    check(wait([&] {
        for(std::size_t i=1;i<clients.size();++i) {
            bool found=false; for(const auto& e:clients[i]->session->remoteEntities()) if(e.id==moved&&e.x==777) found=true;
            if(!found) return false;
        }
        return true;
    }),"movement reaches all other clients");
    std::cout << formatName(format) << " movement observed by four peers in "
              << std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-propagationStart).count()
              << " ms (localhost, polled every 3 ms)\n";
    clients.pop_back();
    check(wait([&] { return clients[0]->players()==3&&run.server.clientCount()==4; }),"clean departure removes player");
    // A raw process-equivalent endpoint vanishes without BYE or heartbeats.
    zmq::context_t context(1); zmq::socket_t join(context,zmq::socket_type::req);
    join.set(zmq::sockopt::rcvtimeo,2000); join.set(zmq::sockopt::linger,0);
    join.connect(endpoint("127.0.0.1",base));
    auto request=encode(Message{"JOIN",{"localhost",formatName(format),"test-m3"},{},{}});
    join.send(zmq::buffer(request)); zmq::message_t reply;
    check(join.recv(reply).has_value(),"abrupt endpoint joins");
    auto welcome=decodeWire(reply.to_string()); check(welcome&&welcome->type=="WELCOME","join returns welcome");
    const auto id=welcome->fieldInt(0); const auto port=welcome->fieldInt(1);
    {
        zmq::socket_t channel(context,zmq::socket_type::req);
        channel.set(zmq::sockopt::linger,0); channel.set(zmq::sockopt::rcvtimeo,2000);
        channel.connect(endpoint("127.0.0.1",static_cast<int>(port)));
        EntityState e; e.id=static_cast<uint32_t>(id); e.width=40; e.height=50;
        auto packet=encodeWire(Message{"STATE",{std::to_string(id),"1","0"},{e},{}},format);
        channel.send(zmq::buffer(packet)); check(channel.recv(reply).has_value(),"abrupt endpoint state accepted");
        check(wait([&] { return clients[0]->players()==4; }),"abrupt endpoint visible before loss");
    }
    check(wait([&] { return clients[0]->players()==3&&run.server.clientCount()==4; }),"timeout removes vanished endpoint");
    clients[1]->move(888);
    check(wait([&] { for(const auto& e:clients[0]->session->remoteEntities()) if(e.x==888) return true; return false; }),"survivors continue after timeout");
}
void receiveWhileAwaitingReply() {
    RunningServer run(WireFormat::Text,32600,200);
    Client client(WireFormat::Text,32600); client.move(100);
    check(wait([&]{return !client.session->remoteEntities().empty();}),"snapshot starts");
    float last=-1; int changes=0;
    const auto end=std::chrono::steady_clock::now()+300ms;
    while(std::chrono::steady_clock::now()<end) {
        for(const auto& e:client.session->remoteEntities()) if(e.kind==EntityKind::Platform&&e.x!=last) { last=e.x; ++changes; }
        std::this_thread::sleep_for(2ms);
    }
    check(changes>=6,"snapshot reception continues during delayed request acknowledgments");
}
}
int main() {
    try { codecContract(); replication(WireFormat::Text,31400); replication(WireFormat::Binary,31800); receiveWhileAwaitingReply();
        std::cout<<"Both codecs, five clients, propagation, clean/timeout removal and concurrent receive passed\n"; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
