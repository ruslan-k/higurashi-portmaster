#pragma once

#include "asset_manager.h"
#include "audio.h"
#include "renderer.h"
#include "script.h"
#include <SDL.h>

namespace higu {

enum class UIState {
    Normal,
    LanguagePrompt,
    TitleScreen,
    ChapterPreview,
    InGameMenu,
    SaveLoad,
    Config,
    Backlog,
    Choice,
    Tips,
    ChapterScreen,
    Extras,
    FragmentList,
    MusicRoom,
    Prompt
};

struct SpriteLayer {
    bool in_use = false;
    bool persistent = false;
    int scene_owner = 0; // 0 = scene1, 1 = scene2, 2 = upper/both
    int priority = 0;
    bool is_bustshot = false;
    bool top_left_align = false;
    bool has_origin = false;
    float origin_x = 0.f, origin_y = 0.f;
    bool has_force_size = false;
    float force_w = 0.f, force_h = 0.f;

    std::string primary;
    std::string secondary;
    std::string mask;
    BlendShader shader = BlendShader::Normal;
    float fuzziness = 0.7f;
    float mask_dir = 1.f;
    bool fading_out = false;

    // Position / scale / angle / alpha / range tween state
    float x = 0.f, y = 0.f, z = 0.f, scale = 1.f, angle = 0.f;
    float alpha = 1.f, range = 1.f;

    // Active tween
    bool anim_pos = false;
    float sx = 0.f, sy = 0.f, sscale = 1.f, sangle = 0.f;
    float tx = 0.f, ty = 0.f, tscale = 1.f, tangle = 0.f;
    float pos_t = 0.f, pos_dur = 0.f;
    int ease_type = 0;

    bool anim_fade = false;
    float srange = 0.f, trange = 1.f;
    float salpha = 0.f, talpha = 1.f;
    float fade_t = 0.f, fade_dur = 0.f;
    bool hide_on_fade_done = false;

    void finish_all();
    void hide();
    void update(float dt);
};

struct ShakeState {
    bool active = false;
    float offset_x = 0.f, offset_y = 0.f;
    float last_x = 0.f, last_y = 0.f;
    float dest_x = 0.f, dest_y = 0.f;
    float intensity = 0.f;
    int attenuation = 0;
    int vector_type = 0;
    int remaining = 0;
    bool infinite = false;
    float speed = 0.05f;
    float timer = 0.f;
    bool half_swing = true;

    void start(float spd, int level, int atten, int vec, int loops);
    void stop();
    void update(float dt);
};

struct HistoryEntry {
    std::string speaker_en;
    std::string speaker_jp;
    std::string text_en;
    std::string text_jp;
};

struct SaveSlotMeta {
    bool exists = false;
    int slot = 0;
    std::string timestamp;
    std::string summary;
    std::string script;
    int line = 0;
};

struct CallFrame {
    std::string script_name;
    std::string block_name;
    int pc = 0;
    std::unordered_map<std::string, Value> locals;
    std::unordered_map<std::string, std::vector<Value>> local_arrays;
};

struct UIRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct TestAction {
    float delay_sec = 0.f;
    std::string cmd; // "click", "rclick", "move", "key", "gamepad", "stick", "wait", "dump", "assert_state", "quit"
    float x = 0.f, y = 0.f;
    std::string arg;
};

class GameEngine {
public:
    bool init(const fs::path& game_root, const fs::path& meta_dir, const std::string& force_ep,
              int win_w, int win_h, bool fullscreen, const std::string& start_script = {});
    void shutdown();

    void load_test_script(const fs::path& path);
    int run();

private:
    // Input
    void process_events();
    void handle_gamepad_analog(float dt);
    void on_primary_click(float vx, float vy);
    void on_secondary_click();
    void on_scroll(int delta_y);
    void on_action_confirm();
    void on_action_cancel();
    void on_action_nav(int dx, int dy);
    void on_action_backlog();
    void on_action_auto();
    void on_action_skip_toggle();
    void on_action_hide_window();
    void on_action_menu();
    void on_action_quicksave();
    void on_action_quickload();

    // Update & VM
    void update(float dt);
    void step_vm();
    const CompiledScript* get_script(const std::string& name);
    bool jump_to_script(const std::string& script, const std::string& block = "main");
    bool call_script(const std::string& script, const std::string& block = "main");
    void return_from_call();

    Value eval_expr(const Expr* e, CallFrame& frame);
    Value exec_call(const std::string& fn, const std::vector<const Expr*>& args, CallFrame& frame);
    Value eval_arg(const std::vector<const Expr*>& args, size_t idx, CallFrame& frame, Value def = Value::null());
    std::string eval_ident_or_str(const std::vector<const Expr*>& args, size_t idx, CallFrame& frame);

    // Scene & Layer helpers
    void draw_scene_transition(const std::string& bg, const std::string& mask, int style, int scroll_dir, float time);
    void finish_scene_transition();
    void render_scene_to_fbo(int scene_idx, const FBO& target);
    void render_layer(const SpriteLayer& l);
    void reset_viewport_zoom();
    SpriteLayer& get_layer(int id);
    void clear_scene_layers(int scene_idx);

    // Text system
    void push_output_line(const std::string& jp_name, const std::string& jp_text,
                          const std::string& en_name, const std::string& en_text, int mode, bool is_all);
    void clear_message();
    void finish_typing();
    void advance_text_or_wait();
    std::string current_display_text() const;

    // Flags & Saves
    int get_local_flag(const std::string& name) const;
    void set_local_flag(const std::string& name, int val);
    int get_global_flag(const std::string& name) const;
    void set_global_flag(const std::string& name, int val);
    std::vector<int> visible_tip_indices(int mode_override = -1) const;
    void load_globals();
    void save_globals();
    void take_save_snapshot(const std::string& custom_desc = "");
    bool save_to_slot(int slot);
    bool load_from_slot(int slot);
    void delete_save_slot(int slot);
    void refresh_save_slots();
    void apply_config_flags();

    // Rendering
    void render();
    void render_normal_text_ui();
    void render_bottom_bar();
    void render_language_prompt();
    void render_title_screen();
    void render_chapter_preview();
    void render_ingame_menu();
    void render_saveload();
    void render_config();
    void render_backlog();
    void render_choices();
    void render_tips();
    void render_chapter_screen();
    void render_extras();
    void render_fragments();
    void render_music_room();
    void render_prompt();
    void render_cursor();

    // Automated test driver
    void step_test_script(float dt);

    // Core subsystems
    SDL_Window* window_ = nullptr;
    SDL_GameController* controller_ = nullptr;
    AssetManager assets_;
    AudioEngine audio_;
    Renderer renderer_;
    bool running_ = true;

    // Dual scene FBOs + composite FBO (for FilmEffector)
    FBO fbo_scene_[2];
    FBO fbo_composite_;
    int active_scene_ = 0;
    std::string scene_bg_[2] = {"black", "black"};
    SpriteLayer layers_[64];
    SpriteLayer face_layer_;

    // Scene transition state
    bool scene_trans_active_ = false;
    float scene_trans_t_ = 0.f;
    float scene_trans_dur_ = 0.f;
    std::string scene_trans_mask_;
    float scene_trans_fuzz_ = 0.7f;
    int scene_trans_scroll_ = 0; // 0=none, 1=left, 2=right, 3=up, 4=down

    // Enlarge / Zoom viewport
    float zoom_x_ = 0.f, zoom_y_ = 0.f, zoom_w_ = 640.f, zoom_h_ = 480.f;
    bool zoom_anim_ = false;
    float szx_ = 0, szy_ = 0, szw_ = 640, szh_ = 480;
    float tzx_ = 0, tzy_ = 0, tzw_ = 640, tzh_ = 480;
    float zoom_t_ = 0, zoom_dur_ = 0;

    // Shake & FilmEffector
    ShakeState scene_shake_;
    ShakeState window_shake_;
    FilmEffectType film_type_ = FilmEffectType::None;
    Color film_color_{1, 1, 1, 1};
    float film_power_ = 0.f;
    float film_start_power_ = 0.f, film_target_power_ = 0.f;
    float film_t_ = 0.f, film_dur_ = 0.f;
    bool film_anim_ = false;
    bool film_remove_on_done_ = false;

    // Script VM state
    std::unordered_map<std::string, std::unique_ptr<CompiledScript>> script_cache_;
    std::vector<CallFrame> call_stack_;
    std::unordered_map<std::string, int> local_flags_;
    std::unordered_map<std::string, int> global_flags_;
    std::unordered_set<std::string> seen_cgs_;
    std::unordered_set<std::string> read_lines_;

    // Waits & Reading state
    float wait_timer_ = 0.f;
    bool wait_for_input_ = false;
    bool clear_on_input_ = false;
    bool can_input_ = true;
    bool can_save_ = true;
    bool can_load_ = true;
    bool can_skip_ = true;
    bool interface_visible_ = true;
    bool hide_text_window_ = false;
    bool msg_window_visible_ = false;
    float msg_window_alpha_ = 0.f;
    float msg_window_target_alpha_ = 0.f;
    float msg_window_fade_dur_ = 0.2f;

    bool is_skipping_ = false;
    bool is_auto_ = false;
    float auto_timer_ = 0.f;
    float skip_timer_ = 0.f;

    // Text state
    std::string text_en_, text_jp_;
    bool append_next_ = false;
    float typing_progress_ = 0.f; // visible chars
    int total_visible_chars_ = 0;
    bool is_typing_ = false;
    int override_text_speed_ = -1;
    int msg_align_ = 0; // 0=left, 1=center, 2=right (SetStyleOfMessageSwinging)
    int font_size_ = 18;
    Color text_color_{1, 1, 1, 1};
    Color name_color_{1, 1, 1, 1};
    std::string name_format_en_, name_format_jp_;
    float caret_blink_ = 0.f;

    std::vector<HistoryEntry> history_;
    int backlog_scroll_ = 0;

    // Settings
    bool use_english_ = true;
    bool use_new_art_ = true;
    int text_speed_ = 55;     // 0..100
    int auto_speed_ = 55;     // 0..100
    int window_opacity_ = 65; // 0..100
    int bgm_vol_pct_ = 60;
    int se_vol_pct_ = 60;
    int voice_vol_pct_ = 80;
    bool skip_unread_ = true;
    bool virtual_mouse_enabled_ = true;
    float virtual_mouse_speed_ = 360.f;

    // UI State Stack
    std::vector<UIState> ui_stack_;
    UIState current_ui() const { return ui_stack_.empty() ? UIState::Normal : ui_stack_.back(); }
    void push_ui(UIState st);
    void pop_ui();

    int ui_sel_ = 0;
    int saveload_mode_ = 0; // 0=Load, 1=Save
    int saveload_page_ = 0;
    bool saveload_from_title_ = false;
    std::vector<SaveSlotMeta> save_slots_;
    JsonVal last_snapshot_;
    bool has_snapshot_ = false;

    std::vector<std::string> choices_;
    int tips_mode_ = 0;
    std::string prompt_title_;
    std::function<void()> prompt_yes_;
    std::function<void()> prompt_no_;
    std::string toast_msg_;
    float toast_timer_ = 0.f;

    // Mouse + Virtual Mouse Cursor (in virtual coords 0..vw, 0..vh)
    float mouse_x_ = 320.f, mouse_y_ = 240.f;
    bool mouse_visible_ = false;
    float mouse_idle_timer_ = 0.f;
    bool mouse_moved_this_frame_ = false;
    bool l2_held_ = false, r2_held_ = false;

    // Clickable hitboxes rebuilt each frame for active UI
    struct HitItem {
        UIRect rect;
        int id = 0;
    };
    std::vector<HitItem> hit_items_;
    std::vector<HitItem> bottom_bar_hits_;
    int hovered_id_ = -1;

    // Automated test harness
    std::vector<TestAction> test_actions_;
    size_t test_idx_ = 0;
    float test_wait_ = 0.f;
    int test_failures_ = 0;
    float total_time_ = 0.f;
    uint64_t frame_count_ = 0;
};

} // namespace higu
