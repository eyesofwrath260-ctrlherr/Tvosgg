#pragma once

namespace manor_audio {

enum class Effect {
    Start,
    AmbientPulse,
    Sparkle,
    Step,
    Touch,
    Reveal,
    Whoosh,
    Glitch,
    Heartbeat,
    Footfall
};

class AudioEngine {
public:
    struct Impl;
    AudioEngine();
    ~AudioEngine();

    bool start();
    void stop();
    void trigger(Effect effect, float pan = 0.0f, float gain = 1.0f);
    void setPlaying(bool playing);
    void setIntensity(float intensity);

private:
    struct Impl;
    Impl* impl_;
};

}
