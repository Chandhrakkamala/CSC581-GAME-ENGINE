#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <typeindex>
#include <utility>
#include <vector>

namespace engine::object {
using ObjectId = std::uint64_t;

// Single-owner property stores. view() returns IDs, not pointers that survive
// removal. IDs are never reused within a scene, including after deletion.
class Scene {
    struct StoreBase {
        virtual ~StoreBase() = default;
        virtual void erase(ObjectId id) = 0;
    };
    template<class T> struct Store final : StoreBase {
        std::map<ObjectId, T> values;
        void erase(ObjectId id) override { values.erase(id); }
    };
    template<class T> Store<T>* store() {
        auto it = stores_.find(std::type_index(typeid(T)));
        return it == stores_.end() ? nullptr : static_cast<Store<T>*>(it->second.get());
    }
    template<class T> const Store<T>* store() const {
        auto it = stores_.find(std::type_index(typeid(T)));
        return it == stores_.end() ? nullptr : static_cast<const Store<T>*>(it->second.get());
    }
public:
    Scene() = default;
    Scene(Scene&&) = default;
    Scene& operator=(Scene&&) = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    ObjectId create(ObjectId id) {
        if (id == 0 || used_.count(id)) throw std::invalid_argument("Object ID is zero or already used");
        used_.insert(id);
        alive_.insert(id);
        return id;
    }
    // NEW (Milestone 4, replay): bring back an object with its ORIGINAL id,
    // e.g. an enemy that was killed after a snapshot was taken. create() cannot
    // do this because IDs are never reused. Components must be set again.
    ObjectId recreate(ObjectId id) {
        if (id == 0) throw std::invalid_argument("Object ID is zero");
        used_.insert(id);
        alive_.insert(id);
        pending_.erase(id);
        return id;
    }
    bool contains(ObjectId id) const { return alive_.count(id) != 0; }
    bool wasUsed(ObjectId id) const { return used_.count(id) != 0; }
    std::size_t size() const { return alive_.size(); }
    template<class T> T& set(ObjectId id, T value) {
        if (!contains(id)) throw std::out_of_range("Component owner does not exist");
        auto* typed = store<T>();
        if (!typed) {
            auto valueStore = std::make_unique<Store<T>>();
            typed = valueStore.get();
            stores_.emplace(std::type_index(typeid(T)), std::move(valueStore));
        }
        return typed->values.insert_or_assign(id, std::move(value)).first->second;
    }
    template<class T, class... Args> T& emplace(ObjectId id, Args&&... args) {
        if (find<T>(id)) throw std::invalid_argument("Component already exists");
        return set<T>(id, T{std::forward<Args>(args)...});
    }
    template<class T> T* find(ObjectId id) {
        auto* typed = store<T>();
        if (!typed) return nullptr;
        auto it = typed->values.find(id);
        return it == typed->values.end() ? nullptr : &it->second;
    }
    template<class T> const T* find(ObjectId id) const {
        const auto* typed = store<T>();
        if (!typed) return nullptr;
        auto it = typed->values.find(id);
        return it == typed->values.end() ? nullptr : &it->second;
    }
    template<class T> T& get(ObjectId id) {
        auto* value = find<T>(id);
        if (!value) throw std::out_of_range("Required component is absent");
        return *value;
    }
    template<class T> const T& get(ObjectId id) const {
        const auto* value = find<T>(id);
        if (!value) throw std::out_of_range("Required component is absent");
        return *value;
    }
    template<class... Ts> std::vector<ObjectId> view() const {
        std::vector<ObjectId> ids;
        for (auto id : alive_) if ((... && (find<Ts>(id) != nullptr))) ids.push_back(id);
        return ids;
    }
    void remove(ObjectId id) { if (contains(id)) pending_.insert(id); }
    void flushRemovals() {
        for (auto id : pending_) {
            for (auto& entry : stores_) entry.second->erase(id);
            alive_.erase(id);
        }
        pending_.clear();
    }
private:
    std::set<ObjectId> alive_, used_, pending_;
    std::map<std::type_index, std::unique_ptr<StoreBase>> stores_;
};
}
