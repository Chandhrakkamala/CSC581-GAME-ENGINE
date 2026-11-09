#include "engine/event/SceneState.hpp"

#include <charconv>
#include <map>
#include <sstream>
#include <stdexcept>

namespace engine::event {
namespace {

template<class T> std::string num(T value) {
    char buffer[64];
    return std::string(buffer, std::to_chars(buffer, buffer + sizeof buffer, value).ptr);
}
template<class T> T read(const std::string& text) {
    T value{};
    const auto* end = text.data() + text.size();
    const auto r = std::from_chars(text.data(), end, value);
    if (text.empty() || r.ec != std::errc() || r.ptr != end) throw std::invalid_argument("Bad snapshot number: " + text);
    return value;
}
std::vector<std::string> split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string t; in >> t;) out.push_back(t);
    return out;
}
std::string transformText(const object::Transform& t) {
    return num(t.x) + " " + num(t.y) + " " + num(t.width) + " " + num(t.height);
}
object::Transform transformFrom(const std::vector<std::string>& t, std::size_t at) {
    if (t.size() < at + 4) throw std::invalid_argument("Short transform in snapshot");
    return {read<float>(t[at]), read<float>(t[at + 1]), read<float>(t[at + 2]), read<float>(t[at + 3])};
}

} // namespace

std::vector<std::string> SceneStateProvider::capture() {
    std::vector<std::string> lines;
    for (const auto id : scene_.view<>()) {  // ascending id: the same order every time
        lines.push_back("O " + num(id));
        if (const auto* v = scene_.find<object::Transform>(id)) lines.push_back("T " + transformText(*v));
        if (const auto* v = scene_.find<object::Body>(id))
            lines.push_back("B " + num(v->velocityX) + " " + num(v->velocityY) + " " + (v->gravity ? "1" : "0"));
        if (const auto* v = scene_.find<object::Renderable>(id))
            lines.push_back("R " + num<int>(v->color.r) + " " + num<int>(v->color.g) + " " +
                            num<int>(v->color.b) + " " + num<int>(v->color.a) + " " + (v->visible ? "1" : "0"));
        if (const auto* v = scene_.find<object::Collider>(id)) lines.push_back(std::string("C ") + (v->trigger ? "1" : "0"));
        if (const auto* v = scene_.find<object::NetworkIdentity>(id)) lines.push_back("N " + num(v->owner));
        if (const auto* v = scene_.find<object::MovementPath>(id))
            lines.push_back("M " + num(v->startX) + " " + num(v->startY) + " " + num(v->endX) + " " +
                            num(v->endY) + " " + num(v->periodUs));
        if (const auto* v = scene_.find<object::PreviousTransform>(id)) lines.push_back("P " + transformText(v->value));
    }
    return lines;
}

void SceneStateProvider::restore(const std::vector<std::string>& lines) {
    // Validate the line structure first; values are converted as they are applied.
    struct Parsed {
        std::map<char, std::vector<std::string>> parts;
    };
    std::map<object::ObjectId, Parsed> wanted;
    object::ObjectId current = 0;
    for (const auto& line : lines) {
        const auto t = split(line);
        if (t.empty() || t[0].size() != 1) throw std::invalid_argument("Bad snapshot line: " + line);
        if (t[0][0] == 'O') {
            if (t.size() != 2) throw std::invalid_argument("Bad object line: " + line);
            current = read<object::ObjectId>(t[1]);
            wanted[current];
        } else {
            if (current == 0) throw std::invalid_argument("Component before object: " + line);
            wanted[current].parts[t[0][0]] = std::vector<std::string>(t.begin() + 1, t.end());
        }
    }

    for (const auto id : scene_.view<>()) if (!wanted.count(id)) scene_.remove(id);
    scene_.flushRemovals();

    for (const auto& [id, parsed] : wanted) {
        if (!scene_.contains(id)) scene_.recreate(id);
        for (const auto& [tag, v] : parsed.parts) {
            switch (tag) {
                case 'T': scene_.set(id, transformFrom(v, 0)); break;
                case 'B': scene_.set(id, object::Body{read<float>(v.at(0)), read<float>(v.at(1)), v.at(2) == "1"}); break;
                case 'R': {
                    object::Renderable r;
                    r.color = SDL_Color{static_cast<Uint8>(read<int>(v.at(0))), static_cast<Uint8>(read<int>(v.at(1))),
                                        static_cast<Uint8>(read<int>(v.at(2))), static_cast<Uint8>(read<int>(v.at(3)))};
                    r.visible = v.at(4) == "1";
                    scene_.set(id, r);
                    break;
                }
                case 'C': scene_.set(id, object::Collider{v.at(0) == "1"}); break;
                case 'N': scene_.set(id, object::NetworkIdentity{read<std::uint32_t>(v.at(0))}); break;
                case 'M': {
                    object::MovementPath m;
                    m.startX = read<float>(v.at(0)); m.startY = read<float>(v.at(1));
                    m.endX = read<float>(v.at(2)); m.endY = read<float>(v.at(3));
                    m.periodUs = read<std::int64_t>(v.at(4));
                    scene_.set(id, m);
                    break;
                }
                case 'P': scene_.set(id, object::PreviousTransform{transformFrom(v, 0)}); break;
                default: throw std::invalid_argument(std::string("Unknown component tag ") + tag);
            }
        }
    }
}

} // namespace engine::event
