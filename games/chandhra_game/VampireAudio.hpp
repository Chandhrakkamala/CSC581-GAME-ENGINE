#pragma once
// A small synthesized chime (no sound files needed) for the night director's
// guide. Uses SDL's own audio stream; if there is no audio device the game
// simply stays silent.
#include <SDL3/SDL.h>

#include <cmath>
#include <iostream>
#include <vector>

namespace vampire {

class Chime {
public:
    Chime() {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            std::cerr << "[vampire] No audio: " << SDL_GetError() << "\n";
            return;
        }
        initialised_ = true;
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_F32;
        spec.channels = 1;
        spec.freq = kRate;
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream_) { std::cerr << "[vampire] No audio device: " << SDL_GetError() << "\n"; return; }
        SDL_ResumeAudioStreamDevice(stream_);
    }
    ~Chime() {
        if (stream_) SDL_DestroyAudioStream(stream_);
        if (initialised_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    Chime(const Chime&) = delete;
    Chime& operator=(const Chime&) = delete;

    // Two rising notes, like "hey, over here".
    void play() {
        if (!stream_) return;
        std::vector<float> samples;
        const float notes[2] = {660.0f, 880.0f};
        for (const float hz : notes) {
            const int count = kRate * 22 / 100;   // 0.22 s per note
            for (int i = 0; i < count; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kRate);
                const float envelope = std::exp(-9.0f * t) * std::min(1.0f, static_cast<float>(i) / 80.0f);
                samples.push_back(0.28f * envelope *
                                  (std::sin(2.0f * 3.14159265f * hz * t) + 0.3f * std::sin(4.0f * 3.14159265f * hz * t)));
            }
        }
        SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size() * sizeof(float)));
    }

private:
    static constexpr int kRate = 22050;
    bool initialised_ = false;
    SDL_AudioStream* stream_ = nullptr;
};

} // namespace vampire
