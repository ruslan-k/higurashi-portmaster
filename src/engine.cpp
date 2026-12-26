#include "engine.h"
#include <ctime>

namespace higu {

namespace {

float apply_ease(float t, int type) {
    t = std::clamp(t, 0.f, 1.f);
    constexpr float PI = 3.14159265f;
    switch (type) {
        case 1: case 2: return 0.5f * (1.f - std::cos(PI * t)); // easeInOutSine
        case 3: return t < 0.5f ? 2.f * t * t : 1.f - 2.f * (1.f - t) * (1.f - t);
        case 4: return 1.f - std::cos(t * PI * 0.5f);
        case 5: return std::sin(t * PI * 0.5f);
        case 6: return t * t;
        case 7: return 1.f - (1.f - t) * (1.f - t);
        case 8: return t * t * t;
        case 9: return 1.f - std::pow(1.f - t, 3.f);
        default: return t;
    }
}

float calc_z_scale(int z) {
    if (z > 0) return std::max(0.05f, 1.f - (float)z / 400.f);
    if (z < 0) return 1.f + (float)z / -400.f;
    return 1.f;
}

int d2b_pos_x(int posnum) {
    switch (posnum) {
        case 2: case 4: return 180;
        case 3: return -180;
        case 6: return 220;
        case 7: return -220;
        case 9: return 100;
        case 10: return -100;
        case 11: return -300;
        case 12: return 300;
        default: return 0;
    }
}

int count_visible_utf8(const std::string& s) {
    int cnt = 0;
    size_t pos = 0;
    while (pos < s.size()) {
        if (s[pos] == '<') {
            size_t e = s.find('>', pos);
            if (e != std::string::npos && e - pos < 40) { pos = e + 1; continue; }
        }
        uint32_t cp = utf8_next(s, pos);
        if (cp != '\r') cnt++;
    }
    return cnt;
}

std::string strip_tags(const std::string& s) {
    std::string out;
    size_t pos = 0;
    while (pos < s.size()) {
        if (s[pos] == '<') {
            size_t e = s.find('>', pos);
            if (e != std::string::npos && e - pos < 40) { pos = e + 1; continue; }
        }
        out.push_back(s[pos++]);
    }
    return out;
}

std::string current_timestamp_str() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    return buf;
}

} // namespace

// ---------------- SpriteLayer ----------------
void SpriteLayer::finish_all() {
    if (anim_pos) {
        x = tx; y = ty; scale = tscale; angle = tangle;
        anim_pos = false;
    }
    if (anim_fade) {
        range = trange;
        alpha = talpha;
        anim_fade = false;
        if (hide_on_fade_done) {
            hide();
            return;
        }
        secondary.clear();
        mask.clear();
        if (shader == BlendShader::Crossfade || shader == BlendShader::Masked || shader == BlendShader::MaskedCrossfade) {
            shader = BlendShader::Normal;
        }
        fading_out = false;
    }
}

void SpriteLayer::hide() {
    in_use = false;
    persistent = false;
    fading_out = false;
    primary.clear();
    secondary.clear();
    mask.clear();
    anim_pos = false;
    anim_fade = false;
    hide_on_fade_done = false;
    has_origin = false;
    has_force_size = false;
    angle = 0.f;
    scale = 1.f;
    alpha = 0.f;
    range = 0.f;
    shader = BlendShader::Normal;
}

void SpriteLayer::update(float dt) {
    if (!in_use) return;
    if (anim_pos) {
        pos_t += dt;
        float u = (pos_dur <= 0.001f) ? 1.f : std::min(1.f, pos_t / pos_dur);
        float e = apply_ease(u, ease_type);
        x = sx + (tx - sx) * e;
        y = sy + (ty - sy) * e;
        scale = sscale + (tscale - sscale) * e;
        angle = sangle + (tangle - sangle) * e;
        if (u >= 1.f) anim_pos = false;
    }
    if (anim_fade) {
        fade_t += dt;
        float u = (fade_dur <= 0.001f) ? 1.f : std::min(1.f, fade_t / fade_dur);
        range = srange + (trange - srange) * u;
        alpha = salpha + (talpha - salpha) * u;
        if (u >= 1.f) {
            anim_fade = false;
            if (hide_on_fade_done) {
                hide();
            } else {
                secondary.clear();
                mask.clear();
                if (shader == BlendShader::Crossfade || shader == BlendShader::Masked || shader == BlendShader::MaskedCrossfade) {
                    shader = BlendShader::Normal;
                }
                fading_out = false;
            }
        }
    }
}

// ---------------- ShakeState ----------------
void ShakeState::start(float spd, int level, int atten, int vec, int loops) {
    active = true;
    infinite = (loops == 0);
    remaining = loops;
    intensity = (float)level;
    attenuation = atten;
    vector_type = vec;
    speed = std::max(0.015f, spd);
    timer = speed * 0.5f;
    half_swing = true;
    last_x = last_y = offset_x = offset_y = 0.f;
    // Set initial destination
    int dir = 1;
    switch (vector_type) {
        case 0: dest_x = intensity * dir; dest_y = 0.f; break;
        case 1: dest_x = intensity * dir; dest_y = -intensity * dir; break;
        case 2: dest_x = 0.f; dest_y = intensity * dir; break;
        case 3: dest_x = -intensity * dir; dest_y = intensity * dir; break;
        default: dest_x = intensity; dest_y = -intensity * 0.5f; break;
    }
}

void ShakeState::stop() {
    active = false;
    offset_x = offset_y = 0.f;
}

void ShakeState::update(float dt) {
    if (!active) return;
    timer -= dt;
    float dur = half_swing ? (speed * 0.5f) : speed;
    float u = 1.f - std::clamp(timer / std::max(0.001f, dur), 0.f, 1.f);
    float e = 0.5f * (1.f - std::cos(3.14159265f * u));
    offset_x = last_x + (dest_x - last_x) * e;
    offset_y = last_y + (dest_y - last_y) * e;

    if (timer <= 0.f) {
        offset_x = dest_x;
        offset_y = dest_y;
        if (remaining > 0 || infinite) {
            timer += speed;
            last_x = dest_x;
            last_y = dest_y;
            if (remaining > 1 || infinite) {
                half_swing = false;
                intensity *= std::max(0.f, 1.f - (float)attenuation / 100.f);
                float dir = ((remaining % 2) == 0) ? -1.f : 1.f;
                switch (vector_type) {
                    case 0: dest_x = intensity * dir; dest_y = 0.f; break;
                    case 1: dest_x = intensity * dir; dest_y = -intensity * dir; break;
                    case 2: dest_x = 0.f; dest_y = intensity * dir; break;
                    case 3: dest_x = -intensity * dir; dest_y = intensity * dir; break;
                    default:
                        dest_x = ((std::rand() % 200) / 100.f - 1.f) * intensity;
                        dest_y = ((std::rand() % 200) / 100.f - 1.f) * intensity;
                        break;
                }
            } else {
                dest_x = dest_y = 0.f;
                timer *= 0.5f;
                half_swing = true;
            }
            if (!infinite) remaining--;
        } else {
            stop();
        }
    }
}

// ---------------- GameEngine Init/Shutdown ----------------
bool GameEngine::init(const fs::path& game_root, const fs::path& meta_dir, const std::string& force_ep,
                      int win_w, int win_h, bool fullscreen, const std::string& start_script) {
    if (!assets_.init(game_root, meta_dir, force_ep)) {
        return false;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "[Engine] SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    window_ = SDL_CreateWindow(assets_.chapter_meta().title_en.c_str(),
                               SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               win_w, win_h, flags);
    if (!window_) {
        std::fprintf(stderr, "[Engine] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }

    // Hide OS cursor; we draw a clean virtual-space cursor when mouse/stick moves
    SDL_ShowCursor(SDL_DISABLE);

    // Open first available GameController (R36S gamepad / Xbox / PortMaster)
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (SDL_IsGameController(i)) {
            controller_ = SDL_GameControllerOpen(i);
            if (controller_) {
                std::fprintf(stderr, "[Engine] Opened controller: %s\n", SDL_GameControllerName(controller_));
                break;
            }
        }
    }

    if (!renderer_.init(window_, &assets_, 640, 480)) {
        return false;
    }
    renderer_.create_fbo(fbo_scene_[0], 640, 480);
    renderer_.create_fbo(fbo_scene_[1], 640, 480);
    renderer_.create_fbo(fbo_composite_, 640, 480);

    audio_.init(&assets_);

    // Default global flags
    global_flags_["GFlag_FirstPlay"] = 0;
    global_flags_["GFlag_GameClear"] = 0;
    global_flags_["GQsaveNum"] = 0;
    global_flags_["GLanguage"] = 1;
    global_flags_["GArtStyle"] = 1;
    global_flags_["GMessageSpeed"] = 55;
    global_flags_["GAutoSpeed"] = 55;
    global_flags_["GAutoAdvSpeed"] = 55;
    global_flags_["GWindowOpacity"] = 65;
    global_flags_["GBGMVolume"] = 60;
    global_flags_["GSEVolume"] = 60;
    global_flags_["GVoiceVolume"] = 80;
    global_flags_["GSkipUnread"] = 1;
    global_flags_["GUsePrompts"] = 1;
    global_flags_["GRightClickMenu"] = 1;
    load_globals();
    apply_config_flags();
    refresh_save_slots();

    // Start script execution (default init.txt -> main(), or custom start_script for testing)
    if (!start_script.empty()) {
        if (!jump_to_script(start_script, "main")) {
            std::fprintf(stderr, "[Engine] Could not find start script %s!\n", start_script.c_str());
            return false;
        }
    } else if (!jump_to_script("init", "main")) {
        if (!jump_to_script("flow", "main")) {
            std::fprintf(stderr, "[Engine] Could not find init.txt or flow.txt!\n");
            return false;
        }
    }

    std::fprintf(stderr, "[Engine] Ready! Video driver=%s, resolution=%dx%d\n",
                 SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "unknown", win_w, win_h);
    return true;
}

void GameEngine::shutdown() {
    save_globals();
    audio_.shutdown();
    renderer_.destroy_fbo(fbo_scene_[0]);
    renderer_.destroy_fbo(fbo_scene_[1]);
    renderer_.destroy_fbo(fbo_composite_);
    renderer_.shutdown();
    if (controller_) { SDL_GameControllerClose(controller_); controller_ = nullptr; }
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    SDL_Quit();
}

void GameEngine::push_ui(UIState st) {
    ui_stack_.push_back(st);
    ui_sel_ = 0;
    hovered_id_ = -1;
}

void GameEngine::pop_ui() {
    if (!ui_stack_.empty()) ui_stack_.pop_back();
    ui_sel_ = 0;
    hovered_id_ = -1;
}

// ---------------- Flags & Globals ----------------
int GameEngine::get_local_flag(const std::string& name) const {
    auto it = local_flags_.find(name);
    return it != local_flags_.end() ? it->second : 0;
}

void GameEngine::set_local_flag(const std::string& name, int val) {
    local_flags_[name] = val;
}

int GameEngine::get_global_flag(const std::string& name) const {
    auto it = global_flags_.find(name);
    return it != global_flags_.end() ? it->second : 0;
}

void GameEngine::set_global_flag(const std::string& name, int val) {
    int prev = get_global_flag(name);
    global_flags_[name] = val;
    if (name == "GLanguage") use_english_ = (val != 0);
    if (name == "GArtStyle") {
        bool v = (val != 0);
        if (use_new_art_ != v) {
            use_new_art_ = v;
            assets_.set_use_new_art(v);
            renderer_.clear_texture_cache();
        }
    }
    if (val != prev && (name == assets_.chapter_meta().day_flag || name == "GFlag_GameClear")) {
        save_globals();
    }
}

std::vector<int> GameEngine::visible_tip_indices(int mode_override) const {
    int mode = (mode_override >= 0) ? mode_override : tips_mode_;
    const auto& tips = assets_.chapter_meta().tips;
    int local_ch = get_local_flag("ChapterNumber");
    const std::string& day_flag = assets_.chapter_meta().day_flag;
    int global_ch = !day_flag.empty() ? std::max(get_global_flag(day_flag), local_ch) : local_ch;
    bool cleared = (get_global_flag("GFlag_GameClear") != 0);

    std::vector<int> out;
    out.reserve(tips.size());
    for (int i = 0; i < (int)tips.size(); i++) {
        int uch = tips[(size_t)i].unlock_chapter;
        if (mode == 0) {
            // New TIPS unlocked in the current chapter intermission
            if (local_ch > 0 && uch == local_ch) out.push_back(i);
        } else if (mode == 1) {
            // All TIPS unlocked so far in the current playthrough
            if (uch <= local_ch) out.push_back(i);
        } else {
            // Global unlocked TIPS (Title -> Extras): unlocked up to highest reached chapter (or all if cleared)
            if (cleared || uch <= global_ch) out.push_back(i);
        }
    }
    return out;
}

void GameEngine::apply_config_flags() {
    use_english_ = get_global_flag("GLanguage") != 0;
    use_new_art_ = get_global_flag("GArtStyle") != 0;
    assets_.set_use_new_art(use_new_art_);
    text_speed_ = std::clamp(get_global_flag("GMessageSpeed"), 0, 100);
    auto_speed_ = std::clamp(get_global_flag("GAutoSpeed"), 0, 100);
    window_opacity_ = std::clamp(get_global_flag("GWindowOpacity"), 0, 100);
    bgm_vol_pct_ = std::clamp(get_global_flag("GBGMVolume"), 0, 100);
    se_vol_pct_ = std::clamp(get_global_flag("GSEVolume"), 0, 100);
    voice_vol_pct_ = std::clamp(get_global_flag("GVoiceVolume"), 0, 100);
    skip_unread_ = get_global_flag("GSkipUnread") != 0;
    audio_.set_volumes(bgm_vol_pct_ / 100.f, se_vol_pct_ / 100.f, voice_vol_pct_ / 100.f, se_vol_pct_ / 100.f);
}

void GameEngine::load_globals() {
    fs::path p = assets_.save_dir() / "global.json";
    if (!fs::exists(p)) return;
    JsonVal root = json_parse(read_file_text(p));
    if (auto* gf = root.get("globalFlags"); gf && gf->type == JsonVal::Obj) {
        for (const auto& [k, v] : gf->o) global_flags_[k] = v.as_int();
    }
    if (auto* cgs = root.get("seenCGs"); cgs && cgs->type == JsonVal::Arr) {
        for (const auto& v : cgs->a) seen_cgs_.insert(v.as_str());
    }
    if (auto* rl = root.get("readLines"); rl && rl->type == JsonVal::Arr) {
        for (const auto& v : rl->a) read_lines_.insert(v.as_str());
    }
}

void GameEngine::save_globals() {
    global_flags_["GLanguage"] = use_english_ ? 1 : 0;
    global_flags_["GArtStyle"] = use_new_art_ ? 1 : 0;
    global_flags_["GMessageSpeed"] = text_speed_;
    global_flags_["GAutoSpeed"] = auto_speed_;
    global_flags_["GWindowOpacity"] = window_opacity_;
    global_flags_["GBGMVolume"] = bgm_vol_pct_;
    global_flags_["GSEVolume"] = se_vol_pct_;
    global_flags_["GVoiceVolume"] = voice_vol_pct_;
    global_flags_["GSkipUnread"] = skip_unread_ ? 1 : 0;

    JsonVal root = JsonVal::make_obj();
    JsonVal gf = JsonVal::make_obj();
    for (const auto& [k, v] : global_flags_) gf.o[k] = JsonVal::make_num(v);
    root.o["globalFlags"] = std::move(gf);

    JsonVal cgs = JsonVal::make_arr();
    for (const auto& s : seen_cgs_) cgs.a.push_back(JsonVal::make_str(s));
    root.o["seenCGs"] = std::move(cgs);

    JsonVal rl = JsonVal::make_arr();
    for (const auto& s : read_lines_) rl.a.push_back(JsonVal::make_str(s));
    root.o["readLines"] = std::move(rl);

    std::error_code ec;
    fs::create_directories(assets_.save_dir(), ec);
    std::ofstream ofs(assets_.save_dir() / "global.json", std::ios::binary);
    if (ofs) ofs << json_dump(root);
}

// ---------------- Save / Load ----------------
void GameEngine::take_save_snapshot(const std::string& custom_desc) {
    if (!can_save_ || call_stack_.empty()) return;
    JsonVal snap = JsonVal::make_obj();
    snap.o["version"] = JsonVal::make_num(1);
    snap.o["timestamp"] = JsonVal::make_str(current_timestamp_str());

    std::string summary = custom_desc;
    if (summary.empty()) {
        summary = trim(strip_tags(use_english_ ? text_en_ : text_jp_));
        summary = replace_all(summary, "\n", " ");
        if (summary.size() > 72) summary = summary.substr(0, 72) + "...";
    }
    snap.o["summary"] = JsonVal::make_str(summary);
    snap.o["textEn"] = JsonVal::make_str(text_en_);
    snap.o["textJp"] = JsonVal::make_str(text_jp_);
    snap.o["appendNext"] = JsonVal::make_bool(append_next_);
    snap.o["msgVisible"] = JsonVal::make_bool(msg_window_visible_);
    snap.o["activeScene"] = JsonVal::make_num(active_scene_);
    snap.o["bg0"] = JsonVal::make_str(scene_bg_[0]);
    snap.o["bg1"] = JsonVal::make_str(scene_bg_[1]);

    JsonVal stack = JsonVal::make_arr();
    for (const auto& f : call_stack_) {
        JsonVal jf = JsonVal::make_obj();
        jf.o["script"] = JsonVal::make_str(f.script_name);
        jf.o["block"] = JsonVal::make_str(f.block_name);
        jf.o["pc"] = JsonVal::make_num(f.pc);
        stack.a.push_back(std::move(jf));
    }
    snap.o["stack"] = std::move(stack);

    JsonVal lf = JsonVal::make_obj();
    for (const auto& [k, v] : local_flags_) lf.o[k] = JsonVal::make_num(v);
    snap.o["localFlags"] = std::move(lf);

    JsonVal lyrs = JsonVal::make_arr();
    for (int i = 0; i < 64; i++) {
        if (!layers_[i].in_use) continue;
        JsonVal jl = JsonVal::make_obj();
        jl.o["id"] = JsonVal::make_num(i);
        jl.o["tex"] = JsonVal::make_str(layers_[i].primary);
        jl.o["x"] = JsonVal::make_num(layers_[i].x);
        jl.o["y"] = JsonVal::make_num(layers_[i].y);
        jl.o["scale"] = JsonVal::make_num(layers_[i].scale);
        jl.o["angle"] = JsonVal::make_num(layers_[i].angle);
        jl.o["alpha"] = JsonVal::make_num(layers_[i].alpha);
        jl.o["priority"] = JsonVal::make_num(layers_[i].priority);
        jl.o["bustshot"] = JsonVal::make_bool(layers_[i].is_bustshot);
        jl.o["persistent"] = JsonVal::make_bool(layers_[i].persistent);
        jl.o["owner"] = JsonVal::make_num(layers_[i].scene_owner);
        lyrs.a.push_back(std::move(jl));
    }
    snap.o["layers"] = std::move(lyrs);

    JsonVal bgms = JsonVal::make_arr();
    for (const auto& [ch, info] : audio_.get_active_bgm()) {
        JsonVal jb = JsonVal::make_obj();
        jb.o["ch"] = JsonVal::make_num(ch);
        jb.o["file"] = JsonVal::make_str(info.filename);
        jb.o["vol"] = JsonVal::make_num(info.volume);
        jb.o["loop"] = JsonVal::make_bool(info.looping);
        bgms.a.push_back(std::move(jb));
    }
    snap.o["bgms"] = std::move(bgms);

    last_snapshot_ = std::move(snap);
    has_snapshot_ = true;
}

static fs::path slot_path(const fs::path& dir, int slot) {
    char buf[32];
    if (slot >= 100) std::snprintf(buf, sizeof(buf), "qsave%d.json", slot - 100);
    else std::snprintf(buf, sizeof(buf), "save%03d.json", slot);
    return dir / buf;
}

bool GameEngine::save_to_slot(int slot) {
    if (!has_snapshot_) take_save_snapshot();
    if (!has_snapshot_) return false;
    last_snapshot_.o["timestamp"] = JsonVal::make_str(current_timestamp_str());
    std::error_code ec;
    fs::create_directories(assets_.save_dir(), ec);
    std::ofstream ofs(slot_path(assets_.save_dir(), slot), std::ios::binary);
    if (!ofs) return false;
    ofs << json_dump(last_snapshot_);
    save_globals();
    refresh_save_slots();
    toast_msg_ = (slot >= 100) ? "Quick Saved!" : ("Saved to Slot " + std::to_string(slot + 1));
    toast_timer_ = 2.f;
    return true;
}

bool GameEngine::load_from_slot(int slot) {
    fs::path p = slot_path(assets_.save_dir(), slot);
    if (!fs::exists(p)) return false;
    JsonVal snap = json_parse(read_file_text(p));
    auto* stack = snap.get("stack");
    if (!stack || stack->type != JsonVal::Arr || stack->a.empty()) return false;

    audio_.stop_all();
    for (int i = 0; i < 64; i++) layers_[i].hide();
    face_layer_.hide();
    scene_trans_active_ = false;
    scene_shake_.stop();
    window_shake_.stop();
    film_type_ = FilmEffectType::None;
    film_power_ = 0.f;
    reset_viewport_zoom();

    call_stack_.clear();
    for (const auto& jf : stack->a) {
        CallFrame f;
        f.script_name = jf.get("script") ? jf.get("script")->as_str() : "flow";
        f.block_name = jf.get("block") ? jf.get("block")->as_str() : "main";
        f.pc = jf.get("pc") ? jf.get("pc")->as_int() : 0;
        // Preload script into cache
        get_script(f.script_name);
        call_stack_.push_back(std::move(f));
    }

    local_flags_.clear();
    if (auto* lf = snap.get("localFlags"); lf && lf->type == JsonVal::Obj) {
        for (const auto& [k, v] : lf->o) local_flags_[k] = v.as_int();
    }

    active_scene_ = snap.get("activeScene") ? snap.get("activeScene")->as_int() : 0;
    scene_bg_[0] = snap.get("bg0") ? snap.get("bg0")->as_str() : "black";
    scene_bg_[1] = snap.get("bg1") ? snap.get("bg1")->as_str() : "black";

    if (auto* lyrs = snap.get("layers"); lyrs && lyrs->type == JsonVal::Arr) {
        for (const auto& jl : lyrs->a) {
            int id = jl.get("id") ? jl.get("id")->as_int() : -1;
            if (id < 0 || id >= 64) continue;
            SpriteLayer& l = layers_[id];
            l.hide();
            l.in_use = true;
            l.primary = jl.get("tex") ? jl.get("tex")->as_str() : "";
            l.x = jl.get("x") ? (float)jl.get("x")->as_num() : 0.f;
            l.y = jl.get("y") ? (float)jl.get("y")->as_num() : 0.f;
            l.scale = jl.get("scale") ? (float)jl.get("scale")->as_num() : 1.f;
            l.angle = jl.get("angle") ? (float)jl.get("angle")->as_num() : 0.f;
            l.alpha = jl.get("alpha") ? (float)jl.get("alpha")->as_num() : 1.f;
            l.range = l.alpha;
            l.priority = jl.get("priority") ? jl.get("priority")->as_int() : id;
            l.is_bustshot = jl.get("bustshot") ? jl.get("bustshot")->as_bool() : false;
            l.persistent = jl.get("persistent") ? jl.get("persistent")->as_bool() : false;
            l.scene_owner = jl.get("owner") ? jl.get("owner")->as_int() : active_scene_;
        }
    }

    std::map<int, ActiveBgmInfo> bgm_state;
    if (auto* bgms = snap.get("bgms"); bgms && bgms->type == JsonVal::Arr) {
        for (const auto& jb : bgms->a) {
            int ch = jb.get("ch") ? jb.get("ch")->as_int() : 0;
            ActiveBgmInfo info;
            info.filename = jb.get("file") ? jb.get("file")->as_str() : "";
            info.volume = jb.get("vol") ? (float)jb.get("vol")->as_num(1.0) : 1.f;
            info.looping = jb.get("loop") ? jb.get("loop")->as_bool(true) : true;
            bgm_state[ch] = info;
        }
    }
    audio_.restore_bgm(bgm_state);

    text_en_ = snap.get("textEn") ? snap.get("textEn")->as_str() : "";
    text_jp_ = snap.get("textJp") ? snap.get("textJp")->as_str() : "";
    append_next_ = snap.get("appendNext") ? snap.get("appendNext")->as_bool() : false;
    msg_window_visible_ = snap.get("msgVisible") ? snap.get("msgVisible")->as_bool() : !text_en_.empty();
    msg_window_alpha_ = msg_window_target_alpha_ = msg_window_visible_ ? 1.f : 0.f;
    total_visible_chars_ = count_visible_utf8(current_display_text());
    typing_progress_ = (float)total_visible_chars_;
    is_typing_ = false;
    wait_timer_ = 0.f;
    wait_for_input_ = !text_en_.empty() || !text_jp_.empty();
    clear_on_input_ = !append_next_;

    ui_stack_.clear();
    is_skipping_ = false;
    is_auto_ = false;
    can_input_ = true;
    can_save_ = true;
    can_load_ = true;
    can_skip_ = true;
    hide_text_window_ = false;

    last_snapshot_ = std::move(snap);
    has_snapshot_ = true;
    toast_msg_ = (slot >= 100) ? "Quick Loaded!" : ("Loaded Slot " + std::to_string(slot + 1));
    toast_timer_ = 2.f;
    return true;
}

void GameEngine::delete_save_slot(int slot) {
    std::error_code ec;
    fs::remove(slot_path(assets_.save_dir(), slot), ec);
    refresh_save_slots();
}

void GameEngine::refresh_save_slots() {
    save_slots_.clear();
    // 30 normal slots (0..29) + 3 quicksave slots (100..102)
    auto add_slot = [&](int slot) {
        SaveSlotMeta m;
        m.slot = slot;
        fs::path p = slot_path(assets_.save_dir(), slot);
        if (fs::exists(p)) {
            JsonVal j = json_parse(read_file_text(p));
            m.exists = true;
            if (auto* v = j.get("timestamp")) m.timestamp = v->as_str();
            if (auto* v = j.get("summary")) m.summary = v->as_str();
            if (auto* st = j.get("stack"); st && st->type == JsonVal::Arr && !st->a.empty()) {
                if (auto* v = st->a.back().get("script")) m.script = v->as_str();
            }
        }
        save_slots_.push_back(std::move(m));
    };
    for (int i = 0; i < 30; i++) add_slot(i);
    for (int i = 100; i < 103; i++) add_slot(i);
}

// ---------------- Script VM ----------------
const CompiledScript* GameEngine::get_script(const std::string& name) {
    std::string k = to_lower(name);
    if (auto it = script_cache_.find(k); it != script_cache_.end()) {
        return it->second.get();
    }
    auto path = assets_.find_script(k);
    if (!path) {
        std::fprintf(stderr, "[VM] Script not found: %s\n", name.c_str());
        return nullptr;
    }
    auto cs = std::make_unique<CompiledScript>();
    if (!compile_buriko_script(k, read_file_text(*path), *cs)) {
        std::fprintf(stderr, "[VM] Script compile error in %s: %s\n", path->c_str(), cs->parsed.error.c_str());
        return nullptr;
    }
    const CompiledScript* ptr = cs.get();
    script_cache_[k] = std::move(cs);
    return ptr;
}

bool GameEngine::jump_to_script(const std::string& script, const std::string& block) {
    const CompiledScript* cs = get_script(script);
    if (!cs) return false;
    std::string blk = block;
    if (cs->funcs.find(blk) == cs->funcs.end()) {
        if (!cs->parsed.function_order.empty()) blk = cs->parsed.function_order[0];
        else return false;
    }
    call_stack_.clear();
    msg_align_ = 0;
    call_stack_.push_back(CallFrame{to_lower(script), blk, 0, {}, {}});
    return true;
}

bool GameEngine::call_script(const std::string& script, const std::string& block) {
    const CompiledScript* cs = get_script(script);
    if (!cs) return false;
    std::string blk = block;
    if (cs->funcs.find(blk) == cs->funcs.end()) {
        if (!cs->parsed.function_order.empty()) blk = cs->parsed.function_order[0];
        else return false;
    }
    if (call_stack_.empty() || call_stack_.back().script_name != to_lower(script)) {
        msg_align_ = 0;
    }
    call_stack_.push_back(CallFrame{to_lower(script), blk, 0, {}, {}});
    return true;
}

void GameEngine::return_from_call() {
    if (!call_stack_.empty()) call_stack_.pop_back();
    if (call_stack_.empty()) {
        // Return cleanly to Title if bottom of stack reached
        jump_to_script("flow", "Title");
    }
}

void GameEngine::step_vm() {
    int budget = 256;
    while (budget-- > 0 && running_) {
        if (current_ui() != UIState::Normal) break;
        if (wait_timer_ > 0.f || wait_for_input_) break;
        if (call_stack_.empty()) break;

        CallFrame& frame = call_stack_.back();
        const CompiledScript* cs = get_script(frame.script_name);
        if (!cs) { return_from_call(); continue; }
        auto fit = cs->funcs.find(frame.block_name);
        if (fit == cs->funcs.end()) { return_from_call(); continue; }
        const auto& ops = fit->second.ops;
        if (frame.pc < 0 || frame.pc >= (int)ops.size()) {
            return_from_call();
            continue;
        }

        const ExecOp& op = ops[frame.pc];
        frame.pc++;

        switch (op.kind) {
            case ExecOp::ReturnOp:
                return_from_call();
                break;
            case ExecOp::Jump:
                frame.pc = op.target;
                break;
            case ExecOp::JumpIfFalse: {
                Value cond = eval_expr(op.expr, frame);
                if (!cond.as_bool()) frame.pc = op.target;
                break;
            }
            case ExecOp::EvalStmt: {
                if (op.stmt && op.stmt->kind == Stmt::VarDecl) {
                    if (op.stmt->array_size > 0) {
                        frame.local_arrays[op.stmt->var_name].assign((size_t)op.stmt->array_size, Value::make_str(""));
                    } else {
                        Value init_v = op.stmt->expr ? eval_expr(op.stmt->expr.get(), frame)
                                                     : ((op.stmt->var_type == "string" || op.stmt->var_type == "char")
                                                            ? Value::make_str("") : Value::make_int(0));
                        frame.locals[op.stmt->var_name] = std::move(init_v);
                    }
                } else if (op.expr) {
                    eval_expr(op.expr, frame);
                }
                break;
            }
        }
    }
}

Value GameEngine::eval_expr(const Expr* e, CallFrame& frame) {
    if (!e) return Value::null();
    switch (e->kind) {
        case Expr::IntLit: return Value::make_int(e->int_val);
        case Expr::StrLit: return Value::make_str(e->str_val);
        case Expr::Ident: {
            const std::string& id = e->str_val;
            if (id == "TRUE") return Value::make_int(1);
            if (id == "FALSE") return Value::make_int(0);
            if (id == "NULL") return Value::null();
            if (id == "Line_Normal" || id == "Line_Normal2") return Value::make_int(0);
            if (id == "Line_Continue") return Value::make_int(1);
            if (id == "Line_WaitForInput") return Value::make_int(2);
            if (id == "Line_ContinueAfterTyping") return Value::make_int(3);
            if (id == "Line_WaitThenContinue") return Value::make_int(4);
            if (auto it = frame.locals.find(id); it != frame.locals.end()) return it->second;
            return Value::make_ident(id);
        }
        case Expr::Unary: {
            if (e->str_val == "post++" || e->str_val == "post--") {
                if (e->lhs && e->lhs->kind == Expr::Ident) {
                    int oldv = frame.locals[e->lhs->str_val].as_int();
                    frame.locals[e->lhs->str_val] = Value::make_int(e->str_val == "post++" ? oldv + 1 : oldv - 1);
                    return Value::make_int(oldv);
                }
                return Value::make_int(0);
            }
            Value v = eval_expr(e->lhs.get(), frame);
            if (e->str_val == "-") return Value::make_int(-v.as_int());
            if (e->str_val == "+") return Value::make_int(v.as_int());
            if (e->str_val == "!") return Value::make_int(v.as_bool() ? 0 : 1);
            if (e->str_val == "~") return Value::make_int(~v.as_int());
            return v;
        }
        case Expr::Binary: {
            const std::string& op = e->str_val;
            if (op == "&&") {
                return Value::make_int((eval_expr(e->lhs.get(), frame).as_bool() &&
                                        eval_expr(e->rhs.get(), frame).as_bool()) ? 1 : 0);
            }
            if (op == "||") {
                return Value::make_int((eval_expr(e->lhs.get(), frame).as_bool() ||
                                        eval_expr(e->rhs.get(), frame).as_bool()) ? 1 : 0);
            }
            Value a = eval_expr(e->lhs.get(), frame);
            Value b = eval_expr(e->rhs.get(), frame);
            if (op == "+" && (a.type == Value::Str || b.type == Value::Str)) {
                return Value::make_str(a.as_str() + b.as_str());
            }
            if (op == "==" && a.type == Value::Str && b.type == Value::Str) {
                return Value::make_int(a.s == b.s ? 1 : 0);
            }
            if (op == "!=" && a.type == Value::Str && b.type == Value::Str) {
                return Value::make_int(a.s != b.s ? 1 : 0);
            }
            int ai = a.as_int(), bi = b.as_int();
            if (op == "+") return Value::make_int(ai + bi);
            if (op == "-") return Value::make_int(ai - bi);
            if (op == "*") return Value::make_int(ai * bi);
            if (op == "/") return Value::make_int(bi != 0 ? ai / bi : 0);
            if (op == "%") return Value::make_int(bi != 0 ? ai % bi : 0);
            if (op == "&") return Value::make_int(ai & bi);
            if (op == "|") return Value::make_int(ai | bi);
            if (op == "^") return Value::make_int(ai ^ bi);
            if (op == "==") return Value::make_int(ai == bi ? 1 : 0);
            if (op == "!=") return Value::make_int(ai != bi ? 1 : 0);
            if (op == "<") return Value::make_int(ai < bi ? 1 : 0);
            if (op == "<=") return Value::make_int(ai <= bi ? 1 : 0);
            if (op == ">") return Value::make_int(ai > bi ? 1 : 0);
            if (op == ">=") return Value::make_int(ai >= bi ? 1 : 0);
            return Value::make_int(0);
        }
        case Expr::Assign: {
            Value rhs = eval_expr(e->rhs.get(), frame);
            if (e->lhs->kind == Expr::Ident) {
                const std::string& nm = e->lhs->str_val;
                if (e->str_val == "=") frame.locals[nm] = rhs;
                else if (e->str_val == "+=") {
                    if (frame.locals[nm].type == Value::Str) frame.locals[nm].s += rhs.as_str();
                    else frame.locals[nm] = Value::make_int(frame.locals[nm].as_int() + rhs.as_int());
                } else if (e->str_val == "-=") {
                    frame.locals[nm] = Value::make_int(frame.locals[nm].as_int() - rhs.as_int());
                }
                return frame.locals[nm];
            }
            if (e->lhs->kind == Expr::Index && e->lhs->lhs->kind == Expr::Ident) {
                const std::string& arr_name = e->lhs->lhs->str_val;
                int idx = eval_expr(e->lhs->rhs.get(), frame).as_int();
                auto& vec = frame.local_arrays[arr_name];
                if (idx >= 0) {
                    if ((size_t)idx >= vec.size()) vec.resize((size_t)idx + 1, Value::make_str(""));
                    vec[(size_t)idx] = rhs;
                }
                return rhs;
            }
            return rhs;
        }
        case Expr::Index: {
            if (e->lhs->kind == Expr::Ident) {
                int idx = eval_expr(e->rhs.get(), frame).as_int();
                auto it = frame.local_arrays.find(e->lhs->str_val);
                if (it != frame.local_arrays.end() && idx >= 0 && (size_t)idx < it->second.size()) {
                    return it->second[(size_t)idx];
                }
            }
            return Value::null();
        }
        case Expr::Member:
            return Value::make_int(0);
        case Expr::Call: {
            std::vector<const Expr*> args;
            args.reserve(e->args.size());
            for (const auto& a : e->args) args.push_back(a.get());
            return exec_call(e->str_val, args, frame);
        }
    }
    return Value::null();
}

Value GameEngine::eval_arg(const std::vector<const Expr*>& args, size_t idx, CallFrame& frame, Value def) {
    if (idx >= args.size() || !args[idx]) return def;
    return eval_expr(args[idx], frame);
}

std::string GameEngine::eval_ident_or_str(const std::vector<const Expr*>& args, size_t idx, CallFrame& frame) {
    if (idx >= args.size() || !args[idx]) return "";
    if (args[idx]->kind == Expr::Ident) return args[idx]->str_val;
    return eval_expr(args[idx], frame).as_str();
}

Value GameEngine::exec_call(const std::string& fn, const std::vector<const Expr*>& args, CallFrame& frame) {
    // Check if fn is a user-defined function in current script
    if (const CompiledScript* cs = get_script(frame.script_name)) {
        if (cs->funcs.find(fn) != cs->funcs.end()) {
            call_script(frame.script_name, fn);
            return Value::null();
        }
    }

    // ---- Flow Control ----
    if (fn == "CallScript") {
        call_script(eval_arg(args, 0, frame).as_str(), "main");
        return Value::null();
    }
    if (fn == "JumpScript") {
        jump_to_script(eval_arg(args, 0, frame).as_str(), "main");
        return Value::null();
    }
    if (fn == "CallScriptSection") {
        call_script(eval_arg(args, 0, frame).as_str(), eval_arg(args, 1, frame).as_str());
        return Value::null();
    }
    if (fn == "JumpScriptSection") {
        jump_to_script(eval_arg(args, 0, frame).as_str(), eval_arg(args, 1, frame).as_str());
        return Value::null();
    }
    if (fn == "CallSection") {
        call_script(frame.script_name, eval_arg(args, 0, frame).as_str());
        return Value::null();
    }
    if (fn == "JumpSection" || fn == "ShiftSection") {
        std::string blk = eval_arg(args, 0, frame).as_str();
        if (fn == "ShiftSection") {
            frame.block_name = blk;
            frame.pc = 0;
        } else {
            jump_to_script(frame.script_name, blk);
        }
        return Value::null();
    }
    if (fn == "Return") {
        return_from_call();
        return Value::null();
    }

    // ---- Flags & Variables ----
    if (fn == "StoreValueToLocalWork" || fn == "SetLocalFlag") {
        set_local_flag(eval_ident_or_str(args, 0, frame), eval_arg(args, 1, frame).as_int());
        return Value::null();
    }
    if (fn == "LoadValueFromLocalWork" || fn == "GetLocalFlag") {
        return Value::make_int(get_local_flag(eval_ident_or_str(args, 0, frame)));
    }
    if (fn == "SetGlobalFlag") {
        set_global_flag(eval_ident_or_str(args, 0, frame), eval_arg(args, 1, frame).as_int());
        save_globals();
        return Value::null();
    }
    if (fn == "GetGlobalFlag") {
        return Value::make_int(get_global_flag(eval_ident_or_str(args, 0, frame)));
    }
    if (fn == "GetRandomNumber") {
        int mx = std::max(1, eval_arg(args, 0, frame).as_int());
        return Value::make_int(std::rand() % mx);
    }
    if (fn == "IsUnityEditor") return Value::make_int(0);

    // ---- Waits & Validity ----
    if (fn == "Wait") {
        float sec = eval_arg(args, 0, frame).as_int() / 1000.f;
        if (!is_skipping_) wait_timer_ = std::max(wait_timer_, sec);
        return Value::null();
    }
    if (fn == "WaitForInput") {
        wait_for_input_ = true;
        clear_on_input_ = false;
        return Value::null();
    }
    if (fn == "SetValidityOfInput") { can_input_ = eval_arg(args, 0, frame).as_bool(); return Value::null(); }
    if (fn == "SetValidityOfSaving") { can_save_ = eval_arg(args, 0, frame).as_bool(); return Value::null(); }
    if (fn == "SetValidityOfLoading") { can_load_ = eval_arg(args, 0, frame).as_bool(); return Value::null(); }
    if (fn == "SetValidityOfSkipping") { can_skip_ = eval_arg(args, 0, frame).as_bool(); if (!can_skip_) is_skipping_ = false; return Value::null(); }
    if (fn == "SetValidityOfInterface") { interface_visible_ = eval_arg(args, 0, frame).as_bool(); return Value::null(); }
    if (fn == "SetValidityOfTextFade" || fn == "SetTextFade") return Value::null();
    if (fn == "SetStyleOfMessageSwinging") {
        msg_align_ = std::clamp(eval_arg(args, 0, frame).as_int(), 0, 2);
        if (append_next_) {
            const char* tag = (msg_align_ == 1) ? "<align=center>" : (msg_align_ == 2 ? "<align=right>" : "<align=left>");
            text_en_ += tag;
            text_jp_ += tag;
        }
        return Value::null();
    }
    if (fn == "SetValidityOfUserEffectSpeed" || fn == "ActivateScreenEffectForcedly" ||
        fn == "EnableJumpingOfReturnIcon" || fn == "SetValidityOfWindowDisablingWhenGraphicsControl" ||
        fn == "SetFontOfMessage" || fn == "GetAchievement" ||
        fn == "CheckTipsAchievements" || fn == "PreloadBitmap" || fn == "ExecutePlannedControl" ||
        fn == "Update" || fn == "Break" || fn == "DebugMessage" || fn == "RotateBG" ||
        fn == "SetWindowBackground" || fn == "SetWindowNameBackground" || fn == "SetValidityOfFilmToFace" ||
        fn == "SpringText" || fn == "SetFontId" || fn == "SetCharSpacing" || fn == "SetLineSpacing" ||
        fn == "SetJpLineSpacing" || fn == "SetWindowPos" || fn == "SetWindowSize" || fn == "SetWindowMargins" ||
        fn == "SetGUIPosition" || fn == "SetGuiPosition" || fn == "SetWindowFadeTime" || fn == "SetWindowFadeOutTime" ||
        fn == "SetNameHistoryFormat" || fn == "LoadTitleScreen") {
        return Value::null();
    }

    // ---- Text & Window ----
    if (fn == "OutputLine") {
        Value jp_n = eval_arg(args, 0, frame);
        std::string jp_t = eval_arg(args, 1, frame).as_str();
        Value en_n = eval_arg(args, 2, frame);
        std::string en_t = eval_arg(args, 3, frame).as_str();
        int mode = eval_arg(args, 4, frame).as_int();
        push_output_line(jp_n.is_null() ? "" : jp_n.as_str(), jp_t,
                         en_n.is_null() ? "" : en_n.as_str(), en_t, mode, false);
        return Value::null();
    }
    if (fn == "OutputLineAll") {
        Value nm = eval_arg(args, 0, frame);
        std::string t = eval_arg(args, 1, frame).as_str();
        int mode = eval_arg(args, 2, frame).as_int();
        std::string ns = nm.is_null() ? "" : nm.as_str();
        push_output_line(ns, t, ns, t, mode, true);
        return Value::null();
    }
    if (fn == "ClearMessage") { clear_message(); return Value::null(); }
    if (fn == "DisableWindow" || fn == "HideWindow") {
        float t = (fn == "HideWindow") ? eval_arg(args, 0, frame).as_int() / 1000.f : 0.35f;
        if (is_skipping_) t = 0.f;
        msg_window_visible_ = false;
        msg_window_target_alpha_ = 0.f;
        msg_window_fade_dur_ = std::max(0.01f, t);
        if (t <= 0.01f) msg_window_alpha_ = 0.f;
        else wait_timer_ = std::max(wait_timer_, t * 0.5f);
        face_layer_.hide();
        return Value::null();
    }
    if (fn == "DisplayWindow") {
        msg_window_visible_ = true;
        msg_window_target_alpha_ = 1.f;
        msg_window_alpha_ = 1.f;
        return Value::null();
    }
    if (fn == "SetSpeedOfMessage") {
        bool en = eval_arg(args, 0, frame).as_bool();
        int spd = eval_arg(args, 1, frame).as_int();
        override_text_speed_ = en ? spd : -1;
        return Value::null();
    }
    if (fn == "SetColorOfMessage") {
        int r = eval_arg(args, 1, frame).as_int();
        int g = eval_arg(args, 2, frame).as_int();
        int b = eval_arg(args, 3, frame).as_int();
        text_color_ = {r / 255.f, g / 255.f, b / 255.f, 1.f};
        return Value::null();
    }
    if (fn == "SetNameColor") {
        int r = eval_arg(args, 0, frame).as_int();
        int g = eval_arg(args, 1, frame).as_int();
        int b = eval_arg(args, 2, frame).as_int();
        name_color_ = {r / 255.f, g / 255.f, b / 255.f, 1.f};
        return Value::null();
    }
    if (fn == "ResetNameColor") { name_color_ = {1, 1, 1, 1}; return Value::null(); }
    if (fn == "SetFontSize" || fn == "SetJpFontSize") {
        // Scale 1024x768 font size (~42) neatly to 640x480 (~17-20px)
        int raw = eval_arg(args, 0, frame).as_int();
        if (raw > 0) font_size_ = std::clamp((int)std::lround(raw * 0.43f), 14, 24);
        return Value::null();
    }
    if (fn == "SetNameFormat") { name_format_en_ = eval_arg(args, 0, frame).as_str(); return Value::null(); }
    if (fn == "SetJpNameFormat") { name_format_jp_ = eval_arg(args, 0, frame).as_str(); return Value::null(); }
    if (fn == "SetDrawingPointOfMessage") {
        int x = eval_arg(args, 0, frame).as_int();
        int y = eval_arg(args, 1, frame).as_int();
        if (!append_next_) clear_message();
        std::string pad;
        for (int i = 0; i < std::min(y, 12); i++) pad += "\n";
        for (int i = 0; i < std::min(x, 20); i++) pad += "  ";
        text_en_ += pad;
        text_jp_ += pad;
        append_next_ = true;
        return Value::null();
    }
    if (fn == "SetScreenAspect") {
        float inv = std::strtof(eval_arg(args, 0, frame).as_str().c_str(), nullptr);
        if (inv > 0.4f && inv < 0.65f) {
            renderer_.set_virtual_size(854, 480);
            renderer_.create_fbo(fbo_scene_[0], 854, 480);
            renderer_.create_fbo(fbo_scene_[1], 854, 480);
            renderer_.create_fbo(fbo_composite_, 854, 480);
            reset_viewport_zoom();
        }
        return Value::null();
    }

    // ---- Audio ----
    if (fn == "PlayBGM") {
        int ch = eval_arg(args, 0, frame).as_int();
        std::string f = eval_arg(args, 1, frame).as_str();
        float vol = eval_arg(args, 2, frame).as_int() / 128.f;
        float fade = eval_arg(args, 3, frame).as_int() / 1000.f;
        audio_.play_bgm(ch, f, vol, fade);
        return Value::null();
    }
    if (fn == "StopBGM") { audio_.stop_bgm(eval_arg(args, 0, frame).as_int()); return Value::null(); }
    if (fn == "DisableLoopingOfBGM") { audio_.set_bgm_loop(eval_arg(args, 0, frame).as_int(), false); return Value::null(); }
    if (fn == "ChangeVolumeOfBGM") {
        int ch = eval_arg(args, 0, frame).as_int();
        float vol = eval_arg(args, 1, frame).as_int() / 128.f;
        float sec = eval_arg(args, 2, frame).as_int() / 1000.f;
        audio_.change_bgm_volume(ch, vol, sec);
        return Value::null();
    }
    if (fn == "FadeOutBGM") {
        int ch = eval_arg(args, 0, frame).as_int();
        float sec = is_skipping_ ? 0.f : eval_arg(args, 1, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 2, frame).as_bool();
        audio_.fade_out_bgm(ch, sec);
        if (block && !is_skipping_) wait_timer_ = std::max(wait_timer_, sec);
        return Value::null();
    }
    if (fn == "FadeOutMultiBGM") {
        int a = eval_arg(args, 0, frame).as_int();
        int b = eval_arg(args, 1, frame).as_int();
        float sec = is_skipping_ ? 0.f : eval_arg(args, 2, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 3, frame).as_bool();
        for (int ch = a; ch <= b; ch++) audio_.fade_out_bgm(ch, sec);
        if (block && !is_skipping_) wait_timer_ = std::max(wait_timer_, sec);
        return Value::null();
    }
    if (fn == "PlaySE") {
        int ch = eval_arg(args, 0, frame).as_int();
        std::string f = eval_arg(args, 1, frame).as_str();
        float vol = eval_arg(args, 2, frame).as_int() / 128.f;
        float pan = (eval_arg(args, 3, frame).as_int() - 64) / 64.f;
        audio_.play_se(ch, f, vol, pan);
        return Value::null();
    }
    if (fn == "StopSE") { audio_.stop_se(eval_arg(args, 0, frame).as_int()); return Value::null(); }
    if (fn == "FadeOutSE") {
        audio_.fade_out_se(eval_arg(args, 0, frame).as_int(), eval_arg(args, 1, frame).as_int() / 1000.f);
        return Value::null();
    }
    if (fn == "PlayVoice") {
        int ch = eval_arg(args, 0, frame).as_int();
        std::string f = eval_arg(args, 1, frame).as_str();
        float vol = eval_arg(args, 2, frame).as_int() / 128.f;
        audio_.play_voice(ch, f, vol);
        return Value::null();
    }
    if (fn == "StopAllSound") { audio_.stop_all(); return Value::null(); }
    if (fn == "WaitToFinishVoicePlaying" || fn == "WaitToFinishSEPlaying") return Value::make_int(0);

    // ---- Scene & Graphics ----
    if (fn == "DrawScene") {
        std::string tex = eval_arg(args, 0, frame).as_str();
        float t = is_skipping_ ? 0.f : eval_arg(args, 1, frame).as_int() / 1000.f;
        draw_scene_transition(tex, "", 0, 0, t);
        return Value::null();
    }
    if (fn == "DrawSceneWithMask") {
        std::string tex = eval_arg(args, 0, frame).as_str();
        std::string mask = eval_arg(args, 1, frame).as_str();
        int style = eval_arg(args, 2, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, 4, frame).as_int() / 1000.f;
        draw_scene_transition(tex, mask, style, 0, t);
        return Value::null();
    }
    if (fn == "DrawSceneWithScroll") {
        std::string tex = eval_arg(args, 0, frame).as_str();
        int dir = eval_arg(args, 1, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, 2, frame).as_int() / 1000.f;
        draw_scene_transition(tex, "", 0, dir, t);
        return Value::null();
    }
    if (fn == "ChangeScene") {
        std::string tex = eval_arg(args, 0, frame).as_str();
        float t = is_skipping_ ? 0.f : eval_arg(args, 2, frame).as_int() / 1000.f;
        draw_scene_transition(tex, "", 0, 0, t);
        return Value::null();
    }
    if (fn == "FadeScene") {
        float t = is_skipping_ ? 0.f : eval_arg(args, 0, frame).as_int() / 1000.f;
        draw_scene_transition("black", "", 0, 0, t);
        return Value::null();
    }
    if (fn == "FadeSceneWithMask") {
        std::string mask = eval_arg(args, 0, frame).as_str();
        int style = eval_arg(args, 1, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, 3, frame).as_int() / 1000.f;
        draw_scene_transition("black", mask, style, 0, t);
        return Value::null();
    }
    if (fn == "DrawBG" || fn == "FadeBG") {
        std::string tex = (fn == "FadeBG") ? "black" : eval_arg(args, 0, frame).as_str();
        float t = is_skipping_ ? 0.f : eval_arg(args, (fn == "FadeBG") ? 0 : 1, frame).as_int() / 1000.f;
        bool block = eval_arg(args, (fn == "FadeBG") ? 1 : 2, frame).as_bool();
        if (t <= 0.01f) {
            scene_bg_[active_scene_] = tex;
        } else {
            // Smooth crossfade via scene swap while keeping current layers
            int prev = active_scene_;
            active_scene_ = 1 - active_scene_;
            scene_bg_[active_scene_] = tex;
            for (int i = 0; i < 64; i++) {
                if (layers_[i].in_use && layers_[i].scene_owner == prev) layers_[i].scene_owner = active_scene_;
            }
            scene_trans_active_ = true;
            scene_trans_t_ = 0.f;
            scene_trans_dur_ = t;
            scene_trans_mask_.clear();
            scene_trans_scroll_ = 0;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    // ---- Bustshots & Sprites ----
    if (fn == "DrawBustshot" || fn == "DrawStandgraphic" || fn == "PlusStandgraphic1" ||
        fn == "PlusStandgraphic2" || fn == "PlusStandgraphic3") {
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        int x = 0, y = 0, z = 0, ix = 0, iy = 0, iz = 0, prio = id, style = 0;
        bool move = false, block = false;
        float t = 0.2f;
        if (fn == "DrawBustshot") {
            x = eval_arg(args, 2, frame).as_int();
            y = eval_arg(args, 3, frame).as_int();
            z = eval_arg(args, 4, frame).as_int();
            move = eval_arg(args, 5, frame).as_bool();
            ix = eval_arg(args, 6, frame).as_int();
            iy = eval_arg(args, 7, frame).as_int();
            iz = eval_arg(args, 8, frame).as_int();
            style = eval_arg(args, 12, frame).as_int();
            prio = eval_arg(args, 13, frame).as_int();
            if (prio == 0) prio = id;
            t = eval_arg(args, 14, frame).as_int() / 1000.f;
            block = eval_arg(args, 15, frame).as_bool();
        } else if (fn == "DrawStandgraphic") {
            move = eval_arg(args, 2, frame).as_bool();
            ix = eval_arg(args, 3, frame).as_int();
            x = d2b_pos_x(id);
            t = eval_arg(args, 4, frame).as_int() / 1000.f;
            block = eval_arg(args, 5, frame).as_bool();
        } else {
            x = d2b_pos_x(id);
            ix = x + (x >= 0 ? -20 : 20);
            move = true;
        }
        if (is_skipping_) t = 0.f;
        SpriteLayer& l = get_layer(id);
        l.finish_all();
        if (l.in_use && !l.primary.empty() && t > 0.01f) {
            l.secondary = l.primary;
            l.shader = BlendShader::Crossfade;
        } else {
            l.secondary.clear();
            l.shader = (style == 3) ? BlendShader::Multiply : BlendShader::Normal;
        }
        l.in_use = true;
        l.primary = tex;
        l.is_bustshot = true;
        l.top_left_align = false;
        l.priority = prio;
        l.persistent = (prio >= 32);
        l.scene_owner = l.persistent ? 2 : active_scene_;
        l.x = move ? (float)ix : (float)x;
        l.y = move ? (float)iy : (float)y;
        l.scale = calc_z_scale(move ? iz : z);
        l.angle = 0.f;
        if (t <= 0.01f) {
            l.x = (float)x; l.y = (float)y; l.scale = calc_z_scale(z);
            l.alpha = 1.f; l.range = 1.f; l.anim_fade = false; l.anim_pos = false;
            l.shader = (style == 3) ? BlendShader::Multiply : BlendShader::Normal;
        } else {
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.srange = 0.f; l.trange = 1.f;
            l.salpha = (l.shader == BlendShader::Crossfade) ? 1.f : 0.f;
            l.talpha = 1.f; l.hide_on_fade_done = false;
            l.range = l.srange; l.alpha = l.salpha;
            if (move) {
                l.anim_pos = true; l.pos_t = 0.f; l.pos_dur = t; l.ease_type = 0;
                l.sx = l.x; l.sy = l.y; l.sscale = l.scale; l.sangle = l.angle;
                l.tx = (float)x; l.ty = (float)y; l.tscale = calc_z_scale(z); l.tangle = 0.f;
            }
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "DrawBustshotWithFiltering") {
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        std::string mask = eval_arg(args, 2, frame).as_str();
        int style = eval_arg(args, 3, frame).as_int();
        int x = eval_arg(args, 4, frame).as_int();
        int y = eval_arg(args, 5, frame).as_int();
        bool move = eval_arg(args, 6, frame).as_bool();
        int ix = eval_arg(args, 7, frame).as_int();
        int iy = eval_arg(args, 8, frame).as_int();
        int iz = eval_arg(args, 9, frame).as_int();
        int prio = eval_arg(args, 12, frame).as_int();
        if (prio == 0) prio = id;
        float t = is_skipping_ ? 0.f : eval_arg(args, 13, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 14, frame).as_bool();

        SpriteLayer& l = get_layer(id);
        l.finish_all();
        l.in_use = true;
        l.primary = tex;
        l.secondary.clear();
        l.mask = mask;
        l.is_bustshot = true;
        l.top_left_align = false;
        l.priority = prio;
        l.persistent = (prio >= 32);
        l.scene_owner = l.persistent ? 2 : active_scene_;
        l.x = move ? (float)ix : (float)x;
        l.y = move ? (float)iy : (float)y;
        l.scale = calc_z_scale(move ? iz : 0);
        if (t <= 0.01f) {
            l.x = (float)x; l.y = (float)y; l.scale = 1.f; l.alpha = 1.f; l.range = 1.f;
            l.shader = BlendShader::Normal;
        } else {
            l.shader = BlendShader::Masked;
            l.fuzziness = (style == 0) ? 0.7f : 0.01f;
            l.mask_dir = 1.f;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.srange = 0.f; l.trange = 1.f; l.salpha = 1.f; l.talpha = 1.f;
            l.range = 0.f; l.alpha = 1.f; l.hide_on_fade_done = false;
            if (move) {
                l.anim_pos = true; l.pos_t = 0.f; l.pos_dur = t; l.ease_type = 0;
                l.sx = l.x; l.sy = l.y; l.sscale = l.scale; l.sangle = 0.f;
                l.tx = (float)x; l.ty = (float)y; l.tscale = 1.f; l.tangle = 0.f;
            }
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "ChangeBustshot" || fn == "ChangeBustshotWithFiltering") {
        bool masked = (fn == "ChangeBustshotWithFiltering");
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        std::string mask = masked ? eval_arg(args, 2, frame).as_str() : "";
        int style = masked ? eval_arg(args, 3, frame).as_int() : 0;
        float t = is_skipping_ ? 0.f : eval_arg(args, masked ? 4 : 2, frame).as_int() / 1000.f;
        bool block = eval_arg(args, masked ? 5 : 3, frame).as_bool();
        SpriteLayer& l = get_layer(id);
        l.finish_all();
        if (!l.in_use) { l.in_use = true; l.is_bustshot = true; l.priority = id; l.scene_owner = active_scene_; }
        if (t <= 0.01f || l.primary.empty()) {
            l.primary = tex; l.secondary.clear(); l.alpha = 1.f; l.range = 1.f; l.shader = BlendShader::Normal;
        } else {
            l.secondary = l.primary;
            l.primary = tex;
            l.mask = mask;
            l.shader = masked ? BlendShader::MaskedCrossfade : BlendShader::Crossfade;
            l.fuzziness = (style == 0) ? 0.7f : 0.01f;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.srange = 0.f; l.trange = 1.f; l.salpha = 1.f; l.talpha = 1.f;
            l.range = 0.f; l.alpha = 1.f; l.hide_on_fade_done = false;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "MoveBustshot") {
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        int x = eval_arg(args, 2, frame).as_int();
        int y = eval_arg(args, 3, frame).as_int();
        int z = eval_arg(args, 4, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, 6, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 7, frame).as_bool();
        SpriteLayer& l = get_layer(id);
        if (!tex.empty()) { l.in_use = true; l.primary = tex; l.is_bustshot = true; }
        if (t <= 0.01f) { l.x = (float)x; l.y = (float)y; l.scale = calc_z_scale(z); }
        else {
            l.anim_pos = true; l.pos_t = 0.f; l.pos_dur = t; l.ease_type = 0;
            l.sx = l.x; l.sy = l.y; l.sscale = l.scale; l.sangle = l.angle;
            l.tx = (float)x; l.ty = (float)y; l.tscale = calc_z_scale(z); l.tangle = l.angle;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "DrawSprite" || fn == "DrawSpriteFixedSize") {
        bool fixed = (fn == "DrawSpriteFixedSize");
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        int x = eval_arg(args, 3, frame).as_int();
        int y = eval_arg(args, 4, frame).as_int();
        int z = eval_arg(args, 5, frame).as_int();
        int ox = eval_arg(args, 6, frame).as_int();
        int oy = eval_arg(args, 7, frame).as_int();
        int idx = fixed ? 10 : 8;
        int fw = fixed ? eval_arg(args, 8, frame).as_int() : 0;
        int fh = fixed ? eval_arg(args, 9, frame).as_int() : 0;
        int angle = eval_arg(args, idx, frame).as_int();
        int style = eval_arg(args, idx + 3, frame).as_int();
        float transp = eval_arg(args, idx + 4, frame).as_int() / 256.f;
        int prio = eval_arg(args, idx + 5, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, idx + 6, frame).as_int() / 1000.f;
        bool block = eval_arg(args, idx + 7, frame).as_bool();

        SpriteLayer& l = get_layer(id);
        l.hide();
        l.in_use = true;
        l.primary = tex;
        seen_cgs_.insert(tex);
        l.is_bustshot = false;
        l.top_left_align = (x != 0 || y != 0);
        if (ox != 0 || oy != 0) { l.has_origin = true; l.origin_x = (float)ox; l.origin_y = (float)oy; }
        if (fw > 0 && fh > 0) { l.has_force_size = true; l.force_w = (float)fw; l.force_h = (float)fh; }
        l.x = (float)x; l.y = (float)y; l.scale = calc_z_scale(z); l.angle = (float)angle;
        l.priority = prio;
        l.persistent = (prio >= 32);
        l.scene_owner = l.persistent ? 2 : active_scene_;
        l.shader = (style == 3) ? BlendShader::Multiply : BlendShader::Normal;
        float target_a = std::clamp(1.f - transp, 0.f, 1.f);
        if (t <= 0.01f) {
            l.alpha = target_a; l.range = target_a;
        } else {
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.salpha = 0.f; l.talpha = target_a; l.srange = 0.f; l.trange = target_a;
            l.alpha = 0.f; l.range = 0.f; l.hide_on_fade_done = false;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "DrawSpriteWithFiltering" || fn == "DrawSpriteWithFilteringFixedSize") {
        bool fixed = (fn == "DrawSpriteWithFilteringFixedSize");
        int id = eval_arg(args, 0, frame).as_int();
        std::string tex = eval_arg(args, 1, frame).as_str();
        std::string mask = eval_arg(args, 2, frame).as_str();
        int style = eval_arg(args, 3, frame).as_int();
        int x = eval_arg(args, 4, frame).as_int();
        int y = eval_arg(args, 5, frame).as_int();
        int fw = fixed ? eval_arg(args, 6, frame).as_int() : 0;
        int fh = fixed ? eval_arg(args, 7, frame).as_int() : 0;
        int idx = fixed ? 12 : 10;
        int prio = eval_arg(args, idx, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, idx + 1, frame).as_int() / 1000.f;
        bool block = eval_arg(args, idx + 2, frame).as_bool();

        SpriteLayer& l = get_layer(id);
        l.hide();
        l.in_use = true;
        l.primary = tex;
        seen_cgs_.insert(tex);
        l.mask = mask;
        l.is_bustshot = false;
        l.top_left_align = (x != 0 || y != 0);
        if (fw > 0 && fh > 0) { l.has_force_size = true; l.force_w = (float)fw; l.force_h = (float)fh; }
        l.x = (float)x; l.y = (float)y; l.scale = 1.f; l.priority = prio;
        l.persistent = (prio >= 32);
        l.scene_owner = l.persistent ? 2 : active_scene_;
        if (t <= 0.01f) {
            l.alpha = 1.f; l.range = 1.f; l.shader = BlendShader::Normal;
        } else {
            l.shader = BlendShader::Masked;
            l.fuzziness = (style == 0) ? 0.7f : 0.01f;
            l.mask_dir = 1.f;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.srange = 0.f; l.trange = 1.f; l.salpha = 1.f; l.talpha = 1.f;
            l.range = 0.f; l.alpha = 1.f; l.hide_on_fade_done = false;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "MoveSprite") {
        int id = eval_arg(args, 0, frame).as_int();
        int x = eval_arg(args, 1, frame).as_int();
        int y = eval_arg(args, 2, frame).as_int();
        int z = eval_arg(args, 3, frame).as_int();
        int angle = eval_arg(args, 4, frame).as_int();
        float transp = eval_arg(args, 5, frame).as_int() / 256.f;
        int ease = eval_arg(args, 6, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, 8, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 9, frame).as_bool();
        SpriteLayer& l = get_layer(id);
        float ta = std::clamp(1.f - transp, 0.f, 1.f);
        if (t <= 0.01f) {
            l.x = (float)x; l.y = (float)y; l.scale = calc_z_scale(z); l.angle = (float)angle;
            l.alpha = ta; l.range = ta;
            if (ta <= 0.001f) l.hide();
        } else {
            l.anim_pos = true; l.pos_t = 0.f; l.pos_dur = t; l.ease_type = ease;
            l.sx = l.x; l.sy = l.y; l.sscale = l.scale; l.sangle = l.angle;
            l.tx = (float)x; l.ty = (float)y; l.tscale = calc_z_scale(z); l.tangle = (float)angle;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.salpha = l.alpha; l.talpha = ta; l.srange = l.range; l.trange = ta;
            l.hide_on_fade_done = (ta <= 0.001f);
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "FadeSprite" || fn == "FadeBustshot") {
        int id = eval_arg(args, 0, frame).as_int();
        bool move = (fn == "FadeBustshot") ? eval_arg(args, 1, frame).as_bool() : false;
        int x = (fn == "FadeBustshot") ? eval_arg(args, 2, frame).as_int() : 0;
        int y = (fn == "FadeBustshot") ? eval_arg(args, 3, frame).as_int() : 0;
        int z = (fn == "FadeBustshot") ? eval_arg(args, 4, frame).as_int() : 0;
        float t = is_skipping_ ? 0.f : eval_arg(args, (fn == "FadeBustshot") ? 6 : 1, frame).as_int() / 1000.f;
        bool block = eval_arg(args, (fn == "FadeBustshot") ? 7 : 2, frame).as_bool();
        SpriteLayer& l = get_layer(id);
        l.persistent = false;
        if (!l.in_use) return Value::null();
        if (t <= 0.01f) { l.hide(); }
        else {
            l.fading_out = true;
            l.shader = BlendShader::Normal;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.salpha = l.alpha; l.talpha = 0.f; l.srange = l.alpha; l.trange = 0.f;
            l.hide_on_fade_done = true;
            if (move) {
                l.anim_pos = true; l.pos_t = 0.f; l.pos_dur = t; l.ease_type = 0;
                l.sx = l.x; l.sy = l.y; l.sscale = l.scale; l.sangle = l.angle;
                l.tx = (float)x; l.ty = (float)y; l.tscale = calc_z_scale(z); l.tangle = l.angle;
            }
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "FadeBustshotWithFiltering" || fn == "FadeSpriteWithFiltering") {
        bool bust = (fn == "FadeBustshotWithFiltering");
        int id = eval_arg(args, 0, frame).as_int();
        std::string mask = eval_arg(args, 1, frame).as_str();
        int style = eval_arg(args, 2, frame).as_int();
        float t = is_skipping_ ? 0.f : eval_arg(args, bust ? 6 : 3, frame).as_int() / 1000.f;
        bool block = eval_arg(args, bust ? 7 : 4, frame).as_bool();
        SpriteLayer& l = get_layer(id);
        l.persistent = false;
        if (!l.in_use) return Value::null();
        if (t <= 0.01f) { l.hide(); }
        else {
            l.fading_out = true;
            l.mask = mask;
            l.shader = BlendShader::Masked;
            l.fuzziness = (style == 0) ? 0.7f : 0.01f;
            l.mask_dir = 0.f;
            l.anim_fade = true; l.fade_t = 0.f; l.fade_dur = t;
            l.srange = 0.f; l.trange = 1.f; l.salpha = 1.f; l.talpha = 1.f;
            l.range = 0.f; l.hide_on_fade_done = true;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    if (fn == "FadeAllBustshots" || fn == "FadeAllBustshots2" || fn == "FadeAllBustshots3") {
        float t = is_skipping_ ? 0.f : eval_arg(args, 0, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 1, frame).as_bool();
        int lo = (fn == "FadeAllBustshots2") ? 2 : (fn == "FadeAllBustshots3" ? 5 : 1);
        int hi = (fn == "FadeAllBustshots2") ? 3 : (fn == "FadeAllBustshots3" ? 8 : 19);
        for (int i = lo; i <= hi; i++) {
            if (!layers_[i].in_use) continue;
            if (t <= 0.01f) layers_[i].hide();
            else {
                layers_[i].fading_out = true;
                layers_[i].anim_fade = true; layers_[i].fade_t = 0.f; layers_[i].fade_dur = t;
                layers_[i].salpha = layers_[i].alpha; layers_[i].talpha = 0.f;
                layers_[i].hide_on_fade_done = true;
            }
        }
        if (block && t > 0.01f) wait_timer_ = std::max(wait_timer_, t);
        return Value::null();
    }

    if (fn == "MakeLayerPersistent") {
        int id = eval_arg(args, 0, frame).as_int();
        if (id >= 0 && id < 64 && layers_[id].in_use) { layers_[id].persistent = true; layers_[id].scene_owner = 2; }
        return Value::null();
    }
    if (fn == "EndLayerPersistence") {
        int id = eval_arg(args, 0, frame).as_int();
        if (id >= 0 && id < 64 && layers_[id].in_use) { layers_[id].persistent = false; layers_[id].scene_owner = active_scene_; }
        return Value::null();
    }
    if (fn == "GetLayerPriority") {
        int id = eval_arg(args, 0, frame).as_int();
        if (id >= 0 && id < 64 && layers_[id].in_use) return Value::make_int(layers_[id].priority);
        return Value::make_int(-1);
    }

    // ---- Shake, Enlarge, FilmEffector ----
    if (fn == "ShakeScreen") {
        int vec = eval_arg(args, 0, frame).as_int();
        int lvl = eval_arg(args, 1, frame).as_int();
        float spd = eval_arg(args, 2, frame).as_int() / 1000.f;
        int loops = eval_arg(args, 3, frame).as_int();
        int att = eval_arg(args, 4, frame).as_int();
        if (!is_skipping_) {
            scene_shake_.start(spd, lvl, att, vec, loops);
            window_shake_.start(spd, lvl, att, vec, loops);
            if (loops > 0) wait_timer_ = std::max(wait_timer_, spd * loops);
        }
        return Value::null();
    }
    if (fn == "ShakeScreenSx") {
        int vec = eval_arg(args, 0, frame).as_int();
        int lvl = eval_arg(args, 1, frame).as_int();
        if (!is_skipping_) scene_shake_.start(0.05f, lvl, 5, vec, 12);
        return Value::null();
    }
    if (fn == "StartShakingOfAllObjects" || fn == "StartShakingOfWindow") {
        int raw_spd = eval_arg(args, 0, frame).as_int();
        int lvl = eval_arg(args, 1, frame).as_int();
        int att = eval_arg(args, 2, frame).as_int();
        int vec = eval_arg(args, 3, frame).as_int();
        int loops = eval_arg(args, 4, frame).as_int();
        bool block = eval_arg(args, 5, frame).as_bool();
        float spd = std::max(0.02f, (256 - raw_spd) * 5.f / 1000.f);
        if (!is_skipping_) {
            if (fn == "StartShakingOfWindow") window_shake_.start(spd, lvl, att, vec, loops);
            else scene_shake_.start(spd, lvl, att, vec, loops);
            if (block && loops > 0) wait_timer_ = std::max(wait_timer_, spd * loops);
        }
        return Value::null();
    }
    if (fn == "TerminateShakingOfAllObjects") { scene_shake_.stop(); return Value::null(); }
    if (fn == "TerminateShakingOfWindow") { window_shake_.stop(); return Value::null(); }

    if (fn == "EnlargeScreen" || fn == "MoveScreen") {
        int x = eval_arg(args, 0, frame).as_int();
        int y = eval_arg(args, 1, frame).as_int();
        int w = (fn == "EnlargeScreen") ? eval_arg(args, 2, frame).as_int() : 640;
        int h = (fn == "EnlargeScreen") ? eval_arg(args, 3, frame).as_int() : 480;
        float t = is_skipping_ ? 0.f : eval_arg(args, (fn == "EnlargeScreen") ? 5 : 2, frame).as_int() / 1000.f;
        bool block = eval_arg(args, (fn == "EnlargeScreen") ? 6 : 3, frame).as_bool();
        if (w <= 0) w = renderer_.virtual_w();
        if (h <= 0) h = renderer_.virtual_h();
        if (t <= 0.01f) {
            zoom_x_ = (float)x; zoom_y_ = (float)y; zoom_w_ = (float)w; zoom_h_ = (float)h;
            zoom_anim_ = false;
        } else {
            szx_ = zoom_x_; szy_ = zoom_y_; szw_ = zoom_w_; szh_ = zoom_h_;
            tzx_ = (float)x; tzy_ = (float)y; tzw_ = (float)w; tzh_ = (float)h;
            zoom_t_ = 0.f; zoom_dur_ = t; zoom_anim_ = true;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }
    if (fn == "DisableEffector") {
        reset_viewport_zoom();
        return Value::null();
    }
    if (fn == "DrawFilm" || fn == "Negative" || fn == "EnableHorizontalGradation" || fn == "BlurOffOn") {
        int etype = 0;
        Color col{1, 1, 1, 1};
        int pwr = 255;
        float t = 0.f;
        bool block = false;
        if (fn == "DrawFilm") {
            etype = eval_arg(args, 0, frame).as_int();
            col = {eval_arg(args, 1, frame).as_int() / 255.f,
                   eval_arg(args, 2, frame).as_int() / 255.f,
                   eval_arg(args, 3, frame).as_int() / 255.f, 1.f};
            pwr = eval_arg(args, 4, frame).as_int();
            t = eval_arg(args, 6, frame).as_int() / 1000.f;
            block = eval_arg(args, 7, frame).as_bool();
        } else if (fn == "Negative") {
            etype = 3;
            t = eval_arg(args, 0, frame).as_int() / 1000.f;
            block = eval_arg(args, 1, frame).as_bool();
        } else if (fn == "EnableHorizontalGradation") {
            etype = 10;
            pwr = eval_arg(args, 0, frame).as_int();
            t = eval_arg(args, 1, frame).as_int() / 1000.f;
            block = eval_arg(args, 2, frame).as_bool();
        } else {
            etype = 12;
            pwr = eval_arg(args, 0, frame).as_int() / 2;
            t = eval_arg(args, 1, frame).as_int() / 1000.f;
            block = true;
        }
        if (is_skipping_) t = 0.f;
        film_type_ = (FilmEffectType)etype;
        film_color_ = col;
        float tp = std::clamp(pwr / 256.f, 0.f, 1.f);
        if (t <= 0.01f) {
            film_power_ = tp; film_anim_ = false;
            if (tp <= 0.001f) film_type_ = FilmEffectType::None;
        } else {
            film_start_power_ = film_power_;
            film_target_power_ = tp;
            film_t_ = 0.f; film_dur_ = t; film_anim_ = true;
            film_remove_on_done_ = (tp <= 0.001f);
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }
    if (fn == "FadeFilm" || fn == "DisableGradation" || fn == "DisableBlur") {
        float t = is_skipping_ ? 0.f : eval_arg(args, 0, frame).as_int() / 1000.f;
        bool block = eval_arg(args, 1, frame).as_bool();
        if (t <= 0.01f) { film_type_ = FilmEffectType::None; film_power_ = 0.f; film_anim_ = false; }
        else {
            film_start_power_ = film_power_; film_target_power_ = 0.f;
            film_t_ = 0.f; film_dur_ = t; film_anim_ = true; film_remove_on_done_ = true;
            if (block) wait_timer_ = std::max(wait_timer_, t);
        }
        return Value::null();
    }

    // ---- UI State Triggers ----
    if (fn == "LanguagePrompt") {
        push_ui(UIState::LanguagePrompt);
        return Value::null();
    }
    if (fn == "TitleScreen") {
        is_skipping_ = false;
        is_auto_ = false;
        history_.clear();
        clear_message();
        msg_window_visible_ = false;
        msg_window_alpha_ = 0.f;
        push_ui(UIState::TitleScreen);
        return Value::null();
    }
    if (fn == "ChapterPreview" || fn == "ShowChapterPreview") {
        is_skipping_ = false;
        is_auto_ = false;
        push_ui(UIState::ChapterPreview);
        return Value::null();
    }
    if (fn == "ShowExtras" || fn == "ViewExtras") {
        is_skipping_ = false;
        is_auto_ = false;
        push_ui(UIState::Extras);
        return Value::null();
    }
    if (fn == "ShowChapterScreen" || fn == "ViewChapterScreen" || fn == "FragmentViewChapterScreen") {
        is_skipping_ = false;
        is_auto_ = false;
        push_ui(UIState::ChapterScreen);
        return Value::null();
    }
    if (fn == "ShowTips" || fn == "ViewTips") {
        is_skipping_ = false;
        is_auto_ = false;
        tips_mode_ = eval_arg(args, 0, frame).as_int();
        push_ui(UIState::Tips);
        return Value::null();
    }
    if (fn == "FragmentListScreen") {
        is_skipping_ = false;
        is_auto_ = false;
        push_ui(UIState::FragmentList);
        return Value::null();
    }
    if (fn == "OmakeScreenSection") {
        is_skipping_ = false;
        is_auto_ = false;
        push_ui(UIState::MusicRoom);
        return Value::null();
    }
    if (fn == "Select") {
        int n = eval_arg(args, 0, frame).as_int();
        std::string arr_name = eval_ident_or_str(args, 1, frame);
        choices_.clear();
        if (auto it = frame.local_arrays.find(arr_name); it != frame.local_arrays.end()) {
            for (int i = 0; i < n && i < (int)it->second.size(); i++) {
                choices_.push_back(it->second[(size_t)i].as_str());
            }
        }
        if (choices_.empty()) {
            set_local_flag("SelectResult", 0);
        } else {
            is_skipping_ = false;
            is_auto_ = false;
            push_ui(UIState::Choice);
        }
        return Value::null();
    }
    if (fn == "SavePoint") {
        std::string jp = eval_arg(args, 0, frame).as_str();
        std::string en = eval_arg(args, 1, frame).as_str();
        take_save_snapshot(use_english_ ? en : jp);
        return Value::null();
    }
    if (fn == "DrawFragment" || fn == "StopFragment" || fn == "PlayVideo" || fn == "DrawFace" || fn == "FadeFace") {
        return Value::null();
    }

    // Fallback: log unknown command once
    static std::unordered_set<std::string> warned;
    if (warned.insert(fn).second) {
        std::fprintf(stderr, "[VM] Unhandled command: %s\n", fn.c_str());
    }
    return Value::null();
}

// ---------------- Scene Helpers ----------------
SpriteLayer& GameEngine::get_layer(int id) {
    id = std::clamp(id, 0, 63);
    return layers_[id];
}

void GameEngine::clear_scene_layers(int scene_idx) {
    for (int i = 0; i < 64; i++) {
        if (layers_[i].in_use && !layers_[i].persistent && layers_[i].scene_owner == scene_idx) {
            layers_[i].hide();
        }
    }
}

void GameEngine::reset_viewport_zoom() {
    zoom_x_ = 0.f; zoom_y_ = 0.f;
    zoom_w_ = (float)renderer_.virtual_w();
    zoom_h_ = (float)renderer_.virtual_h();
    zoom_anim_ = false;
}

void GameEngine::draw_scene_transition(const std::string& bg, const std::string& mask, int style, int scroll_dir, float time) {
    if (scene_trans_active_) finish_scene_transition();
    seen_cgs_.insert(bg);

    if (msg_window_visible_) {
        msg_window_visible_ = false;
        msg_window_target_alpha_ = 0.f;
        msg_window_alpha_ = 0.f;
    }

    int next_scene = 1 - active_scene_;
    clear_scene_layers(next_scene);
    scene_bg_[next_scene] = bg;
    face_layer_.hide();
    reset_viewport_zoom();

    active_scene_ = next_scene;
    if (time <= 0.01f) {
        clear_scene_layers(1 - active_scene_);
        scene_trans_active_ = false;
    } else {
        scene_trans_active_ = true;
        scene_trans_t_ = 0.f;
        scene_trans_dur_ = time;
        scene_trans_mask_ = mask;
        scene_trans_fuzz_ = (style == 0) ? 0.7f : 0.01f;
        scene_trans_scroll_ = scroll_dir;
        wait_timer_ = std::max(wait_timer_, time);
    }
}

void GameEngine::finish_scene_transition() {
    if (!scene_trans_active_) return;
    scene_trans_active_ = false;
    clear_scene_layers(1 - active_scene_);
}

// ---------------- Text Helpers ----------------
std::string GameEngine::current_display_text() const {
    return use_english_ ? text_en_ : text_jp_;
}

void GameEngine::push_output_line(const std::string& jp_name, const std::string& jp_text,
                                  const std::string& en_name, const std::string& en_text, int mode, bool is_all) {
    auto format_with_name = [&](const std::string& nm, const std::string& txt, const std::string& fmt) {
        std::string res;
        if (!append_next_ && !nm.empty()) {
            if (!fmt.empty()) {
                res = replace_all(fmt, "{0}", nm);
            } else {
                res = nm + "\n";
            }
        }
        res += txt;
        return res;
    };

    std::string jt = replace_all(jp_text, "\\n", "\n");
    std::string et = replace_all(en_text, "\\n", "\n");

    if (!append_next_) {
        const char* align_prefix = (msg_align_ == 1) ? "<align=center>" : (msg_align_ == 2 ? "<align=right>" : "");
        text_en_ = std::string(align_prefix) + format_with_name(en_name, et, name_format_en_);
        text_jp_ = std::string(align_prefix) + format_with_name(jp_name, jt, name_format_jp_);
    } else {
        // Insert space between appended English sentences when previous line ended with punctuation/word
        if (!text_en_.empty() && !et.empty()) {
            char prev_c = text_en_.back();
            char next_c = et.front();
            bool need_sp = (prev_c == '.' || prev_c == ',' || prev_c == '!' || prev_c == '?' ||
                            prev_c == '"' || std::isalnum((unsigned char)prev_c)) &&
                           !std::isspace((unsigned char)next_c) && next_c != ',' && next_c != '.' && next_c != '!' && next_c != '?';
            if (need_sp) text_en_.push_back(' ');
        }
        text_en_ += et;
        text_jp_ += jt;
    }

    // Record history
    if (!trim(strip_tags(et)).empty() || !trim(strip_tags(jt)).empty()) {
        if (history_.empty() || !append_next_) {
            history_.push_back(HistoryEntry{en_name, jp_name, et, jt});
            if (history_.size() > 150) history_.erase(history_.begin());
        } else {
            if (!history_.back().text_en.empty() && !et.empty() &&
                !std::isspace((unsigned char)history_.back().text_en.back()) &&
                !std::isspace((unsigned char)et.front())) {
                history_.back().text_en.push_back(' ');
            }
            history_.back().text_en += et;
            history_.back().text_jp += jt;
        }
    }

    // Check if empty whitespace line without wait
    bool skip_show = is_all && trim(et).empty() && mode != 0 && mode != 2;
    if (!skip_show) {
        msg_window_visible_ = true;
        msg_window_target_alpha_ = 1.f;
        msg_window_fade_dur_ = 0.18f;
        if (is_skipping_) msg_window_alpha_ = 1.f;
    }

    int prev_chars = append_next_ ? total_visible_chars_ : 0;
    total_visible_chars_ = count_visible_utf8(current_display_text());
    if (is_skipping_ || text_speed_ >= 98) {
        typing_progress_ = (float)total_visible_chars_;
        is_typing_ = false;
    } else {
        typing_progress_ = (float)prev_chars;
        is_typing_ = (total_visible_chars_ > prev_chars);
    }

    append_next_ = (mode != 0);

    // Wait semantics matching TextController.cs
    if (mode == 0) { // Line_Normal
        wait_for_input_ = true;
        clear_on_input_ = true;
    } else if (mode == 2) { // Line_WaitForInput
        wait_for_input_ = true;
        clear_on_input_ = false;
    } else if (mode == 3) { // Line_ContinueAfterTyping
        if (is_typing_) {
            float cps = 15.f + (float)text_speed_ * 0.85f;
            wait_timer_ = std::max(wait_timer_, (total_visible_chars_ - typing_progress_) / cps);
        }
    }

    if (!call_stack_.empty()) {
        std::string key = call_stack_.back().script_name + ":" + std::to_string(call_stack_.back().pc);
        read_lines_.insert(key);
    }
    take_save_snapshot();
}

void GameEngine::clear_message() {
    text_en_.clear();
    text_jp_.clear();
    append_next_ = false;
    typing_progress_ = 0.f;
    total_visible_chars_ = 0;
    is_typing_ = false;
}

void GameEngine::finish_typing() {
    typing_progress_ = (float)total_visible_chars_;
    is_typing_ = false;
}

void GameEngine::advance_text_or_wait() {
    if (hide_text_window_) {
        hide_text_window_ = false;
        return;
    }
    if (is_skipping_) {
        is_skipping_ = false;
        return;
    }
    if (is_typing_) {
        finish_typing();
        return;
    }
    if (scene_trans_active_) {
        finish_scene_transition();
        wait_timer_ = 0.f;
        return;
    }
    if (wait_timer_ > 0.f) {
        for (int i = 0; i < 64; i++) layers_[i].finish_all();
        wait_timer_ = 0.f;
        return;
    }
    if (wait_for_input_) {
        wait_for_input_ = false;
        auto_timer_ = 0.f;
        if (clear_on_input_) {
            clear_message();
            clear_on_input_ = false;
        }
        return;
    }
}

// ---------------- Update Loop ----------------
void GameEngine::update(float dt) {
    dt = std::min(dt, 0.1f);
    total_time_ += dt;
    frame_count_++;
    caret_blink_ += dt;
    if (toast_timer_ > 0.f) toast_timer_ = std::max(0.f, toast_timer_ - dt);

    if (mouse_visible_ && !mouse_moved_this_frame_) {
        mouse_idle_timer_ += dt;
        if (mouse_idle_timer_ > 4.0f) mouse_visible_ = false;
    }
    mouse_moved_this_frame_ = false;

    handle_gamepad_analog(dt);
    step_test_script(dt);

    // Update scene transition
    if (scene_trans_active_) {
        scene_trans_t_ += dt;
        if (scene_trans_t_ >= scene_trans_dur_) {
            finish_scene_transition();
        }
    }

    // Update layers
    for (int i = 0; i < 64; i++) layers_[i].update(dt);
    face_layer_.update(dt);

    // Update zoom
    if (zoom_anim_) {
        zoom_t_ += dt;
        float u = (zoom_dur_ <= 0.001f) ? 1.f : std::min(1.f, zoom_t_ / zoom_dur_);
        float e = std::sin(u * 3.14159265f * 0.5f);
        zoom_x_ = szx_ + (tzx_ - szx_) * e;
        zoom_y_ = szy_ + (tzy_ - szy_) * e;
        zoom_w_ = szw_ + (tzw_ - szw_) * e;
        zoom_h_ = szh_ + (tzh_ - szh_) * e;
        if (u >= 1.f) zoom_anim_ = false;
    }

    // Update shake & film
    scene_shake_.update(dt);
    window_shake_.update(dt);
    if (film_anim_) {
        film_t_ += dt;
        float u = (film_dur_ <= 0.001f) ? 1.f : std::min(1.f, film_t_ / film_dur_);
        film_power_ = film_start_power_ + (film_target_power_ - film_start_power_) * u;
        if (u >= 1.f) {
            film_anim_ = false;
            if (film_remove_on_done_) { film_type_ = FilmEffectType::None; film_power_ = 0.f; }
        }
    }

    // Message window alpha fade
    if (std::fabs(msg_window_alpha_ - msg_window_target_alpha_) > 0.001f) {
        float step = dt / std::max(0.01f, msg_window_fade_dur_);
        if (msg_window_alpha_ < msg_window_target_alpha_)
            msg_window_alpha_ = std::min(msg_window_target_alpha_, msg_window_alpha_ + step);
        else
            msg_window_alpha_ = std::max(msg_window_target_alpha_, msg_window_alpha_ - step);
    }

    // Update typewriter
    if (current_ui() == UIState::Normal && is_typing_) {
        int spd = (override_text_speed_ >= 0) ? (override_text_speed_ * 100 / 128) : text_speed_;
        float cps = 15.f + (float)spd * 1.1f;
        typing_progress_ += cps * dt;
        if ((int)typing_progress_ >= total_visible_chars_) {
            finish_typing();
        }
    }

    // Wait timer
    if (current_ui() == UIState::Normal && wait_timer_ > 0.f) {
        wait_timer_ = std::max(0.f, wait_timer_ - dt);
    }

    // Skip & Auto modes in Normal state
    if (current_ui() == UIState::Normal) {
        if (is_skipping_ && can_skip_) {
            skip_timer_ += dt;
            if (skip_timer_ >= 0.03f) {
                skip_timer_ = 0.f;
                if (is_typing_) finish_typing();
                if (scene_trans_active_) finish_scene_transition();
                wait_timer_ = 0.f;
                if (wait_for_input_) {
                    wait_for_input_ = false;
                    if (clear_on_input_) { clear_message(); clear_on_input_ = false; }
                }
            }
        } else if (is_auto_ && wait_for_input_ && !is_typing_ && wait_timer_ <= 0.f) {
            auto_timer_ += dt;
            float delay = 0.4f + (100 - auto_speed_) * 0.025f;
            if (auto_timer_ >= delay) {
                auto_timer_ = 0.f;
                advance_text_or_wait();
            }
        }

        step_vm();
    }
}

// ---------------- Main Loop ----------------
int GameEngine::run() {
    Uint64 last = SDL_GetPerformanceCounter();
    const double freq = (double)SDL_GetPerformanceFrequency();
    while (running_) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)((now - last) / freq);
        last = now;

        process_events();
        update(dt);
        render();

        // Cap at ~60 FPS to save battery on R36S
        Uint64 after = SDL_GetPerformanceCounter();
        double elapsed_ms = (after - now) * 1000.0 / freq;
        if (elapsed_ms < 15.5) {
            SDL_Delay((Uint32)(15.5 - elapsed_ms));
        }
    }
    return test_failures_ == 0 ? 0 : 2;
}

// ---------------- Input Handling ----------------
void GameEngine::handle_gamepad_analog(float dt) {
    if (!controller_ || !virtual_mouse_enabled_) return;
    auto read_axis = [&](SDL_GameControllerAxis ax) -> float {
        int v = SDL_GameControllerGetAxis(controller_, ax);
        if (std::abs(v) < 6000) return 0.f;
        return (float)v / 32767.f;
    };
    float lx = read_axis(SDL_CONTROLLER_AXIS_LEFTX);
    float ly = read_axis(SDL_CONTROLLER_AXIS_LEFTY);
    float rx = read_axis(SDL_CONTROLLER_AXIS_RIGHTX);
    float ry = read_axis(SDL_CONTROLLER_AXIS_RIGHTY);
    float dx = (std::fabs(rx) > std::fabs(lx)) ? rx : lx;
    float dy = (std::fabs(ry) > std::fabs(ly)) ? ry : ly;
    if (dx != 0.f || dy != 0.f) {
        mouse_x_ = std::clamp(mouse_x_ + dx * virtual_mouse_speed_ * dt, 0.f, (float)renderer_.virtual_w());
        mouse_y_ = std::clamp(mouse_y_ + dy * virtual_mouse_speed_ * dt, 0.f, (float)renderer_.virtual_h());
        mouse_visible_ = true;
        mouse_idle_timer_ = 0.f;
        mouse_moved_this_frame_ = true;
    }

    // L2 / R2 triggers for QuickSave / QuickLoad
    bool l2 = SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
    bool r2 = SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
    if (l2 && !l2_held_) on_action_quicksave();
    if (r2 && !r2_held_) on_action_quickload();
    l2_held_ = l2;
    r2_held_ = r2;
}

void GameEngine::process_events() {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                running_ = false;
                break;

            case SDL_CONTROLLERDEVICEADDED:
                if (!controller_ && SDL_IsGameController(ev.cdevice.which)) {
                    controller_ = SDL_GameControllerOpen(ev.cdevice.which);
                }
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (controller_ && ev.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller_))) {
                    SDL_GameControllerClose(controller_);
                    controller_ = nullptr;
                }
                break;

            case SDL_MOUSEMOTION: {
                float vx, vy;
                renderer_.window_to_virtual(ev.motion.x, ev.motion.y, vx, vy);
                mouse_x_ = std::clamp(vx, 0.f, (float)renderer_.virtual_w());
                mouse_y_ = std::clamp(vy, 0.f, (float)renderer_.virtual_h());
                mouse_visible_ = true;
                mouse_idle_timer_ = 0.f;
                mouse_moved_this_frame_ = true;
                break;
            }
            case SDL_MOUSEBUTTONDOWN: {
                float vx, vy;
                renderer_.window_to_virtual(ev.button.x, ev.button.y, vx, vy);
                mouse_x_ = std::clamp(vx, 0.f, (float)renderer_.virtual_w());
                mouse_y_ = std::clamp(vy, 0.f, (float)renderer_.virtual_h());
                mouse_visible_ = true;
                mouse_idle_timer_ = 0.f;
                if (ev.button.button == SDL_BUTTON_LEFT) on_primary_click(mouse_x_, mouse_y_);
                else if (ev.button.button == SDL_BUTTON_RIGHT) on_secondary_click();
                break;
            }
            case SDL_MOUSEWHEEL:
                on_scroll(ev.wheel.y);
                break;

            case SDL_KEYDOWN:
                if (ev.key.repeat && ev.key.keysym.sym != SDLK_UP && ev.key.keysym.sym != SDLK_DOWN &&
                    ev.key.keysym.sym != SDLK_LEFT && ev.key.keysym.sym != SDLK_RIGHT) break;
                switch (ev.key.keysym.sym) {
                    case SDLK_RETURN: case SDLK_SPACE: case SDLK_z: on_action_confirm(); break;
                    case SDLK_ESCAPE: case SDLK_x: case SDLK_BACKSPACE: on_action_cancel(); break;
                    case SDLK_UP: case SDLK_w: on_action_nav(0, -1); break;
                    case SDLK_DOWN: case SDLK_s: on_action_nav(0, 1); break;
                    case SDLK_LEFT: case SDLK_a: on_action_nav(-1, 0); break;
                    case SDLK_RIGHT: case SDLK_d: on_action_nav(1, 0); break;
                    case SDLK_l: case SDLK_PAGEUP: on_action_backlog(); break;
                    case SDLK_f: case SDLK_LCTRL: case SDLK_RCTRL: on_action_skip_toggle(); break;
                    case SDLK_t: on_action_auto(); break;
                    case SDLK_h: on_action_hide_window(); break;
                    case SDLK_F5: on_action_quicksave(); break;
                    case SDLK_F9: on_action_quickload(); break;
                    case SDLK_m: on_action_menu(); break;
                    default: break;
                }
                break;

            case SDL_CONTROLLERBUTTONDOWN:
                // Select + Start quick exit (PortMaster convention)
                if (controller_ &&
                    SDL_GameControllerGetButton(controller_, SDL_CONTROLLER_BUTTON_BACK) &&
                    SDL_GameControllerGetButton(controller_, SDL_CONTROLLER_BUTTON_START)) {
                    running_ = false;
                    break;
                }
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_A:
                        if (mouse_visible_ && hovered_id_ >= 0) on_primary_click(mouse_x_, mouse_y_);
                        else on_action_confirm();
                        break;
                    case SDL_CONTROLLER_BUTTON_B: on_action_cancel(); break;
                    case SDL_CONTROLLER_BUTTON_X: on_action_backlog(); break;
                    case SDL_CONTROLLER_BUTTON_Y: on_action_auto(); break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: on_action_skip_toggle(); break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: on_action_hide_window(); break;
                    case SDL_CONTROLLER_BUTTON_START: on_action_menu(); break;
                    case SDL_CONTROLLER_BUTTON_BACK:
                        virtual_mouse_enabled_ = !virtual_mouse_enabled_;
                        mouse_visible_ = virtual_mouse_enabled_;
                        toast_msg_ = virtual_mouse_enabled_ ? "Virtual Mouse: ON" : "Virtual Mouse: OFF";
                        toast_timer_ = 1.5f;
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: mouse_visible_ = false; on_action_nav(0, -1); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: mouse_visible_ = false; on_action_nav(0, 1); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: mouse_visible_ = false; on_action_nav(-1, 0); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: mouse_visible_ = false; on_action_nav(1, 0); break;
                    default: break;
                }
                break;
        }
    }
}

// ---------------- Automated Test Script Harness ----------------
void GameEngine::load_test_script(const fs::path& path) {
    std::string txt = read_file_text(path);
    std::istringstream iss(txt);
    std::string line;
    while (std::getline(iss, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        TestAction act;
        ls >> act.delay_sec >> act.cmd;
        if (act.cmd == "click" || act.cmd == "move" || act.cmd == "stick") {
            ls >> act.x >> act.y;
        } else {
            std::getline(ls, act.arg);
            act.arg = trim(act.arg);
        }
        test_actions_.push_back(std::move(act));
    }
    std::fprintf(stderr, "[Test] Loaded %zu test actions from %s\n", test_actions_.size(), path.c_str());
}

static std::string ui_state_name(UIState st) {
    switch (st) {
        case UIState::Normal: return "Normal";
        case UIState::LanguagePrompt: return "LanguagePrompt";
        case UIState::TitleScreen: return "TitleScreen";
        case UIState::ChapterPreview: return "ChapterPreview";
        case UIState::InGameMenu: return "InGameMenu";
        case UIState::SaveLoad: return "SaveLoad";
        case UIState::Config: return "Config";
        case UIState::Backlog: return "Backlog";
        case UIState::Choice: return "Choice";
        case UIState::Tips: return "Tips";
        case UIState::ChapterScreen: return "ChapterScreen";
        case UIState::Extras: return "Extras";
        case UIState::FragmentList: return "FragmentList";
        case UIState::MusicRoom: return "MusicRoom";
        case UIState::Prompt: return "Prompt";
    }
    return "Unknown";
}

void GameEngine::step_test_script(float dt) {
    if (test_idx_ >= test_actions_.size()) return;
    test_wait_ += dt;
    while (test_idx_ < test_actions_.size() && test_wait_ >= test_actions_[test_idx_].delay_sec) {
        const TestAction& a = test_actions_[test_idx_++];
        test_wait_ = 0.f;
        std::fprintf(stderr, "[Test t=%.2fs state=%s] %s (%.0f,%.0f) %s\n",
                     total_time_, ui_state_name(current_ui()).c_str(), a.cmd.c_str(), a.x, a.y, a.arg.c_str());

        if (a.cmd == "move") {
            mouse_x_ = a.x; mouse_y_ = a.y; mouse_visible_ = true; mouse_idle_timer_ = 0.f; mouse_moved_this_frame_ = true;
        } else if (a.cmd == "click") {
            mouse_x_ = a.x; mouse_y_ = a.y; mouse_visible_ = true; mouse_idle_timer_ = 0.f;
            on_primary_click(a.x, a.y);
        } else if (a.cmd == "rclick") {
            on_secondary_click();
        } else if (a.cmd == "scroll") {
            on_scroll(std::atoi(a.arg.c_str()));
        } else if (a.cmd == "key") {
            if (a.arg == "confirm") on_action_confirm();
            else if (a.arg == "cancel") on_action_cancel();
            else if (a.arg == "up") on_action_nav(0, -1);
            else if (a.arg == "down") on_action_nav(0, 1);
            else if (a.arg == "left") on_action_nav(-1, 0);
            else if (a.arg == "right") on_action_nav(1, 0);
            else if (a.arg == "backlog") on_action_backlog();
            else if (a.arg == "auto") on_action_auto();
            else if (a.arg == "skip") on_action_skip_toggle();
            else if (a.arg == "hide") on_action_hide_window();
            else if (a.arg == "menu") on_action_menu();
            else if (a.arg == "quicksave") on_action_quicksave();
            else if (a.arg == "quickload") on_action_quickload();
        } else if (a.cmd == "dump") {
            render(); // ensure freshest frame
            bool ok = renderer_.save_framebuffer_png(a.arg);
            std::fprintf(stderr, "[Test] Dumped screenshot %s -> %s\n", a.arg.c_str(), ok ? "OK" : "FAIL");
            if (!ok) test_failures_++;
        } else if (a.cmd == "assert_state") {
            std::string cur = ui_state_name(current_ui());
            if (cur != a.arg) {
                std::fprintf(stderr, "[Test] ASSERT FAILED: expected state=%s, got=%s\n", a.arg.c_str(), cur.c_str());
                test_failures_++;
            } else {
                std::fprintf(stderr, "[Test] ASSERT OK: state=%s\n", cur.c_str());
            }
        } else if (a.cmd == "assert_text") {
            std::string cur = current_display_text();
            if (cur.find(a.arg) == std::string::npos) {
                std::fprintf(stderr, "[Test] ASSERT TEXT FAILED: '%s' not in '%s'\n", a.arg.c_str(), cur.c_str());
                test_failures_++;
            } else {
                std::fprintf(stderr, "[Test] ASSERT TEXT OK: found '%s'\n", a.arg.c_str());
            }
        } else if (a.cmd == "quit") {
            running_ = false;
            break;
        }
    }
}

} // namespace higu
