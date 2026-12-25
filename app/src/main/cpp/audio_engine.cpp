#include "audio_engine.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <cstring>

namespace manor_audio {

struct AudioEvent {
    Effect effect;
    float pan;
    float gain;
};

struct Voice {
    Effect effect;
    float age;
    float duration;
    float pan;
    float gain;
    float phase;
};

struct AudioEngine::Impl {
    AAudioStream* stream = nullptr;
    std::atomic<int> head{0};
    std::atomic<int> tail{0};
    AudioEvent events[64]{};
    Voice voices[32]{};
    float phase = 0.0f;
    float ambientPhase = 0.0f;
    float noise = 0.0f;
    float playingAmount = 0.0f;
    float intensity = 0.0f;
    unsigned int random = 0x92d68ca5u;

    float durationFor(Effect e) const {
        switch (e) {
            case Effect::Start: return 1.8f;
            case Effect::AmbientPulse: return 3.0f;
            case Effect::Sparkle: return 0.9f;
            case Effect::Step: return 0.22f;
            case Effect::Touch: return 0.12f;
            case Effect::Reveal: return 2.2f;
            case Effect::Whoosh: return 0.7f;
            case Effect::Glitch: return 0.32f;
            case Effect::Heartbeat: return 0.38f;
            case Effect::Footfall: return 0.35f;
        }
        return 0.5f;
    }
};

static float clampPan(float pan) {
    if (pan < -1.0f) return -1.0f;
    if (pan > 1.0f) return 1.0f;
    return pan;
}

static float randomUnit(AudioEngine::Impl* s) {
    s->random ^= s->random << 13;
    s->random ^= s->random >> 17;
    s->random ^= s->random << 5;
    return ((s->random & 0xffff) / 32767.5f) - 1.0f;
}

static float voiceSample(AudioEngine::Impl* s, Voice& v, float dt) {
    v.age += dt;
    float u = v.age / v.duration;
    float env = u < 1.0f ? std::exp(-3.5f * u) * std::sin(3.14159265f * u) : 0.0f;
    if (env <= 0.0f) return 0.0f;

    float out = 0.0f;
    v.phase += dt;
    switch (v.effect) {
        case Effect::Start:
            out = std::sin(6.2831853f * (55.0f * v.phase + 110.0f * v.phase * v.phase))
                + 0.35f * std::sin(6.2831853f * 220.0f * v.phase);
            break;
        case Effect::AmbientPulse:
            out = std::sin(6.2831853f * 72.0f * v.phase) * std::sin(6.2831853f * 0.18f * v.phase);
            break;
        case Effect::Sparkle: {
            float freq = 880.0f + 240.0f * std::sin(6.2831853f * 3.0f * v.phase);
            out = std::sin(6.2831853f * freq * v.phase) + 0.5f * std::sin(6.2831853f * freq * 2.01f * v.phase);
            break;
        }
        case Effect::Step:
        case Effect::Footfall:
            s->noise = randomUnit(s) * 0.32f;
            out = s->noise + std::sin(6.2831853f * 48.0f * v.phase) * 0.45f;
            break;
        case Effect::Touch:
            out = std::sin(6.2831853f * 520.0f * v.phase) + 0.4f * std::sin(6.2831853f * 780.0f * v.phase);
            break;
        case Effect::Reveal:
            out = std::sin(6.2831853f * (180.0f + 720.0f * u) * v.phase);
            out += 0.45f * std::sin(6.2831853f * 360.0f * v.phase);
            break;
        case Effect::Whoosh:
            out = randomUnit(s) * (1.0f - u) + std::sin(6.2831853f * (220.0f - 170.0f * u) * v.phase) * 0.2f;
            break;
        case Effect::Glitch:
            out = randomUnit(s) * (std::fmod(v.age * 37.0f, 2.0f) < 1.0f ? 0.8f : -0.8f);
            break;
        case Effect::Heartbeat:
            out = std::sin(6.2831853f * 45.0f * v.phase) * (u < 0.25f ? 1.0f : 0.35f);
            break;
    }
    return out * env * v.gain;
}

static aaudio_data_callback_result_t dataCallback(AAudioStream*,
                                                   void* userData,
                                                   void* audioData,
                                                   int32_t numFrames) {
    auto* s = static_cast<AudioEngine::Impl*>(userData);
    auto* output = static_cast<float*>(audioData);
    const float dt = 1.0f / 48000.0f;

    for (int i = 0; i < numFrames; ++i) {
        int tail = s->tail.load(std::memory_order_relaxed);
        int head = s->head.load(std::memory_order_relaxed);
        if (tail != head) {
            AudioEvent event = s->events[tail % 64];
            s->tail.store((tail + 1) % 64, std::memory_order_release);
            for (Voice& voice : s->voices) {
                if (voice.duration <= 0.0f || voice.age >= voice.duration) {
                    voice.effect = event.effect;
                    voice.age = 0.0f;
                    voice.duration = s->durationFor(event.effect);
                    voice.pan = clampPan(event.pan);
                    voice.gain = event.gain;
                    voice.phase = 0.0f;
                    break;
                }
            }
        }

        s->ambientPhase += dt;
        float heart = s->playingAmount > 0.5f
            ? std::exp(-std::pow(std::fmod(s->ambientPhase * 1.25f, 1.0f) * 8.0f, 2.0f)) * 0.018f * s->intensity
            : 0.0f;
        float left = std::sin(6.2831853f * 43.0f * s->ambientPhase) * 0.018f
                   + std::sin(6.2831853f * 67.0f * s->ambientPhase) * 0.008f + heart;
        float right = std::sin(6.2831853f * 43.0f * s->ambientPhase) * 0.018f
                    + std::sin(6.2831853f * 67.0f * s->ambientPhase) * 0.008f + heart;
        for (Voice& voice : s->voices) {
            if (voice.duration <= 0.0f || voice.age >= voice.duration) continue;
            float sample = voiceSample(s, voice, dt);
            float pan = clampPan(voice.pan);
            float leftGain = pan <= 0.0f ? 1.0f : 1.0f - pan;
            float rightGain = pan >= 0.0f ? 1.0f : 1.0f + pan;
            left += sample * leftGain;
            right += sample * rightGain;
        }

        output[i * 2] = left * 0.5f;
        output[i * 2 + 1] = right * 0.5f;
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void errorCallback(AAudioStream*,
                          void*,
                          aaudio_result_t error) {
    __android_log_print(ANDROID_LOG_ERROR, "manor-audio", "AAudio error: %d", (int)error);
}

AudioEngine::AudioEngine() : impl_(new Impl()) {}
AudioEngine::~AudioEngine() {
    stop();
    delete impl_;
}

bool AudioEngine::start() {
    if (impl_->stream) return true;
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return false;
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setSampleRate(builder, 48000);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setDataCallback(builder, dataCallback, impl_);
    AAudioStreamBuilder_setErrorCallback(builder, errorCallback, impl_);
    aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &impl_->stream);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK || !impl_->stream) return false;
    return AAudioStream_requestStart(impl_->stream) == AAUDIO_OK;
}

void AudioEngine::stop() {
    if (impl_->stream) {
        AAudioStream_requestStop(impl_->stream);
        AAudioStream_close(impl_->stream);
        impl_->stream = nullptr;
    }
}

void AudioEngine::trigger(Effect effect, float pan, float gain) {
    int head = impl_->head.load(std::memory_order_relaxed);
    int tail = impl_->tail.load(std::memory_order_acquire);
    if ((head + 1) % 64 == tail) return;
    impl_->events[head] = {effect, clampPan(pan), gain};
    impl_->head.store((head + 1) % 64, std::memory_order_release);
}

void AudioEngine::setPlaying(bool playing) {
    impl_->playingAmount = playing ? 1.0f : 0.0f;
}

void AudioEngine::setIntensity(float intensity) {
    impl_->intensity = intensity < 0.0f ? 0.0f : (intensity > 1.0f ? 1.0f : intensity);
}

}
