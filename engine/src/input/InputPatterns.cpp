#include "engine/input/InputPatterns.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace engine::input {

// ---- bindings ------------------------------------------------------------------

void InputPatternSystem::bindTap(SDL_Scancode key, std::string action) {
    if (action.empty()) throw std::invalid_argument("Tap action must be named");
    taps_[key] = std::move(action);
}

void InputPatternSystem::bindChord(ChordBinding chord) {
    std::set<SDL_Scancode> distinct(chord.keys.begin(), chord.keys.end());
    if (distinct.size() < 2 || distinct.size() != chord.keys.size()) {
        throw std::invalid_argument("A chord needs two or more distinct keys");
    }
    if (chord.action.empty()) throw std::invalid_argument("Chord action must be named");
    if (chord.windowUs <= 0) throw std::invalid_argument("Chord window must be positive");
    chords_.push_back(std::move(chord));
    // Longest first, so a 3-key chord is tried before a 2-key chord inside it.
    std::stable_sort(chords_.begin(), chords_.end(), [](const ChordBinding& a, const ChordBinding& b) {
        return a.keys.size() > b.keys.size();
    });
}

void InputPatternSystem::bindSequence(SequenceBinding sequence) {
    if (sequence.keys.size() < 2) throw std::invalid_argument("A sequence needs two or more presses");
    if (sequence.action.empty()) throw std::invalid_argument("Sequence action must be named");
    if (sequence.maxGapUs <= 0 || sequence.maxTotalUs < 0) {
        throw std::invalid_argument("Sequence time limits must be positive");
    }
    historyLimit_ = std::max(historyLimit_, sequence.keys.size());
    sequences_.push_back(std::move(sequence));
}

void InputPatternSystem::clearBindings() {
    taps_.clear();
    chords_.clear();
    sequences_.clear();
    historyLimit_ = 2;
    reset();
}

void InputPatternSystem::reset() {
    held_.clear();
    pending_.clear();
    history_.clear();
    matches_.clear();
    lastTimeUs_ = std::numeric_limits<std::int64_t>::min();
}

// ---- core ------------------------------------------------------------------------

void InputPatternSystem::keyDown(SDL_Scancode key, std::int64_t timeUs) {
    if (held_.count(key)) return;          // already down: a repeat, not a press
    advance(timeUs);                       // settle older deferred taps first
    held_[key] = Held{timeUs, false};

    history_.push_back(Press{key, timeUs});
    while (history_.size() > historyLimit_) history_.pop_front();

    const ChordBinding* chord = completeChord(key);
    if (chord && chord->policy == ChordPolicy::Defer) {
        // The completing key's own tap is swallowed together with the others.
        emit(PatternMatch::Kind::Chord, chord->action, timeUs);
    } else {
        // Overlay chord (or none): the key's own action still happens, at once
        // or deferred while a Defer chord could still complete.
        if (taps_.count(key)) {
            const std::int64_t window = chord ? 0 : deferWindow(key);
            if (window > 0) pending_.push_back(Pending{key, timeUs + window});
            else emitTap(key, timeUs);
        }
        if (chord) emit(PatternMatch::Kind::Chord, chord->action, timeUs);
    }
    matchSequences(timeUs);
}

void InputPatternSystem::keyUp(SDL_Scancode key, std::int64_t timeUs) {
    advance(timeUs);
    held_.erase(key);
    // Released inside its window: no chord can use this press any more, so its
    // own action fires now instead of waiting for the window to end.
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->key == key) {
            emitTap(key, timeUs);
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
}

void InputPatternSystem::advance(std::int64_t nowUs) {
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (nowUs >= it->releaseAt) {
            emitTap(it->key, it->releaseAt);
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<PatternMatch> InputPatternSystem::takeMatches() {
    std::vector<PatternMatch> out;
    out.swap(matches_);
    return out;
}

const ChordBinding* InputPatternSystem::completeChord(SDL_Scancode key) {
    for (const auto& chord : chords_) {
        if (std::find(chord.keys.begin(), chord.keys.end(), key) == chord.keys.end()) continue;
        std::int64_t first = held_.at(key).pressedAt, last = first;
        bool complete = true;
        for (const auto k : chord.keys) {
            const auto it = held_.find(k);
            if (it == held_.end() || it->second.consumed) { complete = false; break; }
            first = std::min(first, it->second.pressedAt);
            last = std::max(last, it->second.pressedAt);
        }
        if (!complete || last - first > chord.windowUs) continue;

        for (const auto k : chord.keys) held_[k].consumed = true;
        if (chord.policy == ChordPolicy::Defer) {
            // Pre-empt: the component keys' own actions never happen.
            pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Pending& p) {
                return std::find(chord.keys.begin(), chord.keys.end(), p.key) != chord.keys.end();
            }), pending_.end());
        }
        return &chord;
    }
    return nullptr;
}

void InputPatternSystem::matchSequences(std::int64_t timeUs) {
    for (const auto& sequence : sequences_) {
        const std::size_t n = sequence.keys.size();
        if (history_.size() < n) continue;
        const std::size_t start = history_.size() - n;
        bool match = true;
        for (std::size_t i = 0; i < n && match; ++i) {
            const Press& press = history_[start + i];
            if (press.key != sequence.keys[i]) match = false;
            else if (i > 0 && press.timeUs - history_[start + i - 1].timeUs > sequence.maxGapUs) match = false;
        }
        if (match && sequence.maxTotalUs > 0 &&
            history_.back().timeUs - history_[start].timeUs > sequence.maxTotalUs) {
            match = false;
        }
        if (!match) continue;
        emit(PatternMatch::Kind::Sequence, sequence.action, timeUs);
        // Start over, so D, D, D is one double-tap plus the start of the next.
        history_.clear();
        return;
    }
}

std::int64_t InputPatternSystem::deferWindow(SDL_Scancode key) const {
    std::int64_t window = 0;
    for (const auto& chord : chords_) {
        if (chord.policy != ChordPolicy::Defer) continue;
        if (std::find(chord.keys.begin(), chord.keys.end(), key) != chord.keys.end()) {
            window = std::max(window, chord.windowUs);
        }
    }
    return window;
}

void InputPatternSystem::emitTap(SDL_Scancode key, std::int64_t timeUs) {
    const auto it = taps_.find(key);
    if (it != taps_.end()) emit(PatternMatch::Kind::Tap, it->second, timeUs);
}

void InputPatternSystem::emit(PatternMatch::Kind kind, const std::string& action, std::int64_t timeUs) {
    matches_.push_back(PatternMatch{kind, action, timeUs});
}

// ---- frames ------------------------------------------------------------------------

void InputPatternSystem::processEdges(const std::vector<Input::KeyEdge>& edges,
                                      std::uint64_t frameTimestampNs, std::int64_t nowUs,
                                      double timeScale) {
    // Edges happened after the previous frame and no later than this one.
    const std::int64_t floor = lastTimeUs_ == std::numeric_limits<std::int64_t>::min()
                                   ? std::numeric_limits<std::int64_t>::min()
                                   : std::min(lastTimeUs_, nowUs);
    std::int64_t previous = floor;
    for (const auto& edge : edges) {
        std::int64_t t = nowUs;
        if (edge.timestampNs != 0 && frameTimestampNs != 0 && edge.timestampNs <= frameTimestampNs) {
            const double agoNs = static_cast<double>(frameTimestampNs - edge.timestampNs);
            t = nowUs - static_cast<std::int64_t>(std::llround(agoNs / 1000.0 * timeScale));
        }
        t = std::clamp(t, std::max(floor, previous), nowUs);   // in order, inside this frame
        previous = t;
        if (edge.pressed) keyDown(edge.key, t);
        else keyUp(edge.key, t);
    }
    advance(nowUs);
    lastTimeUs_ = nowUs;
}

std::size_t InputPatternSystem::update(event::InputEventSystem& inputs, event::EventManager& events,
                                       std::int64_t nowUs, double timeScale) {
    processEdges(Input::edges(), Input::frameTimestampNs(), nowUs, timeScale);
    const auto results = takeMatches();
    for (const auto& match : results) inputs.trigger(events, match.action);
    return results.size();
}

} // namespace engine::input
