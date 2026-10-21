#pragma once
#include "engine/net/Message.hpp"
#include "engine/object/Components.hpp"

namespace engine::net {
struct Replica { EntityKind kind; std::string extra; };
inline void applyReplica(object::Scene& scene,const EntityState& e) {
    if (!scene.contains(e.id)) scene.create(e.id);
    scene.set(e.id,object::Transform{e.x,e.y,e.width,e.height});
    scene.set(e.id,object::Body{e.velocityX,e.velocityY,false});
    scene.set(e.id,object::Renderable{unpackColor(e.rgba)});
    scene.set(e.id,object::NetworkIdentity{e.kind==EntityKind::Player?e.id:0});
    scene.set(e.id,Replica{e.kind,e.extra});
}
inline EntityState captureReplica(const object::Scene& scene,object::ObjectId id) {
    const auto& t=scene.get<object::Transform>(id);
    const auto& replica=scene.get<Replica>(id);
    EntityState e; e.id=static_cast<uint32_t>(id); e.kind=replica.kind; e.extra=replica.extra;
    e.x=t.x; e.y=t.y; e.width=t.width; e.height=t.height;
    if (const auto* body=scene.find<object::Body>(id)) { e.velocityX=body->velocityX; e.velocityY=body->velocityY; }
    if (const auto* visual=scene.find<object::Renderable>(id)) e.rgba=packColor(visual->color);
    return e;
}
}
