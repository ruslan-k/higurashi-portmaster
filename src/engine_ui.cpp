#include "engine.h"

namespace higu {

namespace {

std::string trim_snippet(const std::string& s, size_t max_len) {
    std::string out;
    size_t pos = 0;
    size_t count = 0;
    while (pos < s.size() && count < max_len) {
        if (s[pos] == '<') {
            size_t e = s.find('>', pos);
            if (e != std::string::npos && e - pos < 40) { pos = e + 1; continue; }
        }
        uint32_t cp = utf8_next(s, pos);
        if (cp == '\n' || cp == '\r') cp = ' ';
        utf8_append(out, cp);
        count++;
    }
    if (pos < s.size()) out += "...";
    return out;
}

} // namespace

// ---------------- Scene Rendering ----------------
void GameEngine::render_layer(const SpriteLayer& l) {
    if (!l.in_use || l.primary.empty()) return;
    const TextureHandle* t1 = renderer_.get_texture(l.primary);
    if (!t1) return;
    const TextureHandle* t2 = l.secondary.empty() ? nullptr : renderer_.get_texture(l.secondary);
    const TextureHandle* tm = l.mask.empty() ? nullptr : renderer_.get_texture(l.mask);

    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();

    // Match Layer.cs CreateMesh sizing: clamp height<=480, width<=640 preserving aspect ratio
    float draw_w = (float)t1->width;
    float draw_h = (float)t1->height;
    if (l.has_force_size) {
        draw_w = l.force_w;
        draw_h = l.force_h;
    } else {
        if (draw_h > 480.f) {
            float r = 480.f / draw_h;
            draw_h = 480.f;
            draw_w = std::round(draw_w * r);
        }
        if (draw_w > 640.f && draw_h > draw_w) {
            float r = 640.f / draw_w;
            draw_w = 640.f;
            draw_h = std::round(draw_h * r);
        }
    }

    draw_w *= l.scale;
    draw_h *= l.scale;

    float cx = vw * 0.5f + l.x;
    float cy = vh * 0.5f + l.y;
    if (l.has_origin) {
        cx += (draw_w * 0.5f - l.origin_x * l.scale);
        cy += (draw_h * 0.5f - l.origin_y * l.scale);
    } else if (l.top_left_align) {
        cx += draw_w * 0.5f;
        cy += draw_h * 0.5f;
    }

    renderer_.draw_quad(t1->id, t2 ? t2->id : 0, tm ? tm->id : 0,
                        cx, cy, draw_w, draw_h, l.angle,
                        l.alpha, l.range, l.fuzziness, l.mask_dir, l.shader);
}

void GameEngine::render_scene_to_fbo(int scene_idx, const FBO& target) {
    renderer_.bind_fbo(&target);
    renderer_.clear(0.f, 0.f, 0.f, 1.f);

    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();

    // Draw scene background
    if (!scene_bg_[scene_idx].empty()) {
        if (const TextureHandle* bg = renderer_.get_texture(scene_bg_[scene_idx])) {
            // Fit background nicely to virtual viewport
            float bw = vw, bh = vh;
            if (bg->width > 4 && bg->height > 4) {
                float asp = (float)bg->width / (float)bg->height;
                if (std::fabs(asp - vw / vh) > 0.05f) {
                    if (asp > vw / vh) { bh = vh; bw = vh * asp; }
                    else { bw = vw; bh = vw / asp; }
                }
            }
            renderer_.draw_quad(bg->id, 0, 0, vw * 0.5f, vh * 0.5f, bw, bh, 0.f, 1.f, 1.f, 0.7f, 1.f, BlendShader::Normal);
        }
    }

    // Collect and sort non-upper layers belonging to scene_idx by priority ascending
    std::vector<int> order;
    order.reserve(16);
    for (int i = 0; i < 64; i++) {
        if (layers_[i].in_use && !layers_[i].persistent && layers_[i].scene_owner == scene_idx) {
            order.push_back(i);
        }
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if (layers_[a].priority != layers_[b].priority) return layers_[a].priority < layers_[b].priority;
        return a < b;
    });
    for (int idx : order) render_layer(layers_[idx]);
}

void GameEngine::render() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();

    // 1. Render active scene (and previous scene if transitioning) into FBOs
    render_scene_to_fbo(active_scene_, fbo_scene_[active_scene_]);
    if (scene_trans_active_) {
        render_scene_to_fbo(1 - active_scene_, fbo_scene_[1 - active_scene_]);
    }

    // 2. Composite scenes + persistent upper layers into fbo_composite_
    renderer_.bind_fbo(&fbo_composite_);
    renderer_.clear(0.f, 0.f, 0.f, 1.f);

    // Apply zoom transform (EnlargeScreen) + shake offset
    float sx = vw / std::max(1.f, zoom_w_);
    float sy = vh / std::max(1.f, zoom_h_);
    float draw_w = vw * sx;
    float draw_h = vh * sy;
    float draw_x = -zoom_x_ * sx + scene_shake_.offset_x;
    float draw_y = -zoom_y_ * sy + scene_shake_.offset_y;

    if (scene_trans_active_) {
        float u = (scene_trans_dur_ <= 0.001f) ? 1.f : std::clamp(scene_trans_t_ / scene_trans_dur_, 0.f, 1.f);
        int old_idx = 1 - active_scene_;
        if (scene_trans_scroll_ != 0) {
            float ox = 0.f, oy = 0.f;
            if (scene_trans_scroll_ == 1) ox = -vw * u;
            else if (scene_trans_scroll_ == 2) ox = vw * u;
            else if (scene_trans_scroll_ == 3) oy = -vh * u;
            else oy = vh * u;
            renderer_.draw_fbo(fbo_scene_[old_idx], draw_x + ox, draw_y + oy, draw_w, draw_h, 1.f);
            float nx = (scene_trans_scroll_ == 1) ? vw * (1.f - u) : (scene_trans_scroll_ == 2 ? -vw * (1.f - u) : 0.f);
            float ny = (scene_trans_scroll_ == 3) ? vh * (1.f - u) : (scene_trans_scroll_ == 4 ? -vh * (1.f - u) : 0.f);
            renderer_.draw_fbo(fbo_scene_[active_scene_], draw_x + nx, draw_y + ny, draw_w, draw_h, 1.f);
        } else {
            renderer_.draw_fbo(fbo_scene_[old_idx], draw_x, draw_y, draw_w, draw_h, 1.f);
            GLuint mask_id = 0;
            if (!scene_trans_mask_.empty()) {
                if (const TextureHandle* mt = renderer_.get_texture(scene_trans_mask_)) mask_id = mt->id;
            }
            if (mask_id) {
                renderer_.draw_fbo(fbo_scene_[active_scene_], draw_x, draw_y, draw_w, draw_h, 1.f,
                                   mask_id, u, scene_trans_fuzz_, 1.f);
            } else {
                renderer_.draw_fbo(fbo_scene_[active_scene_], draw_x, draw_y, draw_w, draw_h, u);
            }
        }
    } else {
        renderer_.draw_fbo(fbo_scene_[active_scene_], draw_x, draw_y, draw_w, draw_h, 1.f);
    }

    // Persistent / upper layers (priority >= 32 or MakeLayerPersistent)
    std::vector<int> upper;
    for (int i = 0; i < 64; i++) {
        if (layers_[i].in_use && (layers_[i].persistent || layers_[i].scene_owner == 2)) upper.push_back(i);
    }
    std::sort(upper.begin(), upper.end(), [&](int a, int b) { return layers_[a].priority < layers_[b].priority; });
    for (int idx : upper) render_layer(layers_[idx]);

    // 3. Present fbo_composite_ to main screen with optional FilmEffector post-process
    renderer_.begin_frame();
    renderer_.draw_fbo(fbo_composite_, 0.f, 0.f, vw, vh, 1.f, 0, 1.f, 0.7f, 1.f,
                       film_type_, film_color_, film_power_);

    // 4. Render active UI state
    hit_items_.clear();
    bottom_bar_hits_.clear();

    if (current_ui() == UIState::Normal) {
        render_normal_text_ui();
    } else {
        // Keep text box dimly visible behind in-game overlays when appropriate
        if (current_ui() == UIState::InGameMenu || current_ui() == UIState::Choice || current_ui() == UIState::Prompt) {
            if (msg_window_alpha_ > 0.05f && !current_display_text().empty()) {
                render_normal_text_ui();
            }
        }
        switch (current_ui()) {
            case UIState::LanguagePrompt: render_language_prompt(); break;
            case UIState::TitleScreen:    render_title_screen(); break;
            case UIState::ChapterPreview: render_chapter_preview(); break;
            case UIState::InGameMenu:     render_ingame_menu(); break;
            case UIState::SaveLoad:       render_saveload(); break;
            case UIState::Config:         render_config(); break;
            case UIState::Backlog:        render_backlog(); break;
            case UIState::Choice:         render_choices(); break;
            case UIState::Tips:           render_tips(); break;
            case UIState::ChapterScreen:  render_chapter_screen(); break;
            case UIState::Extras:         render_extras(); break;
            case UIState::FragmentList:   render_fragments(); break;
            case UIState::MusicRoom:      render_music_room(); break;
            case UIState::Prompt:         render_prompt(); break;
            default: break;
        }
    }

    // Update hover state from mouse cursor
    hovered_id_ = -1;
    if (mouse_visible_) {
        for (const auto& h : hit_items_) {
            if (h.rect.contains(mouse_x_, mouse_y_)) {
                hovered_id_ = h.id;
                if (current_ui() != UIState::Normal) ui_sel_ = h.id;
                break;
            }
        }
    }

    // Toast notification
    if (toast_timer_ > 0.f && !toast_msg_.empty()) {
        float tw = renderer_.measure_line_width(toast_msg_, 14) + 24.f;
        float tx = (vw - tw) * 0.5f;
        float a = std::min(1.f, toast_timer_ * 2.f);
        renderer_.draw_rect(tx, 14.f, tw, 28.f, {0.06f, 0.08f, 0.14f, 0.88f * a});
        renderer_.draw_rect_outline(tx, 14.f, tw, 28.f, 1.5f, {0.75f, 0.25f, 0.25f, 0.9f * a});
        renderer_.draw_text(toast_msg_, tx + 12.f, 20.f, tw, 14, {1.f, 0.95f, 0.85f, a});
    }

    render_cursor();
    renderer_.end_frame();
}

void GameEngine::render_normal_text_ui() {
    if (hide_text_window_) return;
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();

    float alpha = msg_window_alpha_;
    std::string disp = current_display_text();
    if (alpha > 0.01f && !disp.empty()) {
        float bg_a = alpha * (0.25f + 0.65f * (window_opacity_ / 100.f));
        float ox = window_shake_.offset_x;
        float oy = window_shake_.offset_y;
        // Full-screen NVL translucent backdrop (classic Higurashi style)
        renderer_.draw_rect(14.f + ox, 12.f + oy, vw - 28.f, vh - 48.f, {0.02f, 0.03f, 0.06f, bg_a});
        renderer_.draw_rect_outline(14.f + ox, 12.f + oy, vw - 28.f, vh - 48.f, 1.f, {0.6f, 0.65f, 0.8f, 0.25f * alpha});

        int max_c = is_typing_ ? (int)typing_progress_ : -1;
        Color tc = text_color_;
        tc.a *= alpha;
        auto tm = renderer_.draw_text(disp, 32.f + ox, 26.f + oy, vw - 64.f, font_size_, tc, max_c, 3.f, true);

        // Blinking caret when waiting for input
        if (wait_for_input_ && !is_typing_ && ((int)(caret_blink_ * 2.5f) % 2 == 0)) {
            Color caret_col = clear_on_input_ ? Color{1.f, 0.45f, 0.35f, alpha} : Color{0.45f, 0.85f, 1.f, alpha};
            float cx = std::min(tm.end_x + 4.f, vw - 42.f);
            float cy = std::min(tm.end_y + 4.f, vh - 60.f);
            renderer_.draw_rect(cx, cy, 10.f, 10.f, caret_col);
        }
    }

    if (interface_visible_ && current_ui() == UIState::Normal && (msg_window_visible_ || can_save_)) {
        render_bottom_bar();
    }
}

void GameEngine::render_bottom_bar() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    float bar_y = vh - 30.f;
    renderer_.draw_rect(0.f, bar_y, vw, 30.f, {0.04f, 0.05f, 0.09f, 0.82f});
    renderer_.draw_rect(0.f, bar_y, vw, 1.f, {0.5f, 0.2f, 0.2f, 0.6f});

    struct Btn { int id; const char* label; bool active; };
    Btn btns[] = {
        {10, "Menu [B]", false},
        {11, "Save", false},
        {12, "Load", false},
        {13, "Q.Save", false},
        {14, "Q.Load", false},
        {15, "Log [X]", false},
        {16, is_auto_ ? "AUTO*" : "Auto [Y]", is_auto_},
        {17, is_skipping_ ? "SKIP*" : "Skip [R1]", is_skipping_},
        {18, "Hide [L1]", false},
    };
    float bx = 6.f;
    float bw = (vw - 12.f) / 9.f - 3.f;
    for (const auto& b : btns) {
        UIRect r{bx, bar_y + 4.f, bw, 22.f};
        bool hov = mouse_visible_ && r.contains(mouse_x_, mouse_y_);
        Color bg = b.active ? Color{0.65f, 0.18f, 0.18f, 0.9f}
                            : (hov ? Color{0.25f, 0.30f, 0.45f, 0.9f} : Color{0.10f, 0.12f, 0.18f, 0.85f});
        renderer_.draw_rect(r.x, r.y, r.w, r.h, bg);
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 1.f, hov ? Color{1, 0.85f, 0.6f, 1} : Color{0.35f, 0.38f, 0.48f, 0.7f});
        float tw = renderer_.measure_line_width(b.label, 11);
        renderer_.draw_text(b.label, r.x + (r.w - tw) * 0.5f, r.y + 5.f, r.w, 11, {0.95f, 0.95f, 0.98f, 1.f});
        bottom_bar_hits_.push_back(HitItem{r, b.id});
        bx += bw + 3.f;
    }
}

void GameEngine::render_language_prompt() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0, 0, 0, 0.65f});

    float pw = 360.f, ph = 180.f;
    float px = (vw - pw) * 0.5f, py = (vh - ph) * 0.5f;
    renderer_.draw_rect(px, py, pw, ph, {0.07f, 0.08f, 0.13f, 0.96f});
    renderer_.draw_rect_outline(px, py, pw, ph, 2.f, {0.75f, 0.22f, 0.22f, 0.95f});

    std::string hdr = "Select Language / 言語を選択";
    float hw = renderer_.measure_line_width(hdr, 16);
    renderer_.draw_text(hdr, px + (pw - hw) * 0.5f, py + 22.f, pw, 16, {1, 0.95f, 0.9f, 1});

    const char* opts[2] = {"English", "日本語 (Japanese)"};
    for (int i = 0; i < 2; i++) {
        UIRect r{px + 50.f, py + 66.f + i * 48.f, pw - 100.f, 36.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.62f, 0.16f, 0.18f, 0.95f} : Color{0.14f, 0.16f, 0.24f, 0.9f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 1.5f, sel ? Color{1, 0.85f, 0.6f, 1} : Color{0.4f, 0.45f, 0.55f, 0.8f});
        float tw = renderer_.measure_line_width(opts[i], 15);
        renderer_.draw_text(opts[i], r.x + (r.w - tw) * 0.5f, r.y + 9.f, r.w, 15, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_title_screen() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();

    // Clean vertical title buttons centered in lower half (leaving each chapter's own logo visible above)
    const char* labels_en[5] = {"Start New Game", "Load Game", "Config", "Extras / Tips", "Exit"};
    const char* labels_jp[5] = {"はじめから", "つづきから", "設定", "おまけ / TIPS", "終了"};
    float bw = 220.f, bh = 32.f, gap = 8.f;
    float bx = (vw - bw) * 0.5f;
    float by = vh - 5 * (bh + gap) - 24.f;

    for (int i = 0; i < 5; i++) {
        UIRect r{bx, by + i * (bh + gap), bw, bh};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.68f, 0.14f, 0.18f, 0.92f} : Color{0.05f, 0.07f, 0.12f, 0.82f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, sel ? 2.f : 1.f,
                                    sel ? Color{1.f, 0.86f, 0.62f, 1.f} : Color{0.6f, 0.65f, 0.75f, 0.6f});
        const char* lbl = use_english_ ? labels_en[i] : labels_jp[i];
        float tw = renderer_.measure_line_width(lbl, 15);
        renderer_.draw_text(lbl, r.x + (r.w - tw) * 0.5f, r.y + 8.f, r.w, 15, {1.f, 1.f, 1.f, 1.f});
        hit_items_.push_back(HitItem{r, i});
    }

    // Hint footer
    std::string hint = "D-Pad / Mouse / Stick: Navigate   A / Click: Select   Select: Toggle Cursor";
    float hw = renderer_.measure_line_width(hint, 11);
    renderer_.draw_rect(0.f, vh - 20.f, vw, 20.f, {0, 0, 0, 0.65f});
    renderer_.draw_text(hint, (vw - hw) * 0.5f, vh - 16.f, vw, 11, {0.82f, 0.84f, 0.9f, 0.9f});
}

void GameEngine::render_chapter_preview() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    float bw = 180.f, bh = 36.f;
    float y = vh - 72.f;

    const char* opts[2] = {use_english_ ? "Start Chapter" : "開始", use_english_ ? "Back to Title" : "戻る"};
    for (int i = 0; i < 2; i++) {
        UIRect r{vw * 0.5f - bw - 14.f + i * (bw + 28.f), y, bw, bh};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.68f, 0.15f, 0.18f, 0.95f} : Color{0.08f, 0.10f, 0.16f, 0.88f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 1.5f, sel ? Color{1, 0.88f, 0.65f, 1} : Color{0.55f, 0.6f, 0.7f, 0.8f});
        float tw = renderer_.measure_line_width(opts[i], 15);
        renderer_.draw_text(opts[i], r.x + (r.w - tw) * 0.5f, r.y + 9.f, r.w, 15, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_ingame_menu() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0, 0, 0, 0.55f});

    float pw = 280.f, ph = 396.f;
    float px = (vw - pw) * 0.5f, py = (vh - ph) * 0.5f;
    renderer_.draw_rect(px, py, pw, ph, {0.06f, 0.07f, 0.12f, 0.95f});
    renderer_.draw_rect_outline(px, py, pw, ph, 2.f, {0.72f, 0.2f, 0.22f, 0.9f});

    std::string title = use_english_ ? "Game Menu" : "メニュー";
    float tw0 = renderer_.measure_line_width(title, 16);
    renderer_.draw_text(title, px + (pw - tw0) * 0.5f, py + 12.f, pw, 16, {1, 0.92f, 0.82f, 1});

    std::vector<std::string> items = {
        "Resume",
        can_save_ ? "Save Game" : "Save Game (Locked)",
        can_load_ ? "Load Game" : "Load Game (Locked)",
        "Quick Save",
        "Quick Load",
        "Backlog (History)",
        "Config / Settings",
        std::string("Art: ") + (use_new_art_ ? "Modern (Steam/GOG)" : "Original (Classic)"),
        std::string("Language: ") + (use_english_ ? "English" : "日本語"),
        "Return to Title",
        "Exit Game"
    };
    for (int i = 0; i < (int)items.size(); i++) {
        UIRect r{px + 18.f, py + 42.f + i * 31.f, pw - 36.f, 27.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.62f, 0.16f, 0.18f, 0.95f} : Color{0.12f, 0.14f, 0.21f, 0.9f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 1.f, sel ? Color{1, 0.85f, 0.6f, 1} : Color{0.35f, 0.38f, 0.48f, 0.7f});
        float tw = renderer_.measure_line_width(items[i], 13);
        renderer_.draw_text(items[i], r.x + (r.w - tw) * 0.5f, r.y + 6.f, r.w, 13, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_saveload() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.03f, 0.04f, 0.07f, 0.92f});

    std::string hdr = (saveload_mode_ == 1 ? "SAVE GAME" : "LOAD GAME") +
                      std::string("  -  Page ") + std::to_string(saveload_page_ + 1) + "/6" +
                      (saveload_page_ == 5 ? " (Quick Saves)" : "");
    renderer_.draw_text(hdr, 24.f, 16.f, vw - 48.f, 16, {1, 0.9f, 0.75f, 1});

    // Page tabs (id 100..105)
    for (int p = 0; p < 6; p++) {
        UIRect tr{vw - 260.f + p * 40.f, 14.f, 36.f, 24.f};
        bool active = (p == saveload_page_);
        renderer_.draw_rect(tr.x, tr.y, tr.w, tr.h, active ? Color{0.68f, 0.18f, 0.2f, 1} : Color{0.14f, 0.16f, 0.22f, 1});
        std::string lbl = (p == 5) ? "QS" : ("P" + std::to_string(p + 1));
        renderer_.draw_text(lbl, tr.x + 8.f, tr.y + 5.f, tr.w, 12, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{tr, 100 + p});
    }

    int count = (saveload_page_ == 5) ? 3 : 6;
    int base = (saveload_page_ == 5) ? 30 : saveload_page_ * 6;
    for (int i = 0; i < count; i++) {
        const SaveSlotMeta& sm = save_slots_[(size_t)(base + i)];
        UIRect r{24.f, 52.f + i * 62.f, vw - 48.f, 54.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.38f, 0.14f, 0.18f, 0.95f} : Color{0.10f, 0.12f, 0.18f, 0.92f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, sel ? 2.f : 1.f,
                                    sel ? Color{1, 0.85f, 0.55f, 1} : Color{0.35f, 0.4f, 0.5f, 0.7f});

        std::string label = (sm.slot >= 100) ? ("Quick Save " + std::to_string(sm.slot - 99))
                                             : ("Slot " + std::to_string(sm.slot + 1));
        if (sm.exists) {
            renderer_.draw_text(label + "  [" + sm.timestamp + "]  (" + sm.script + ")",
                                r.x + 12.f, r.y + 8.f, r.w - 24.f, 13, {1, 0.92f, 0.75f, 1});
            renderer_.draw_text(trim_snippet(sm.summary, 66),
                                r.x + 12.f, r.y + 28.f, r.w - 24.f, 12, {0.88f, 0.9f, 0.95f, 1});
        } else {
            renderer_.draw_text(label + "  -  Empty", r.x + 12.f, r.y + 18.f, r.w - 24.f, 14, {0.55f, 0.58f, 0.65f, 1});
        }
        hit_items_.push_back(HitItem{r, i});
    }

    // Back button (id 99)
    UIRect br{24.f, vh - 44.f, 120.f, 30.f};
    renderer_.draw_rect(br.x, br.y, br.w, br.h, {0.16f, 0.18f, 0.25f, 1});
    renderer_.draw_rect_outline(br.x, br.y, br.w, br.h, 1.f, {0.6f, 0.65f, 0.75f, 0.8f});
    renderer_.draw_text("Back [B]", br.x + 28.f, br.y + 8.f, br.w, 13, {1, 1, 1, 1});
    hit_items_.push_back(HitItem{br, 99});

    renderer_.draw_text("Left/Right: Page   A/Click: Confirm   B/RClick: Back",
                        164.f, vh - 34.f, vw - 180.f, 12, {0.75f, 0.78f, 0.85f, 1});
}

void GameEngine::render_config() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.04f, 0.05f, 0.09f, 0.94f});

    renderer_.draw_text("Configuration / Settings", 28.f, 18.f, vw - 56.f, 18, {1, 0.92f, 0.78f, 1});

    struct Row { std::string label; std::string val; int pct; };
    std::vector<Row> rows = {
        {"Text Speed", std::to_string(text_speed_) + "%", text_speed_},
        {"Auto Speed", std::to_string(auto_speed_) + "%", auto_speed_},
        {"Window Opacity", std::to_string(window_opacity_) + "%", window_opacity_},
        {"BGM Volume", std::to_string(bgm_vol_pct_) + "%", bgm_vol_pct_},
        {"SE Volume", std::to_string(se_vol_pct_) + "%", se_vol_pct_},
        {"Voice Volume", std::to_string(voice_vol_pct_) + "%", voice_vol_pct_},
        {"Language", use_english_ ? "English" : "日本語 (Japanese)", -1},
        {"Art Style", use_new_art_ ? "Modern (Steam/GOG)" : "Original (Classic)", -1},
        {"Skip Unread Text", skip_unread_ ? "ON" : "OFF", -1},
        {"Virtual Mouse (Stick)", virtual_mouse_enabled_ ? "ON" : "OFF", -1},
        {"Back", "", -1}
    };

    for (int i = 0; i < (int)rows.size(); i++) {
        UIRect r{28.f, 52.f + i * 35.f, vw - 56.f, 30.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.42f, 0.14f, 0.18f, 0.95f} : Color{0.10f, 0.12f, 0.19f, 0.9f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 1.f, sel ? Color{1, 0.85f, 0.6f, 1} : Color{0.3f, 0.35f, 0.45f, 0.7f});
        renderer_.draw_text(rows[i].label, r.x + 12.f, r.y + 7.f, 240.f, 13, {1, 1, 1, 1});

        if (rows[i].pct >= 0) {
            float sx = r.x + 250.f, sw = 220.f;
            renderer_.draw_rect(sx, r.y + 10.f, sw, 10.f, {0.2f, 0.22f, 0.3f, 1});
            renderer_.draw_rect(sx, r.y + 10.f, sw * (rows[i].pct / 100.f), 10.f, {0.82f, 0.28f, 0.28f, 1});
            renderer_.draw_text(rows[i].val, sx + sw + 14.f, r.y + 7.f, 80.f, 13, {1, 0.95f, 0.85f, 1});
        } else if (!rows[i].val.empty()) {
            renderer_.draw_text("< " + rows[i].val + " >", r.x + 250.f, r.y + 7.f, 300.f, 13, {1, 0.92f, 0.7f, 1});
        }
        hit_items_.push_back(HitItem{r, i});
    }
    renderer_.draw_text("Left/Right or Click bar: Adjust   B/RClick: Save & Back",
                        28.f, vh - 24.f, vw - 56.f, 12, {0.75f, 0.78f, 0.85f, 1});
}

void GameEngine::render_backlog() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.03f, 0.04f, 0.08f, 0.94f});
    renderer_.draw_text("Backlog / Text History  (Up/Down or Wheel, B/RClick to close)",
                        20.f, 12.f, vw - 40.f, 14, {1, 0.9f, 0.72f, 1});

    int max_show = 7;
    int total = (int)history_.size();
    int start = std::max(0, total - max_show - backlog_scroll_);
    float y = 42.f;
    for (int i = start; i < std::min(total, start + max_show); i++) {
        const auto& h = history_[(size_t)i];
        std::string sp = use_english_ ? h.speaker_en : h.speaker_jp;
        std::string tx = use_english_ ? h.text_en : h.text_jp;
        renderer_.draw_rect(18.f, y, vw - 36.f, 54.f, {0.08f, 0.10f, 0.16f, 0.85f});
        std::string line = sp.empty() ? tx : ("[" + sp + "] " + tx);
        renderer_.draw_text(trim_snippet(line, 115), 26.f, y + 6.f, vw - 52.f, 13, {0.95f, 0.95f, 0.98f, 1});
        y += 59.f;
    }

    UIRect br{vw - 124.f, vh - 36.f, 104.f, 26.f};
    renderer_.draw_rect(br.x, br.y, br.w, br.h, {0.5f, 0.15f, 0.18f, 0.95f});
    renderer_.draw_text("Close [B]", br.x + 20.f, br.y + 6.f, br.w, 12, {1, 1, 1, 1});
    hit_items_.push_back(HitItem{br, 0});
}

void GameEngine::render_choices() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0, 0, 0, 0.45f});

    float bw = 420.f, bh = 42.f, gap = 14.f;
    float total_h = choices_.size() * (bh + gap);
    float sy = (vh - total_h) * 0.5f;
    for (int i = 0; i < (int)choices_.size(); i++) {
        UIRect r{(vw - bw) * 0.5f, sy + i * (bh + gap), bw, bh};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.68f, 0.16f, 0.2f, 0.96f} : Color{0.08f, 0.10f, 0.16f, 0.92f});
        renderer_.draw_rect_outline(r.x, r.y, r.w, r.h, 2.f, sel ? Color{1, 0.88f, 0.6f, 1} : Color{0.6f, 0.65f, 0.78f, 0.8f});
        float tw = renderer_.measure_line_width(choices_[(size_t)i], 15);
        renderer_.draw_text(choices_[(size_t)i], r.x + (r.w - tw) * 0.5f, r.y + 12.f, r.w - 16.f, 15, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_tips() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.04f, 0.05f, 0.09f, 0.95f});

    const auto& all_tips = assets_.chapter_meta().tips;
    auto vis = visible_tip_indices();
    std::string hdr = (tips_mode_ == 0)
        ? ("NEW TIPS  (" + std::to_string(vis.size()) + " unlocked — Select to read, B to return)")
        : ("TIPS  (Unlocked: " + std::to_string(vis.size()) + " / " + std::to_string(all_tips.size()) + " — Select to read, B to return)");
    renderer_.draw_text(hdr, 24.f, 16.f, vw - 48.f, 15, {1, 0.9f, 0.72f, 1});

    int max_show = 10;
    if (!vis.empty()) ui_sel_ = std::clamp(ui_sel_, 0, (int)vis.size() - 1);
    else ui_sel_ = 0;
    int offset = std::max(0, ui_sel_ - max_show + 1);
    for (int i = offset; i < std::min((int)vis.size(), offset + max_show); i++) {
        int row = i - offset;
        int tidx = vis[(size_t)i];
        UIRect r{24.f, 48.f + row * 36.f, vw - 48.f, 32.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.58f, 0.16f, 0.18f, 0.95f} : Color{0.10f, 0.12f, 0.18f, 0.9f});
        std::string nm = use_english_ ? all_tips[(size_t)tidx].title_en : all_tips[(size_t)tidx].title_jp;
        if (nm.empty()) nm = all_tips[(size_t)tidx].script;
        renderer_.draw_text(std::to_string(tidx + 1) + ". " + nm, r.x + 12.f, r.y + 8.f, r.w - 24.f, 13, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
    if (vis.empty()) {
        std::string empty_msg = (tips_mode_ == 0)
            ? "No new TIPS unlocked in this chapter."
            : "No TIPS unlocked yet. Progress through the story to unlock TIPS.";
        renderer_.draw_text(empty_msg, 24.f, 80.f, vw - 48.f, 15, {0.8f, 0.8f, 0.85f, 1});
    }

    UIRect br{24.f, vh - 42.f, 120.f, 28.f};
    renderer_.draw_rect(br.x, br.y, br.w, br.h, {0.18f, 0.2f, 0.28f, 1});
    renderer_.draw_text("Return [B]", br.x + 22.f, br.y + 7.f, br.w, 13, {1, 1, 1, 1});
    hit_items_.push_back(HitItem{br, 999});
}

void GameEngine::render_chapter_screen() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.03f, 0.04f, 0.08f, 0.9f});

    int ch = get_local_flag("ChapterNumber");
    std::string hdr = (ch > 0) ? ("End of Chapter " + std::to_string(ch) + " — Intermission")
                               : "End of Day / Chapter Intermission";
    float hw = renderer_.measure_line_width(hdr, 18);
    renderer_.draw_text(hdr, (vw - hw) * 0.5f, 64.f, vw, 18, {1, 0.92f, 0.78f, 1});

    int new_cnt = (int)visible_tip_indices(0).size();
    int all_cnt = (int)visible_tip_indices(1).size();
    std::string opts[5] = {
        "Continue to Next Chapter",
        "View New TIPS (" + std::to_string(new_cnt) + ")",
        "View Unlocked TIPS (" + std::to_string(all_cnt) + ")",
        "Save Game",
        "Return to Title",
    };
    for (int i = 0; i < 5; i++) {
        UIRect r{(vw - 280.f) * 0.5f, 124.f + i * 46.f, 280.f, 36.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.62f, 0.16f, 0.18f, 0.95f} : Color{0.12f, 0.14f, 0.22f, 0.9f});
        float tw = renderer_.measure_line_width(opts[i], 14);
        renderer_.draw_text(opts[i], r.x + (r.w - tw) * 0.5f, r.y + 9.f, r.w, 14, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_extras() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.03f, 0.04f, 0.08f, 0.92f});

    std::string hdr = "Extras & TIPS";
    float hw = renderer_.measure_line_width(hdr, 18);
    renderer_.draw_text(hdr, (vw - hw) * 0.5f, 70.f, vw, 18, {1, 0.92f, 0.78f, 1});

    int unlocked_global = (int)visible_tip_indices(2).size();
    int total_tips = (int)assets_.chapter_meta().tips.size();
    std::string opts[3] = {
        "View Unlocked TIPS (" + std::to_string(unlocked_global) + " / " + std::to_string(total_tips) + ")",
        "Music Room (Hou+)",
        "Return to Title"
    };
    for (int i = 0; i < 3; i++) {
        UIRect r{(vw - 290.f) * 0.5f, 140.f + i * 50.f, 290.f, 38.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.62f, 0.16f, 0.18f, 0.95f} : Color{0.12f, 0.14f, 0.22f, 0.9f});
        float tw = renderer_.measure_line_width(opts[i], 14);
        renderer_.draw_text(opts[i], r.x + (r.w - tw) * 0.5f, r.y + 10.f, r.w, 14, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_fragments() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.02f, 0.03f, 0.09f, 0.95f});
    renderer_.draw_text("Sea of Fragments (Kakera)  -  Select a Fragment", 24.f, 16.f, vw - 48.f, 16, {0.75f, 0.9f, 1.f, 1});

    const auto& frags = assets_.chapter_meta().fragments;
    int max_show = 10;
    int offset = std::max(0, ui_sel_ - max_show + 1);
    for (int i = offset; i < std::min((int)frags.size(), offset + max_show); i++) {
        int row = i - offset;
        UIRect r{24.f, 48.f + row * 36.f, vw - 48.f, 32.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.2f, 0.35f, 0.65f, 0.95f} : Color{0.08f, 0.11f, 0.2f, 0.9f});
        std::string nm = use_english_ ? frags[(size_t)i].title_en : frags[(size_t)i].title_jp;
        if (nm.empty()) nm = frags[(size_t)i].script;
        renderer_.draw_text(std::to_string(i + 1) + ". " + nm, r.x + 12.f, r.y + 8.f, r.w - 24.f, 13, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
    UIRect br{24.f, vh - 42.f, 120.f, 28.f};
    renderer_.draw_rect(br.x, br.y, br.w, br.h, {0.18f, 0.2f, 0.28f, 1});
    renderer_.draw_text("Return [B]", br.x + 22.f, br.y + 7.f, br.w, 13, {1, 1, 1, 1});
    hit_items_.push_back(HitItem{br, 999});
}

void GameEngine::render_music_room() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0.04f, 0.04f, 0.08f, 0.95f});
    renderer_.draw_text("Music Room  (A/Click: Play, B: Return)", 24.f, 16.f, vw - 48.f, 16, {1, 0.92f, 0.75f, 1});

    const auto& tracks = assets_.chapter_meta().music_room;
    int max_show = 10;
    int offset = std::max(0, ui_sel_ - max_show + 1);
    for (int i = offset; i < std::min((int)tracks.size(), offset + max_show); i++) {
        int row = i - offset;
        UIRect r{24.f, 48.f + row * 36.f, vw - 48.f, 32.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.58f, 0.18f, 0.22f, 0.95f} : Color{0.10f, 0.12f, 0.18f, 0.9f});
        std::string nm = use_english_ ? tracks[(size_t)i].name_en : tracks[(size_t)i].name_jp;
        if (nm.empty()) nm = tracks[(size_t)i].file;
        renderer_.draw_text(std::to_string(i + 1) + ". " + nm, r.x + 12.f, r.y + 8.f, r.w - 24.f, 13, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
    UIRect br{24.f, vh - 42.f, 120.f, 28.f};
    renderer_.draw_rect(br.x, br.y, br.w, br.h, {0.18f, 0.2f, 0.28f, 1});
    renderer_.draw_text("Return [B]", br.x + 22.f, br.y + 7.f, br.w, 13, {1, 1, 1, 1});
    hit_items_.push_back(HitItem{br, 999});
}

void GameEngine::render_prompt() {
    float vw = (float)renderer_.virtual_w();
    float vh = (float)renderer_.virtual_h();
    renderer_.draw_rect(0, 0, vw, vh, {0, 0, 0, 0.65f});

    float pw = 340.f, ph = 140.f;
    float px = (vw - pw) * 0.5f, py = (vh - ph) * 0.5f;
    renderer_.draw_rect(px, py, pw, ph, {0.07f, 0.08f, 0.13f, 0.96f});
    renderer_.draw_rect_outline(px, py, pw, ph, 2.f, {0.78f, 0.22f, 0.22f, 1});

    float tw = renderer_.measure_line_width(prompt_title_, 15);
    renderer_.draw_text(prompt_title_, px + (pw - tw) * 0.5f, py + 28.f, pw - 20.f, 15, {1, 0.95f, 0.9f, 1});

    const char* btns[2] = {"Yes", "No"};
    for (int i = 0; i < 2; i++) {
        UIRect r{px + 40.f + i * 140.f, py + 82.f, 120.f, 34.f};
        bool sel = (ui_sel_ == i);
        renderer_.draw_rect(r.x, r.y, r.w, r.h, sel ? Color{0.68f, 0.16f, 0.2f, 1} : Color{0.15f, 0.17f, 0.24f, 1});
        float bw = renderer_.measure_line_width(btns[i], 14);
        renderer_.draw_text(btns[i], r.x + (r.w - bw) * 0.5f, r.y + 9.f, r.w, 14, {1, 1, 1, 1});
        hit_items_.push_back(HitItem{r, i});
    }
}

void GameEngine::render_cursor() {
    if (!mouse_visible_) return;
    // Crisp high-visibility pointer cursor for real mouse & virtual analog-stick mouse
    float x = mouse_x_, y = mouse_y_;
    renderer_.draw_rect(x - 1.f, y - 1.f, 12.f, 12.f, {0.f, 0.f, 0.f, 0.85f});
    renderer_.draw_rect(x, y, 10.f, 10.f, {1.f, 0.95f, 0.8f, 0.95f});
    renderer_.draw_rect(x + 2.f, y + 2.f, 5.f, 5.f, {0.85f, 0.18f, 0.22f, 1.f});
}

// ---------------- UI Actions & Mouse Click Handling ----------------
void GameEngine::on_primary_click(float vx, float vy) {
    UIState st = current_ui();
    if (st == UIState::Normal) {
        // Check clickable bottom bar first
        if (interface_visible_ && !hide_text_window_) {
            for (const auto& h : bottom_bar_hits_) {
                if (h.rect.contains(vx, vy)) {
                    switch (h.id) {
                        case 10: on_action_menu(); return;
                        case 11:
                            if (can_save_) { saveload_mode_ = 1; saveload_from_title_ = false; refresh_save_slots(); push_ui(UIState::SaveLoad); }
                            return;
                        case 12:
                            if (can_load_) { saveload_mode_ = 0; saveload_from_title_ = false; refresh_save_slots(); push_ui(UIState::SaveLoad); }
                            return;
                        case 13: on_action_quicksave(); return;
                        case 14: on_action_quickload(); return;
                        case 15: on_action_backlog(); return;
                        case 16: on_action_auto(); return;
                        case 17: on_action_skip_toggle(); return;
                        case 18: on_action_hide_window(); return;
                    }
                }
            }
        }
        advance_text_or_wait();
        return;
    }

    // Check active UI hitboxes
    for (const auto& h : hit_items_) {
        if (h.rect.contains(vx, vy)) {
            if (st == UIState::SaveLoad) {
                if (h.id == 99) { pop_ui(); return; }
                if (h.id >= 100 && h.id <= 105) { saveload_page_ = h.id - 100; ui_sel_ = 0; return; }
            }
            if ((st == UIState::Tips || st == UIState::FragmentList || st == UIState::MusicRoom) && h.id == 999) {
                on_action_cancel();
                return;
            }
            if (st == UIState::Config && h.id >= 0 && h.id <= 5) {
                // Direct mouse click on slider bar sets exact percentage!
                float sx = h.rect.x + 250.f;
                float sw = 220.f;
                if (vx >= sx - 8.f && vx <= sx + sw + 8.f) {
                    int pct = std::clamp((int)std::lround((vx - sx) / sw * 100.f), 0, 100);
                    ui_sel_ = h.id;
                    if (h.id == 0) text_speed_ = pct;
                    else if (h.id == 1) auto_speed_ = pct;
                    else if (h.id == 2) window_opacity_ = pct;
                    else if (h.id == 3) bgm_vol_pct_ = pct;
                    else if (h.id == 4) se_vol_pct_ = pct;
                    else if (h.id == 5) voice_vol_pct_ = pct;
                    audio_.set_volumes(bgm_vol_pct_ / 100.f, se_vol_pct_ / 100.f, voice_vol_pct_ / 100.f, se_vol_pct_ / 100.f);
                    save_globals();
                    return;
                }
            }
            ui_sel_ = h.id;
            on_action_confirm();
            return;
        }
    }
}

void GameEngine::on_secondary_click() {
    on_action_cancel();
}

void GameEngine::on_scroll(int delta_y) {
    if (current_ui() == UIState::Normal && delta_y > 0) {
        on_action_backlog();
    } else if (current_ui() == UIState::Backlog) {
        int max_scroll = std::max(0, (int)history_.size() - 7);
        backlog_scroll_ = std::clamp(backlog_scroll_ + delta_y, 0, max_scroll);
    } else if (current_ui() == UIState::Normal && delta_y < 0) {
        advance_text_or_wait();
    }
}

void GameEngine::on_action_confirm() {
    UIState st = current_ui();
    if (st == UIState::Normal) {
        advance_text_or_wait();
        return;
    }

    if (st == UIState::LanguagePrompt) {
        bool en = (ui_sel_ == 0);
        set_global_flag("GLanguage", en ? 1 : 0);
        use_english_ = en;
        save_globals();
        pop_ui();
        return;
    }

    if (st == UIState::TitleScreen) {
        audio_.play_system("wa_038.ogg", 1);
        if (ui_sel_ == 0) { // Start
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            audio_.stop_all();
            audio_.play_system("wa_040.ogg", 0);
            pop_ui();
        } else if (ui_sel_ == 1) { // Load
            saveload_mode_ = 0;
            saveload_from_title_ = true;
            refresh_save_slots();
            push_ui(UIState::SaveLoad);
        } else if (ui_sel_ == 2) { // Config
            push_ui(UIState::Config);
        } else if (ui_sel_ == 3) { // Extras / Tips
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            set_local_flag("TipsMode", 1);
            pop_ui();
            audio_.fade_out_bgm(2, 0.8f);
            draw_scene_transition("black", "", 0, 0, 0.4f);
            // Jump to extras block so returning cleanly restarts Title instead of falling into ChapterPreview
            jump_to_script("flow", assets_.chapter_meta().extras_block);
        } else if (ui_sel_ == 4) { // Exit
            prompt_title_ = "Exit Higurashi?";
            prompt_yes_ = [this]() { running_ = false; };
            prompt_no_ = nullptr;
            push_ui(UIState::Prompt);
        }
        return;
    }

    if (st == UIState::ChapterPreview) {
        set_local_flag("LOCALWORK_NO_RESULT", ui_sel_ == 0 ? 1 : 0);
        pop_ui();
        return;
    }

    if (st == UIState::InGameMenu) {
        switch (ui_sel_) {
            case 0: pop_ui(); break;
            case 1:
                if (can_save_) { saveload_mode_ = 1; saveload_from_title_ = false; refresh_save_slots(); push_ui(UIState::SaveLoad); }
                break;
            case 2:
                if (can_load_) { saveload_mode_ = 0; saveload_from_title_ = false; refresh_save_slots(); push_ui(UIState::SaveLoad); }
                break;
            case 3: pop_ui(); on_action_quicksave(); break;
            case 4: pop_ui(); on_action_quickload(); break;
            case 5: pop_ui(); on_action_backlog(); break;
            case 6: push_ui(UIState::Config); break;
            case 7:
                set_global_flag("GArtStyle", use_new_art_ ? 0 : 1);
                save_globals();
                toast_msg_ = use_new_art_ ? "Art: Modern" : "Art: Original";
                toast_timer_ = 1.5f;
                break;
            case 8:
                set_global_flag("GLanguage", use_english_ ? 0 : 1);
                save_globals();
                toast_msg_ = use_english_ ? "Language: English" : "言語: 日本語";
                toast_timer_ = 1.5f;
                break;
            case 9:
                prompt_title_ = "Return to Title Screen?";
                prompt_yes_ = [this]() {
                    ui_stack_.clear();
                    audio_.stop_all();
                    for (int i = 0; i < 64; i++) layers_[i].hide();
                    clear_message();
                    wait_for_input_ = false;
                    wait_timer_ = 0.f;
                    jump_to_script("flow", "Title");
                };
                prompt_no_ = nullptr;
                push_ui(UIState::Prompt);
                break;
            case 10:
                prompt_title_ = "Exit Game?";
                prompt_yes_ = [this]() { running_ = false; };
                prompt_no_ = nullptr;
                push_ui(UIState::Prompt);
                break;
        }
        return;
    }

    if (st == UIState::SaveLoad) {
        int count = (saveload_page_ == 5) ? 3 : 6;
        int base = (saveload_page_ == 5) ? 30 : saveload_page_ * 6;
        if (ui_sel_ < 0 || ui_sel_ >= count) return;
        const SaveSlotMeta& sm = save_slots_[(size_t)(base + ui_sel_)];
        if (saveload_mode_ == 1) {
            if (save_to_slot(sm.slot)) pop_ui();
        } else {
            if (sm.exists) load_from_slot(sm.slot);
        }
        return;
    }

    if (st == UIState::Config) {
        if (ui_sel_ == 6) { set_global_flag("GLanguage", use_english_ ? 0 : 1); }
        else if (ui_sel_ == 7) { set_global_flag("GArtStyle", use_new_art_ ? 0 : 1); }
        else if (ui_sel_ == 8) { skip_unread_ = !skip_unread_; }
        else if (ui_sel_ == 9) { virtual_mouse_enabled_ = !virtual_mouse_enabled_; }
        else if (ui_sel_ == 10) { save_globals(); pop_ui(); return; }
        save_globals();
        return;
    }

    if (st == UIState::Backlog) {
        pop_ui();
        return;
    }

    if (st == UIState::Choice) {
        set_local_flag("SelectResult", std::clamp(ui_sel_, 0, std::max(0, (int)choices_.size() - 1)));
        pop_ui();
        return;
    }

    if (st == UIState::Tips) {
        const auto& tips = assets_.chapter_meta().tips;
        auto vis = visible_tip_indices();
        if (ui_sel_ >= 0 && ui_sel_ < (int)vis.size()) {
            int tidx = vis[(size_t)ui_sel_];
            std::string sc = tips[(size_t)tidx].script;
            msg_align_ = 0;
            is_skipping_ = false;
            is_auto_ = false;
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            pop_ui();
            call_script(sc, "main");
        } else {
            on_action_cancel();
        }
        return;
    }

    if (st == UIState::ChapterScreen) {
        if (ui_sel_ == 0) { // Continue
            set_local_flag("LOCALWORK_NO_RESULT", 0);
            pop_ui();
        } else if (ui_sel_ == 1) { // View New Tips
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            set_local_flag("TipsMode", 3);
            pop_ui();
        } else if (ui_sel_ == 2) { // View All Unlocked Tips (Local)
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            set_local_flag("TipsMode", 4);
            pop_ui();
        } else if (ui_sel_ == 3) { // Save
            saveload_mode_ = 1;
            refresh_save_slots();
            push_ui(UIState::SaveLoad);
        } else if (ui_sel_ == 4) { // Title
            ui_stack_.clear();
            audio_.stop_all();
            msg_align_ = 0;
            jump_to_script("flow", "Title");
        }
        return;
    }

    if (st == UIState::Extras) {
        if (ui_sel_ == 0) {
            set_local_flag("LOCALWORK_NO_RESULT", 1);
            set_local_flag("TipsMode", 5);
            pop_ui();
        } else if (ui_sel_ == 1) {
            push_ui(UIState::MusicRoom);
        } else {
            set_local_flag("LOCALWORK_NO_RESULT", 0);
            pop_ui();
        }
        return;
    }

    if (st == UIState::FragmentList) {
        const auto& frags = assets_.chapter_meta().fragments;
        if (ui_sel_ >= 0 && ui_sel_ < (int)frags.size()) {
            std::string sc = frags[(size_t)ui_sel_].script;
            pop_ui();
            call_script(sc, "main");
        } else {
            on_action_cancel();
        }
        return;
    }

    if (st == UIState::MusicRoom) {
        const auto& tracks = assets_.chapter_meta().music_room;
        if (ui_sel_ >= 0 && ui_sel_ < (int)tracks.size() && !tracks[(size_t)ui_sel_].file.empty()) {
            audio_.play_bgm(0, tracks[(size_t)ui_sel_].file, 1.f, 0.2f);
            toast_msg_ = "Playing: " + tracks[(size_t)ui_sel_].name_en;
            toast_timer_ = 2.5f;
        }
        return;
    }

    if (st == UIState::Prompt) {
        bool yes = (ui_sel_ == 0);
        auto fn_yes = std::move(prompt_yes_);
        auto fn_no = std::move(prompt_no_);
        pop_ui();
        if (yes && fn_yes) fn_yes();
        if (!yes && fn_no) fn_no();
        return;
    }
}

void GameEngine::on_action_cancel() {
    UIState st = current_ui();
    if (st == UIState::Normal) {
        if (hide_text_window_) { hide_text_window_ = false; return; }
        if (is_skipping_) { is_skipping_ = false; return; }
        if (is_auto_) { is_auto_ = false; return; }
        push_ui(UIState::InGameMenu);
        return;
    }
    if (st == UIState::TitleScreen) return;
    if (st == UIState::LanguagePrompt) {
        set_global_flag("GLanguage", 1);
        use_english_ = true;
        pop_ui();
        return;
    }
    if (st == UIState::ChapterPreview) {
        set_local_flag("LOCALWORK_NO_RESULT", 0);
        pop_ui();
        return;
    }
    if (st == UIState::Tips) {
        if (tips_mode_ == 0 || tips_mode_ == 1) {
            set_local_flag("TipsMode", 2); // return to ChapterScreen
            set_local_flag("LOCALWORK_NO_RESULT", 1);
        } else if (tips_mode_ == 2) {
            set_local_flag("TipsMode", 1); // return to Extras
            set_local_flag("LOCALWORK_NO_RESULT", 1);
        } else {
            set_local_flag("LOCALWORK_NO_RESULT", 0);
        }
        pop_ui();
        return;
    }
    if (st == UIState::Extras || st == UIState::ChapterScreen || st == UIState::FragmentList) {
        set_local_flag("LOCALWORK_NO_RESULT", 0);
        pop_ui();
        return;
    }
    if (st == UIState::Config) {
        save_globals();
        pop_ui();
        return;
    }
    pop_ui();
}

void GameEngine::on_action_nav(int dx, int dy) {
    UIState st = current_ui();
    if (st == UIState::Normal) {
        if (dy < 0) on_action_backlog();
        else if (dy > 0) advance_text_or_wait();
        return;
    }
    if (st == UIState::Backlog) {
        int max_scroll = std::max(0, (int)history_.size() - 7);
        backlog_scroll_ = std::clamp(backlog_scroll_ - dy, 0, max_scroll);
        return;
    }
    if (st == UIState::SaveLoad) {
        if (dx != 0) {
            saveload_page_ = (saveload_page_ + dx + 6) % 6;
            ui_sel_ = 0;
        }
        int cnt = (saveload_page_ == 5) ? 3 : 6;
        if (dy != 0) ui_sel_ = (ui_sel_ + dy + cnt) % cnt;
        return;
    }
    if (st == UIState::Config) {
        int cnt = 11;
        if (dy != 0) ui_sel_ = (ui_sel_ + dy + cnt) % cnt;
        if (dx != 0) {
            int step = dx * 5;
            if (ui_sel_ == 0) text_speed_ = std::clamp(text_speed_ + step, 0, 100);
            else if (ui_sel_ == 1) auto_speed_ = std::clamp(auto_speed_ + step, 0, 100);
            else if (ui_sel_ == 2) window_opacity_ = std::clamp(window_opacity_ + step, 0, 100);
            else if (ui_sel_ == 3) bgm_vol_pct_ = std::clamp(bgm_vol_pct_ + step, 0, 100);
            else if (ui_sel_ == 4) se_vol_pct_ = std::clamp(se_vol_pct_ + step, 0, 100);
            else if (ui_sel_ == 5) voice_vol_pct_ = std::clamp(voice_vol_pct_ + step, 0, 100);
            else if (ui_sel_ == 6) set_global_flag("GLanguage", use_english_ ? 0 : 1);
            else if (ui_sel_ == 7) set_global_flag("GArtStyle", use_new_art_ ? 0 : 1);
            else if (ui_sel_ == 8) skip_unread_ = !skip_unread_;
            else if (ui_sel_ == 9) virtual_mouse_enabled_ = !virtual_mouse_enabled_;
            audio_.set_volumes(bgm_vol_pct_ / 100.f, se_vol_pct_ / 100.f, voice_vol_pct_ / 100.f, se_vol_pct_ / 100.f);
            save_globals();
        }
        return;
    }
    if (st == UIState::ChapterPreview || st == UIState::Prompt) {
        if (dx != 0 || dy != 0) ui_sel_ = 1 - ui_sel_;
        return;
    }

    int count = 1;
    switch (st) {
        case UIState::LanguagePrompt: count = 2; break;
        case UIState::TitleScreen: count = 5; break;
        case UIState::InGameMenu: count = 11; break;
        case UIState::Choice: count = std::max(1, (int)choices_.size()); break;
        case UIState::Tips: count = std::max(1, (int)visible_tip_indices().size()); break;
        case UIState::ChapterScreen: count = 5; break;
        case UIState::Extras: count = 3; break;
        case UIState::FragmentList: count = std::max(1, (int)assets_.chapter_meta().fragments.size()); break;
        case UIState::MusicRoom: count = std::max(1, (int)assets_.chapter_meta().music_room.size()); break;
        default: break;
    }
    if (dy != 0) ui_sel_ = (ui_sel_ + dy + count) % count;
}

void GameEngine::on_action_backlog() {
    if (current_ui() == UIState::Backlog) { pop_ui(); return; }
    if (current_ui() == UIState::Normal && !history_.empty()) {
        backlog_scroll_ = 0;
        push_ui(UIState::Backlog);
    }
}

void GameEngine::on_action_auto() {
    if (current_ui() != UIState::Normal) return;
    is_auto_ = !is_auto_;
    if (is_auto_) is_skipping_ = false;
    toast_msg_ = is_auto_ ? "Auto-Read: ON" : "Auto-Read: OFF";
    toast_timer_ = 1.5f;
}

void GameEngine::on_action_skip_toggle() {
    if (current_ui() != UIState::Normal || !can_skip_) return;
    is_skipping_ = !is_skipping_;
    if (is_skipping_) is_auto_ = false;
    toast_msg_ = is_skipping_ ? "Skip: ON" : "Skip: OFF";
    toast_timer_ = 1.5f;
}

void GameEngine::on_action_hide_window() {
    if (current_ui() != UIState::Normal) return;
    hide_text_window_ = !hide_text_window_;
}

void GameEngine::on_action_menu() {
    if (current_ui() == UIState::InGameMenu) pop_ui();
    else if (current_ui() == UIState::Normal) push_ui(UIState::InGameMenu);
}

void GameEngine::on_action_quicksave() {
    if (!can_save_ || current_ui() != UIState::Normal) return;
    int q = get_global_flag("GQsaveNum");
    q = (q + 1) % 3;
    set_global_flag("GQsaveNum", q);
    save_to_slot(100 + q);
}

void GameEngine::on_action_quickload() {
    if (!can_load_) return;
    int q = get_global_flag("GQsaveNum");
    if (!load_from_slot(100 + q)) {
        for (int i = 0; i < 3; i++) {
            if (load_from_slot(100 + i)) return;
        }
        toast_msg_ = "No Quick Save found";
        toast_timer_ = 1.5f;
    }
}

} // namespace higu
