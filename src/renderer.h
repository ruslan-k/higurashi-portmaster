#pragma once

#include "asset_manager.h"
#include <GLES2/gl2.h>
#include <SDL.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <list>

namespace higu {

struct TextureHandle {
    GLuint id = 0;
    int width = 0;
    int height = 0;
    size_t bytes = 0;
};

struct GlyphInfo {
    GLuint tex = 0;
    int w = 0, h = 0;
    int bearing_x = 0, bearing_y = 0;
    int advance = 0;
};

enum class BlendShader {
    Normal = 0,
    Crossfade = 1,
    Masked = 2,
    MaskedCrossfade = 3,
    Multiply = 4
};

enum class FilmEffectType {
    None = -1,
    ColorMix = 0,     // 0 or 1
    DrainColor = 2,   // grayscale/sepia mix
    Negative = 3,
    HorizontalBlur = 10,
    GaussianBlur = 12
};

struct FBO {
    GLuint fbo = 0;
    GLuint tex = 0;
    int w = 0, h = 0;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool init(SDL_Window* win, const AssetManager* assets, int virtual_w = 640, int virtual_h = 480);
    void shutdown();

    void set_virtual_size(int vw, int vh);
    int virtual_w() const { return vw_; }
    int virtual_h() const { return vh_; }
    void get_viewport(int& x, int& y, int& w, int& h) const { x = vp_x_; y = vp_y_; w = vp_w_; h = vp_h_; }
    void window_to_virtual(int wx, int wy, float& vx, float& vy) const;

    // Texture cache (LRU bounded for 1GB RAM R36S)
    const TextureHandle* get_texture(const std::string& name);
    void clear_texture_cache();
    size_t texture_cache_bytes() const { return cache_bytes_; }

    // Frame / FBO control
    void begin_frame();
    void end_frame();
    bool create_fbo(FBO& fbo, int w, int h);
    void destroy_fbo(FBO& fbo);
    void bind_fbo(const FBO* fbo); // nullptr = main screen viewport

    // Drawing in virtual space: origin (0,0) = top-left, (vw, vh) = bottom-right
    void clear(float r, float g, float b, float a = 1.f);
    void draw_rect(float x, float y, float w, float h, Color col);
    void draw_rect_outline(float x, float y, float w, float h, float thick, Color col);

    // Draw texture quad with full Higurashi shader support
    void draw_quad(GLuint tex1, GLuint tex2, GLuint mask_tex,
                   float cx, float cy, float w, float h,
                   float angle_deg, float alpha, float range,
                   float fuzziness, float direction,
                   BlendShader shader, Color tint = {1, 1, 1, 1},
                   bool flip_y = false);

    // Blit an FBO onto current target with optional mask/fade/scroll/film effect
    void draw_fbo(const FBO& src, float x, float y, float w, float h,
                  float alpha, GLuint mask_tex = 0, float range = 1.f,
                  float fuzziness = 0.7f, float direction = 1.f,
                  FilmEffectType film = FilmEffectType::None,
                  Color film_color = {1, 1, 1, 1}, float film_power = 0.f);

    // Text rendering (UTF-8 + inline <color=#RRGGBB>, <b>, <size=...> markup)
    struct TextMetrics {
        float end_x = 0.f;
        float end_y = 0.f;
        int line_count = 1;
    };
    TextMetrics draw_text(const std::string& utf8, float x, float y, float max_w,
                          int pixel_size, Color base_color, int max_chars = -1,
                          float line_spacing_extra = 2.f, bool shadow = true,
                          bool measure_only = false);
    float measure_line_width(const std::string& utf8, int pixel_size);

    // Screenshot capture of the live GLES2 framebuffer (for save thumbnails & automated tests)
    bool save_framebuffer_png(const fs::path& path);

private:
    GLuint compile_shader(GLenum type, const char* src);
    GLuint link_program(const char* vs, const char* fs);
    const GlyphInfo* get_glyph(uint32_t cp, int pixel_size);
    void evict_lru_if_needed();

    SDL_Window* win_ = nullptr;
    SDL_GLContext gl_ctx_ = nullptr;
    const AssetManager* assets_ = nullptr;

    int vw_ = 640, vh_ = 480;
    int win_w_ = 640, win_h_ = 480;
    int vp_x_ = 0, vp_y_ = 0, vp_w_ = 640, vp_h_ = 480;
    int target_w_ = 640, target_h_ = 480;

    GLuint prog_basic_ = 0;
    GLuint prog_crossfade_ = 0;
    GLuint prog_masked_ = 0;
    GLuint prog_masked_crossfade_ = 0;
    GLuint prog_film_ = 0;
    GLuint prog_glyph_ = 0;
    GLuint vbo_ = 0;
    GLuint white_tex_ = 0;

    // LRU texture cache
    struct CacheNode {
        std::string key;
        TextureHandle tex;
    };
    std::list<CacheNode> lru_;
    std::unordered_map<std::string, std::list<CacheNode>::iterator> tex_map_;
    size_t cache_bytes_ = 0;
    size_t max_cache_bytes_ = 96 * 1024 * 1024; // 96 MB budget (safe for R36S 1GB RAM)

    // FreeType2 fonts (primary + CJK fallback)
    FT_Library ft_ = nullptr;
    std::vector<FT_Face> faces_;
    struct GlyphKey {
        uint32_t cp;
        int sz;
        bool operator==(const GlyphKey& o) const { return cp == o.cp && sz == o.sz; }
    };
    struct GlyphKeyHash {
        size_t operator()(const GlyphKey& k) const { return ((size_t)k.cp << 8) ^ (size_t)k.sz; }
    };
    std::unordered_map<GlyphKey, GlyphInfo, GlyphKeyHash> glyphs_;
};

} // namespace higu
