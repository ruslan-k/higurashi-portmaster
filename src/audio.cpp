#include "audio.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace higu {

void AudioEngine::Channel::close_stream() {
    if (vorbis) {
        stb_vorbis_close(vorbis);
        vorbis = nullptr;
    }
    active = false;
    buf.clear();
    buf_frames = 0;
    sample_pos = 0.0;
}

AudioEngine::~AudioEngine() {
    shutdown();
}

bool AudioEngine::init(const AssetManager* assets) {
    assets_ = assets;
    for (auto& c : bgm_) c.cat = AudioCategory::BGM;
    for (auto& c : voice_) c.cat = AudioCategory::Voice;
    for (auto& c : se_) c.cat = AudioCategory::SE;
    for (auto& c : sys_) c.cat = AudioCategory::System;

    SDL_AudioSpec want{}, have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = &AudioEngine::sdl_callback;
    want.userdata = this;

    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev_ == 0) {
        std::fprintf(stderr, "[Audio] SDL_OpenAudioDevice failed: %s (continuing muted)\n", SDL_GetError());
        return false;
    }
    out_rate_ = have.freq;
    SDL_PauseAudioDevice(dev_, 0);
    std::fprintf(stderr, "[Audio] Opened audio device %d Hz (%d ch, %d samples)\n",
                 have.freq, have.channels, have.samples);
    return true;
}

void AudioEngine::shutdown() {
    if (dev_ != 0) {
        SDL_CloseAudioDevice(dev_);
        dev_ = 0;
    }
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto& c : bgm_) c.close_stream();
    for (auto& c : voice_) c.close_stream();
    for (auto& c : se_) c.close_stream();
    for (auto& c : sys_) c.close_stream();
}

void AudioEngine::start_channel(Channel& c, const std::string& cat_dir, const std::string& filename,
                                float vol, float fade_in_sec, bool loop, float pan) {
    if (!assets_) return;
    auto path = assets_->find_audio(cat_dir, filename);
    if (!path) {
        std::fprintf(stderr, "[Audio] Missing %s: %s\n", cat_dir.c_str(), filename.c_str());
        return;
    }

    int err = 0;
    stb_vorbis* v = stb_vorbis_open_filename(path->c_str(), &err, nullptr);
    if (!v) {
        std::fprintf(stderr, "[Audio] Failed to decode ogg %s (err=%d)\n", path->c_str(), err);
        return;
    }
    stb_vorbis_info info = stb_vorbis_get_info(v);

    std::lock_guard<std::mutex> lk(mtx_);
    c.close_stream();
    c.vorbis = v;
    c.src_rate = info.sample_rate > 0 ? (int)info.sample_rate : 44100;
    c.src_channels = info.channels > 0 ? info.channels : 2;
    c.filename = filename;
    c.loop = loop;
    c.pan = std::clamp(pan, -1.f, 1.f);
    c.base_vol = std::clamp(vol, 0.f, 2.f);
    c.target_vol = c.base_vol;
    if (fade_in_sec > 0.05f) {
        c.cur_vol = 0.f;
        c.fade_rate = c.target_vol / fade_in_sec;
    } else {
        c.cur_vol = c.base_vol;
        c.fade_rate = 0.f;
    }
    c.stop_after_fade = false;
    c.active = true;
}

void AudioEngine::play_bgm(int ch, const std::string& filename, float volume, float fade_in_sec) {
    if (ch < 0 || ch >= 6) return;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (bgm_[ch].active && to_lower(bgm_[ch].filename) == to_lower(filename)) {
            bgm_[ch].target_vol = std::clamp(volume, 0.f, 2.f);
            bgm_[ch].cur_vol = bgm_[ch].target_vol;
            bgm_[ch].fade_rate = 0.f;
            bgm_[ch].stop_after_fade = false;
            return;
        }
    }
    start_channel(bgm_[ch], "bgm", filename, volume, fade_in_sec, true, 0.f);
}

void AudioEngine::stop_bgm(int ch) {
    if (ch < 0 || ch >= 6) return;
    std::lock_guard<std::mutex> lk(mtx_);
    bgm_[ch].close_stream();
}

void AudioEngine::fade_out_bgm(int ch, float sec) {
    if (ch < 0 || ch >= 6) return;
    std::lock_guard<std::mutex> lk(mtx_);
    if (!bgm_[ch].active) return;
    if (sec <= 0.02f) { bgm_[ch].close_stream(); return; }
    bgm_[ch].target_vol = 0.f;
    bgm_[ch].fade_rate = -std::max(bgm_[ch].cur_vol, 0.01f) / sec;
    bgm_[ch].stop_after_fade = true;
}

void AudioEngine::change_bgm_volume(int ch, float volume, float sec) {
    if (ch < 0 || ch >= 6) return;
    std::lock_guard<std::mutex> lk(mtx_);
    if (!bgm_[ch].active) return;
    bgm_[ch].target_vol = std::clamp(volume, 0.f, 2.f);
    bgm_[ch].stop_after_fade = false;
    if (sec <= 0.02f) {
        bgm_[ch].cur_vol = bgm_[ch].target_vol;
        bgm_[ch].fade_rate = 0.f;
    } else {
        bgm_[ch].fade_rate = (bgm_[ch].target_vol - bgm_[ch].cur_vol) / sec;
    }
}

void AudioEngine::set_bgm_loop(int ch, bool loop) {
    if (ch < 0 || ch >= 6) return;
    std::lock_guard<std::mutex> lk(mtx_);
    bgm_[ch].loop = loop;
}

void AudioEngine::play_se(int ch, const std::string& filename, float volume, float pan) {
    if (ch < 0 || ch >= 8) return;
    start_channel(se_[ch], "se", filename, volume, 0.f, false, pan);
}

void AudioEngine::stop_se(int ch) {
    if (ch < 0 || ch >= 8) return;
    std::lock_guard<std::mutex> lk(mtx_);
    se_[ch].close_stream();
}

void AudioEngine::fade_out_se(int ch, float sec) {
    if (ch < 0 || ch >= 8) return;
    std::lock_guard<std::mutex> lk(mtx_);
    if (!se_[ch].active) return;
    if (sec <= 0.02f) { se_[ch].close_stream(); return; }
    se_[ch].target_vol = 0.f;
    se_[ch].fade_rate = -std::max(se_[ch].cur_vol, 0.01f) / sec;
    se_[ch].stop_after_fade = true;
}

void AudioEngine::play_voice(int ch, const std::string& filename, float volume) {
    if (ch < 0 || ch >= 8) return;
    start_channel(voice_[ch], "voice", filename, volume, 0.f, false, 0.f);
}

void AudioEngine::stop_voice(int ch) {
    if (ch < 0 || ch >= 8) return;
    std::lock_guard<std::mutex> lk(mtx_);
    voice_[ch].close_stream();
}

void AudioEngine::stop_all_voice() {
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto& c : voice_) c.close_stream();
}

void AudioEngine::play_system(const std::string& filename, int ch, float volume) {
    if (ch < 0 || ch >= 2) ch = 0;
    start_channel(sys_[ch], "se", filename, volume, 0.f, false, 0.f);
}

void AudioEngine::stop_all() {
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto& c : bgm_) c.close_stream();
    for (auto& c : se_) c.close_stream();
    for (auto& c : voice_) c.close_stream();
}

bool AudioEngine::is_voice_playing(int ch) {
    if (ch < 0 || ch >= 8) return false;
    std::lock_guard<std::mutex> lk(mtx_);
    return voice_[ch].active;
}

bool AudioEngine::is_se_playing(int ch) {
    if (ch < 0 || ch >= 8) return false;
    std::lock_guard<std::mutex> lk(mtx_);
    return se_[ch].active;
}

void AudioEngine::set_volumes(float bgm, float se, float voice, float sys) {
    std::lock_guard<std::mutex> lk(mtx_);
    bgm_vol_ = std::clamp(bgm, 0.f, 1.f);
    se_vol_ = std::clamp(se, 0.f, 1.f);
    voice_vol_ = std::clamp(voice, 0.f, 1.f);
    sys_vol_ = std::clamp(sys, 0.f, 1.f);
}

std::map<int, ActiveBgmInfo> AudioEngine::get_active_bgm() const {
    std::lock_guard<std::mutex> lk(mtx_);
    std::map<int, ActiveBgmInfo> m;
    for (int i = 0; i < 6; i++) {
        if (bgm_[i].active && !bgm_[i].stop_after_fade) {
            m[i] = ActiveBgmInfo{bgm_[i].filename, bgm_[i].target_vol, bgm_[i].loop};
        }
    }
    return m;
}

void AudioEngine::restore_bgm(const std::map<int, ActiveBgmInfo>& state) {
    stop_all();
    for (const auto& [ch, info] : state) {
        play_bgm(ch, info.filename, info.volume, 0.f);
        set_bgm_loop(ch, info.looping);
    }
}

void AudioEngine::sdl_callback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<AudioEngine*>(userdata);
    int frames = len / (int)(sizeof(float) * 2);
    self->mix(reinterpret_cast<float*>(stream), frames);
}

void AudioEngine::mix(float* out, int frames) {
    std::memset(out, 0, (size_t)frames * 2 * sizeof(float));
    std::lock_guard<std::mutex> lk(mtx_);

    const float dt = (float)frames / (float)out_rate_;
    auto mix_channel = [&](Channel& c) {
        if (!c.active || !c.vorbis) return;

        float cat_vol = bgm_vol_;
        if (c.cat == AudioCategory::SE) cat_vol = se_vol_;
        else if (c.cat == AudioCategory::Voice) cat_vol = voice_vol_;
        else if (c.cat == AudioCategory::System) cat_vol = sys_vol_;

        float gain = c.cur_vol * cat_vol * global_vol_;
        float gain_l = gain * std::min(1.f, 1.f - c.pan);
        float gain_r = gain * std::min(1.f, 1.f + c.pan);

        // Advance volume fade
        if (c.fade_rate != 0.f) {
            c.cur_vol += c.fade_rate * dt;
            if ((c.fade_rate > 0.f && c.cur_vol >= c.target_vol) ||
                (c.fade_rate < 0.f && c.cur_vol <= c.target_vol)) {
                c.cur_vol = c.target_vol;
                c.fade_rate = 0.f;
                if (c.stop_after_fade) {
                    c.close_stream();
                    return;
                }
            }
        }

        // Decode stereo interleaved floats (handles mono & stereo & simple linear resample)
        double ratio = (double)c.src_rate / (double)out_rate_;
        int need_src = (int)std::ceil(frames * ratio) + 4;
        if ((int)c.scratch.size() < need_src * 2) c.scratch.resize((size_t)need_src * 2);

        int got = 0;
        while (got < need_src) {
            int n = stb_vorbis_get_samples_float_interleaved(
                c.vorbis, 2, c.scratch.data() + got * 2, (need_src - got) * 2);
            if (n <= 0) {
                if (c.loop) {
                    stb_vorbis_seek_start(c.vorbis);
                    n = stb_vorbis_get_samples_float_interleaved(
                        c.vorbis, 2, c.scratch.data() + got * 2, (need_src - got) * 2);
                    if (n <= 0) { c.close_stream(); break; }
                } else {
                    c.close_stream();
                    break;
                }
            }
            got += n;
        }

        if (got <= 0) return;
        for (int f = 0; f < frames; f++) {
            double sp = f * ratio;
            int idx = (int)sp;
            if (idx >= got) break;
            float l = c.scratch[idx * 2];
            float r = c.scratch[idx * 2 + 1];
            out[f * 2] += l * gain_l;
            out[f * 2 + 1] += r * gain_r;
        }
    };

    for (auto& c : bgm_) mix_channel(c);
    for (auto& c : voice_) mix_channel(c);
    for (auto& c : se_) mix_channel(c);
    for (auto& c : sys_) mix_channel(c);

    // Soft clamp
    for (int i = 0; i < frames * 2; i++) {
        out[i] = std::clamp(out[i], -1.f, 1.f);
    }
}

} // namespace higu
