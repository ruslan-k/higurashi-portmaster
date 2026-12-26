#pragma once

#include "asset_manager.h"
#include <SDL.h>
#include <mutex>

struct stb_vorbis;

namespace higu {

enum class AudioCategory {
    BGM,
    Voice,
    SE,
    System
};

struct ActiveBgmInfo {
    std::string filename;
    float volume = 1.f;
    bool looping = true;
};

class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine();

    bool init(const AssetManager* assets);
    void shutdown();

    void play_bgm(int ch, const std::string& filename, float volume, float fade_in_sec = 0.f);
    void stop_bgm(int ch);
    void fade_out_bgm(int ch, float sec);
    void change_bgm_volume(int ch, float volume, float sec);
    void set_bgm_loop(int ch, bool loop);

    void play_se(int ch, const std::string& filename, float volume, float pan = 0.f);
    void stop_se(int ch);
    void fade_out_se(int ch, float sec);

    void play_voice(int ch, const std::string& filename, float volume);
    void stop_voice(int ch);
    void stop_all_voice();

    void play_system(const std::string& filename, int ch = 0, float volume = 0.7f);
    void stop_all();

    bool is_voice_playing(int ch);
    bool is_se_playing(int ch);

    void set_volumes(float bgm, float se, float voice, float sys);
    float bgm_volume() const { return bgm_vol_; }
    float se_volume() const { return se_vol_; }
    float voice_volume() const { return voice_vol_; }

    // For save/load serialization
    std::map<int, ActiveBgmInfo> get_active_bgm() const;
    void restore_bgm(const std::map<int, ActiveBgmInfo>& state);

private:
    struct Channel {
        AudioCategory cat = AudioCategory::BGM;
        bool active = false;
        bool loop = false;
        std::string filename;

        // Streaming vorbis handle (for BGM / Voice / SE)
        stb_vorbis* vorbis = nullptr;
        int src_rate = 44100;
        int src_channels = 2;
        std::vector<float> scratch;
        double sample_pos = 0.0; // fractional resampling position if src_rate != 44100
        std::vector<float> buf;
        size_t buf_frames = 0;

        float base_vol = 1.f;
        float cur_vol = 1.f;
        float target_vol = 1.f;
        float fade_rate = 0.f; // per second
        bool stop_after_fade = false;
        float pan = 0.f; // -1..+1

        void close_stream();
    };

    static void sdl_callback(void* userdata, Uint8* stream, int len);
    void mix(float* out, int frames);
    void start_channel(Channel& c, const std::string& cat_dir, const std::string& filename,
                       float vol, float fade_in_sec, bool loop, float pan);

    const AssetManager* assets_ = nullptr;
    SDL_AudioDeviceID dev_ = 0;
    int out_rate_ = 44100;
    mutable std::mutex mtx_;

    float global_vol_ = 0.85f;
    float bgm_vol_ = 0.5f;
    float se_vol_ = 0.5f;
    float voice_vol_ = 0.75f;
    float sys_vol_ = 0.5f;

    // 6 BGM, 8 Voice, 8 SE, 2 System
    Channel bgm_[6];
    Channel voice_[8];
    Channel se_[8];
    Channel sys_[2];
};

} // namespace higu
