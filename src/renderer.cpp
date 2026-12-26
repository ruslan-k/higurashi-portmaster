#include "renderer.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#pragma GCC diagnostic pop

namespace higu {

namespace {

const char* kVertSrc = R"(
attribute vec2 a_pos;
attribute vec2 a_uv;
varying vec2 v_uv;
void main() {
    v_uv = a_uv;
    gl_Position = vec4(a_pos, 0.0, 1.0);
}
)";

const char* kFragBasic = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform vec4 u_color;
void main() {
    vec4 c = texture2D(u_tex1, v_uv) * u_color;
    gl_FragColor = c;
}
)";

const char* kFragCrossfade = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform sampler2D u_tex2;
uniform float u_range;
uniform vec4 u_color;
void main() {
    vec4 c1 = texture2D(u_tex1, v_uv);
    vec4 c2 = texture2D(u_tex2, v_uv);
    vec4 c = mix(c2, c1, clamp(u_range, 0.0, 1.0));
    gl_FragColor = vec4(c.rgb * u_color.rgb, c.a * u_color.a);
}
)";

// Authentic Higurashi mask wipe shader:
// mask brightness [0..1] compared against u_range with u_fuzziness and u_direction (1=in, 0=out)
const char* kFragMasked = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform sampler2D u_mask;
uniform float u_range;
uniform float u_fuzz;
uniform float u_dir;
uniform vec4 u_color;
void main() {
    vec4 c = texture2D(u_tex1, v_uv);
    float m = texture2D(u_mask, v_uv).r;
    float fuzz = max(u_fuzz, 0.01);
    float r = clamp(u_range, 0.0, 1.0);
    // Map r in [0,1] across [-fuzz, 1+fuzz] so r=0 is fully hidden and r=1 is fully shown
    float edge = r * (1.0 + fuzz) - fuzz * 0.5;
    float a = clamp((edge - m) / fuzz + 0.5, 0.0, 1.0);
    if (u_dir < 0.5) a = 1.0 - a;
    gl_FragColor = vec4(c.rgb * u_color.rgb, c.a * u_color.a * a);
}
)";

const char* kFragMaskedCrossfade = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform sampler2D u_tex2;
uniform sampler2D u_mask;
uniform float u_range;
uniform float u_fuzz;
uniform vec4 u_color;
void main() {
    vec4 c1 = texture2D(u_tex1, v_uv);
    vec4 c2 = texture2D(u_tex2, v_uv);
    float m = texture2D(u_mask, v_uv).r;
    float fuzz = max(u_fuzz, 0.01);
    float r = clamp(u_range, 0.0, 1.0);
    float edge = r * (1.0 + fuzz) - fuzz * 0.5;
    float a = clamp((edge - m) / fuzz + 0.5, 0.0, 1.0);
    vec4 c = mix(c2, c1, a);
    gl_FragColor = vec4(c.rgb * u_color.rgb, c.a * u_color.a);
}
)";

const char* kFragFilm = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform int u_mode;      // 0=ColorMix, 2=DrainColor, 3=Negative, 10=HBlur, 12=GBlur
uniform vec4 u_film_col;
uniform float u_power;
uniform vec2 u_texel;
void main() {
    vec4 c = texture2D(u_tex1, v_uv);
    float p = clamp(u_power, 0.0, 1.0);
    if (u_mode == 0 || u_mode == 1) {
        c.rgb = mix(c.rgb, u_film_col.rgb, p * 0.75);
    } else if (u_mode == 2) {
        float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));
        vec3 tinted = vec3(lum) * u_film_col.rgb;
        c.rgb = mix(c.rgb, tinted, p);
    } else if (u_mode == 3) {
        c.rgb = mix(c.rgb, vec3(1.0) - c.rgb, p);
    } else if (u_mode == 10) {
        vec3 acc = c.rgb * 0.28;
        float stepx = u_texel.x * (1.0 + p * 6.0);
        acc += texture2D(u_tex1, v_uv + vec2(stepx, 0.0)).rgb * 0.22;
        acc += texture2D(u_tex1, v_uv - vec2(stepx, 0.0)).rgb * 0.22;
        acc += texture2D(u_tex1, v_uv + vec2(stepx * 2.0, 0.0)).rgb * 0.14;
        acc += texture2D(u_tex1, v_uv - vec2(stepx * 2.0, 0.0)).rgb * 0.14;
        c.rgb = mix(c.rgb, acc, p);
    } else if (u_mode == 12) {
        vec2 s = u_texel * (1.0 + p * 4.0);
        vec3 acc = c.rgb * 0.25;
        acc += texture2D(u_tex1, v_uv + vec2(s.x, 0.0)).rgb * 0.125;
        acc += texture2D(u_tex1, v_uv - vec2(s.x, 0.0)).rgb * 0.125;
        acc += texture2D(u_tex1, v_uv + vec2(0.0, s.y)).rgb * 0.125;
        acc += texture2D(u_tex1, v_uv - vec2(0.0, s.y)).rgb * 0.125;
        acc += texture2D(u_tex1, v_uv + vec2(s.x, s.y)).rgb * 0.0625;
        acc += texture2D(u_tex1, v_uv + vec2(-s.x, s.y)).rgb * 0.0625;
        acc += texture2D(u_tex1, v_uv + vec2(s.x, -s.y)).rgb * 0.0625;
        acc += texture2D(u_tex1, v_uv + vec2(-s.x, -s.y)).rgb * 0.0625;
        c.rgb = mix(c.rgb, acc, p);
    }
    gl_FragColor = c;
}
)";

const char* kFragGlyph = R"(
precision mediump float;
varying vec2 v_uv;
uniform sampler2D u_tex1;
uniform vec4 u_color;
void main() {
    float a = texture2D(u_tex1, v_uv).a;
    gl_FragColor = vec4(u_color.rgb, u_color.a * a);
}
)";

} // namespace

Renderer::~Renderer() {
    shutdown();
}

GLuint Renderer::compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[Renderer] Shader compile error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint Renderer::link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_uv");
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[Renderer] Program link error: %s\n", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

bool Renderer::init(SDL_Window* win, const AssetManager* assets, int virtual_w, int virtual_h) {
    win_ = win;
    assets_ = assets;
    vw_ = virtual_w;
    vh_ = virtual_h;

    gl_ctx_ = SDL_GL_CreateContext(win);
    if (!gl_ctx_) {
        std::fprintf(stderr, "[Renderer] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_SetSwapInterval(1);

    std::fprintf(stderr, "[Renderer] GL_VENDOR=%s GL_RENDERER=%s GL_VERSION=%s\n",
                 glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));

    prog_basic_ = link_program(kVertSrc, kFragBasic);
    prog_crossfade_ = link_program(kVertSrc, kFragCrossfade);
    prog_masked_ = link_program(kVertSrc, kFragMasked);
    prog_masked_crossfade_ = link_program(kVertSrc, kFragMaskedCrossfade);
    prog_film_ = link_program(kVertSrc, kFragFilm);
    prog_glyph_ = link_program(kVertSrc, kFragGlyph);
    if (!prog_basic_ || !prog_crossfade_ || !prog_masked_ || !prog_masked_crossfade_ || !prog_film_ || !prog_glyph_) {
        return false;
    }

    glGenBuffers(1, &vbo_);

    // 1x1 white texture
    glGenTextures(1, &white_tex_);
    glBindTexture(GL_TEXTURE_2D, white_tex_);
    uint8_t px[4] = {255, 255, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // Init FreeType2
    if (FT_Init_FreeType(&ft_) == 0) {
        auto fonts = assets_->find_fonts();
        for (const auto& fp : fonts) {
            FT_Face face = nullptr;
            if (FT_New_Face(ft_, fp.c_str(), 0, &face) == 0) {
                FT_Select_Charmap(face, FT_ENCODING_UNICODE);
                faces_.push_back(face);
                std::fprintf(stderr, "[Renderer] Loaded font: %s\n", fp.c_str());
                if (faces_.size() >= 4) break;
            }
        }
        if (faces_.empty()) {
            std::fprintf(stderr, "[Renderer] WARNING: No TTF/OTF fonts found!\n");
        }
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    return true;
}

void Renderer::shutdown() {
    clear_texture_cache();
    for (auto& [_, g] : glyphs_) {
        if (g.tex) glDeleteTextures(1, &g.tex);
    }
    glyphs_.clear();
    for (FT_Face f : faces_) FT_Done_Face(f);
    faces_.clear();
    if (ft_) { FT_Done_FreeType(ft_); ft_ = nullptr; }

    if (white_tex_) { glDeleteTextures(1, &white_tex_); white_tex_ = 0; }
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    for (GLuint* p : {&prog_basic_, &prog_crossfade_, &prog_masked_, &prog_masked_crossfade_, &prog_film_, &prog_glyph_}) {
        if (*p) { glDeleteProgram(*p); *p = 0; }
    }
    if (gl_ctx_) {
        SDL_GL_DeleteContext(gl_ctx_);
        gl_ctx_ = nullptr;
    }
}

void Renderer::set_virtual_size(int vw, int vh) {
    vw_ = std::max(320, vw);
    vh_ = std::max(240, vh);
}

void Renderer::window_to_virtual(int wx, int wy, float& vx, float& vy) const {
    // Account for HiDPI drawable vs window coords
    int lw = 1, lh = 1;
    if (win_) SDL_GetWindowSize(win_, &lw, &lh);
    float scale_x = (float)win_w_ / (float)std::max(1, lw);
    float scale_y = (float)win_h_ / (float)std::max(1, lh);
    float dx = wx * scale_x;
    float dy = wy * scale_y;
    vx = (dx - (float)vp_x_) * (float)vw_ / (float)std::max(1, vp_w_);
    vy = (dy - (float)vp_y_) * (float)vh_ / (float)std::max(1, vp_h_);
}

void Renderer::begin_frame() {
    SDL_GL_GetDrawableSize(win_, &win_w_, &win_h_);
    if (win_w_ <= 0) win_w_ = 640;
    if (win_h_ <= 0) win_h_ = 480;

    float target_aspect = (float)vw_ / (float)vh_;
    float win_aspect = (float)win_w_ / (float)win_h_;
    if (win_aspect > target_aspect) {
        vp_h_ = win_h_;
        vp_w_ = (int)std::lround(win_h_ * target_aspect);
        vp_x_ = (win_w_ - vp_w_) / 2;
        vp_y_ = 0;
    } else {
        vp_w_ = win_w_;
        vp_h_ = (int)std::lround(win_w_ / target_aspect);
        vp_x_ = 0;
        vp_y_ = (win_h_ - vp_h_) / 2;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, win_w_, win_h_);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    glViewport(vp_x_, vp_y_, vp_w_, vp_h_);
    target_w_ = vw_;
    target_h_ = vh_;
}

void Renderer::end_frame() {
    SDL_GL_SwapWindow(win_);
}

bool Renderer::create_fbo(FBO& fbo, int w, int h) {
    destroy_fbo(fbo);
    fbo.w = w;
    fbo.h = h;
    glGenTextures(1, &fbo.tex);
    glBindTexture(GL_TEXTURE_2D, fbo.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &fbo.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo.tex, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "[Renderer] FBO incomplete: 0x%x\n", status);
        destroy_fbo(fbo);
        return false;
    }
    return true;
}

void Renderer::destroy_fbo(FBO& fbo) {
    if (fbo.fbo) { glDeleteFramebuffers(1, &fbo.fbo); fbo.fbo = 0; }
    if (fbo.tex) { glDeleteTextures(1, &fbo.tex); fbo.tex = 0; }
    fbo.w = fbo.h = 0;
}

void Renderer::bind_fbo(const FBO* fbo) {
    if (fbo && fbo->fbo) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo->fbo);
        glViewport(0, 0, fbo->w, fbo->h);
        target_w_ = vw_;
        target_h_ = vh_;
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(vp_x_, vp_y_, vp_w_, vp_h_);
        target_w_ = vw_;
        target_h_ = vh_;
    }
}

void Renderer::clear(float r, float g, float b, float a) {
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void Renderer::evict_lru_if_needed() {
    while (cache_bytes_ > max_cache_bytes_ && lru_.size() > 8) {
        auto& back = lru_.back();
        if (back.tex.id) glDeleteTextures(1, &back.tex.id);
        cache_bytes_ -= back.tex.bytes;
        tex_map_.erase(back.key);
        lru_.pop_back();
    }
}

void Renderer::clear_texture_cache() {
    for (auto& node : lru_) {
        if (node.tex.id) glDeleteTextures(1, &node.tex.id);
    }
    lru_.clear();
    tex_map_.clear();
    cache_bytes_ = 0;
}

const TextureHandle* Renderer::get_texture(const std::string& name) {
    if (name.empty()) return nullptr;
    std::string key = to_lower(name) + (assets_->use_new_art() ? "|new" : "|old");
    if (auto it = tex_map_.find(key); it != tex_map_.end()) {
        lru_.splice(lru_.begin(), lru_, it->second);
        return &it->second->tex;
    }

    ImageData img;
    if (!assets_->load_image(name, img)) {
        return nullptr;
    }

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    TextureHandle h{id, img.width, img.height, (size_t)img.width * img.height * 4};
    lru_.push_front(CacheNode{key, h});
    tex_map_[key] = lru_.begin();
    cache_bytes_ += h.bytes;
    evict_lru_if_needed();
    return &lru_.front().tex;
}

void Renderer::draw_quad(GLuint tex1, GLuint tex2, GLuint mask_tex,
                         float cx, float cy, float w, float h,
                         float angle_deg, float alpha, float range,
                         float fuzziness, float direction,
                         BlendShader shader, Color tint, bool flip_y) {
    if (alpha <= 0.001f) return;

    float hw = w * 0.5f;
    float hh = h * 0.5f;
    float rad = angle_deg * 3.14159265f / 180.f;
    float ca = std::cos(rad);
    float sa = std::sin(rad);

    auto to_ndc = [&](float lx, float ly, float& nx, float& ny) {
        float rx = lx * ca - ly * sa + cx;
        float ry = lx * sa + ly * ca + cy;
        nx = (rx / (float)target_w_) * 2.f - 1.f;
        ny = 1.f - (ry / (float)target_h_) * 2.f;
    };

    float x0, y0, x1, y1, x2, y2, x3, y3;
    to_ndc(-hw, -hh, x0, y0);
    to_ndc( hw, -hh, x1, y1);
    to_ndc( hw,  hh, x2, y2);
    to_ndc(-hw,  hh, x3, y3);

    float vtop = flip_y ? 1.f : 0.f;
    float vbot = flip_y ? 0.f : 1.f;
    float verts[6 * 4] = {
        x0, y0, 0.f, vtop,
        x1, y1, 1.f, vtop,
        x2, y2, 1.f, vbot,
        x0, y0, 0.f, vtop,
        x2, y2, 1.f, vbot,
        x3, y3, 0.f, vbot,
    };

    GLuint prog = prog_basic_;
    if (shader == BlendShader::Crossfade && tex2) prog = prog_crossfade_;
    else if (shader == BlendShader::Masked && mask_tex) prog = prog_masked_;
    else if (shader == BlendShader::MaskedCrossfade && tex2 && mask_tex) prog = prog_masked_crossfade_;

    if (shader == BlendShader::Multiply) {
        glBlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glUseProgram(prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex1 ? tex1 : white_tex_);
    glUniform1i(glGetUniformLocation(prog, "u_tex1"), 0);

    if (prog == prog_crossfade_ || prog == prog_masked_crossfade_) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, tex2 ? tex2 : white_tex_);
        glUniform1i(glGetUniformLocation(prog, "u_tex2"), 1);
    }
    if (prog == prog_masked_ || prog == prog_masked_crossfade_) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, mask_tex ? mask_tex : white_tex_);
        glUniform1i(glGetUniformLocation(prog, "u_mask"), 2);
        glUniform1f(glGetUniformLocation(prog, "u_fuzz"), fuzziness);
    }
    if (prog == prog_masked_) {
        glUniform1f(glGetUniformLocation(prog, "u_dir"), direction);
    }
    if (prog != prog_basic_) {
        glUniform1f(glGetUniformLocation(prog, "u_range"), range);
    }
    glUniform4f(glGetUniformLocation(prog, "u_color"), tint.r, tint.g, tint.b, tint.a * alpha);

    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glDrawArrays(GL_TRIANGLES, 0, 6);

    if (shader == BlendShader::Multiply) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
}

void Renderer::draw_rect(float x, float y, float w, float h, Color col) {
    draw_quad(white_tex_, 0, 0, x + w * 0.5f, y + h * 0.5f, w, h, 0.f, 1.f, 1.f, 0.7f, 1.f, BlendShader::Normal, col);
}

void Renderer::draw_rect_outline(float x, float y, float w, float h, float thick, Color col) {
    draw_rect(x, y, w, thick, col);
    draw_rect(x, y + h - thick, w, thick, col);
    draw_rect(x, y, thick, h, col);
    draw_rect(x + w - thick, y, thick, h, col);
}

void Renderer::draw_fbo(const FBO& src, float x, float y, float w, float h,
                        float alpha, GLuint mask_tex, float range,
                        float fuzziness, float direction,
                        FilmEffectType film, Color film_color, float film_power) {
    if (!src.tex) return;
    if (film != FilmEffectType::None && film_power > 0.001f) {
        float x0 = (x / (float)target_w_) * 2.f - 1.f;
        float y0 = 1.f - (y / (float)target_h_) * 2.f;
        float x1 = ((x + w) / (float)target_w_) * 2.f - 1.f;
        float y1 = 1.f - ((y + h) / (float)target_h_) * 2.f;
        float verts[6 * 4] = {
            x0, y0, 0.f, 1.f,
            x1, y0, 1.f, 1.f,
            x1, y1, 1.f, 0.f,
            x0, y0, 0.f, 1.f,
            x1, y1, 1.f, 0.f,
            x0, y1, 0.f, 0.f,
        };
        glUseProgram(prog_film_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, src.tex);
        glUniform1i(glGetUniformLocation(prog_film_, "u_tex1"), 0);
        glUniform1i(glGetUniformLocation(prog_film_, "u_mode"), (int)film);
        glUniform4f(glGetUniformLocation(prog_film_, "u_film_col"), film_color.r, film_color.g, film_color.b, film_color.a);
        glUniform1f(glGetUniformLocation(prog_film_, "u_power"), film_power);
        glUniform2f(glGetUniformLocation(prog_film_, "u_texel"), 1.f / (float)src.w, 1.f / (float)src.h);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, 6);
        return;
    }

    BlendShader bs = mask_tex ? BlendShader::Masked : BlendShader::Normal;
    draw_quad(src.tex, 0, mask_tex, x + w * 0.5f, y + h * 0.5f, w, h, 0.f, alpha, range, fuzziness, direction, bs, {1, 1, 1, 1}, true);
}

static uint32_t map_fallback_codepoint(uint32_t cp) {
    // Map CJK / full-width punctuation to clean Latin/Unicode equivalents when a CJK font is absent
    switch (cp) {
        case 0x3000: return ' ';    // Ideographic space
        case 0x30FB: return 0x2022; // Katakana middle dot '・' -> bullet '•'
        case 0x300C: case 0x300E: return 0x201C; // 「 『 -> “
        case 0x300D: case 0x300F: return 0x201D; // 」 』 -> ”
        case 0x3001: return ',';    // 、
        case 0x3002: return '.';    // 。
        case 0x301C: case 0xFF5E: return '~'; // 〜 ～
        case 0x2015: case 0x2500: return 0x2014; // ― ─ -> —
        case 0x2018: case 0x2019: return '\'';
        case 0x201C: case 0x201D: return '"';
        case 0x2212: return '-';
        default: break;
    }
    if (cp >= 0xFF01 && cp <= 0xFF5E) return cp - 0xFEE0; // Fullwidth ASCII (! .. ~)
    return 0;
}

const GlyphInfo* Renderer::get_glyph(uint32_t cp, int pixel_size) {
    pixel_size = std::clamp(pixel_size, 8, 64);
    GlyphKey key{cp, pixel_size};
    if (auto it = glyphs_.find(key); it != glyphs_.end()) {
        return &it->second;
    }

    GlyphInfo info{};
    FT_Face chosen = nullptr;
    FT_UInt gidx = 0;
    for (FT_Face f : faces_) {
        FT_UInt idx = FT_Get_Char_Index(f, cp);
        if (idx != 0) { chosen = f; gidx = idx; break; }
    }
    // Try graceful punctuation/fullwidth fallback before resorting to '?'
    if (!chosen) {
        uint32_t fb = map_fallback_codepoint(cp);
        while (fb != 0 && !chosen) {
            for (FT_Face f : faces_) {
                FT_UInt idx = FT_Get_Char_Index(f, fb);
                if (idx != 0) { chosen = f; gidx = idx; break; }
            }
            if (!chosen) fb = (fb > 127) ? map_fallback_codepoint(fb) : 0;
        }
    }
    if (!chosen && !faces_.empty()) {
        chosen = faces_[0];
        gidx = FT_Get_Char_Index(chosen, '?');
    }
    if (!chosen) {
        info.advance = pixel_size / 2;
        auto [it, _] = glyphs_.emplace(key, info);
        return &it->second;
    }

    FT_Set_Pixel_Sizes(chosen, 0, (FT_UInt)pixel_size);
    if (FT_Load_Glyph(chosen, gidx, FT_LOAD_RENDER) == 0) {
        FT_GlyphSlot gs = chosen->glyph;
        info.w = (int)gs->bitmap.width;
        info.h = (int)gs->bitmap.rows;
        info.bearing_x = gs->bitmap_left;
        info.bearing_y = gs->bitmap_top;
        info.advance = (int)(gs->advance.x >> 6);
        if (info.w > 0 && info.h > 0) {
            glGenTextures(1, &info.tex);
            glBindTexture(GL_TEXTURE_2D, info.tex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, info.w, info.h, 0, GL_ALPHA, GL_UNSIGNED_BYTE, gs->bitmap.buffer);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    auto [it, _] = glyphs_.emplace(key, info);
    return &it->second;
}

float Renderer::measure_line_width(const std::string& utf8, int pixel_size) {
    float w = 0.f;
    size_t pos = 0;
    while (pos < utf8.size()) {
        if (utf8[pos] == '<') {
            size_t end = utf8.find('>', pos);
            if (end != std::string::npos) { pos = end + 1; continue; }
        }
        uint32_t cp = utf8_next(utf8, pos);
        if (cp == '\n') break;
        const GlyphInfo* g = get_glyph(cp, pixel_size);
        w += (float)g->advance;
    }
    return w;
}

Renderer::TextMetrics Renderer::draw_text(const std::string& utf8, float x, float y, float max_w,
                                          int pixel_size, Color base_color, int max_chars,
                                          float line_spacing_extra, bool shadow, bool measure_only) {
    TextMetrics tm{};
    float cur_x = x;
    float cur_y = y;
    float line_h = (float)pixel_size * 1.28f + line_spacing_extra;
    Color cur_col = base_color;
    std::vector<Color> col_stack;
    int cur_size = pixel_size;

    auto draw_glyph_quad = [&](const GlyphInfo* g, float gx, float gy, Color col) {
        if (!g->tex || measure_only) return;
        float x0 = (gx / (float)target_w_) * 2.f - 1.f;
        float y0 = 1.f - (gy / (float)target_h_) * 2.f;
        float x1 = ((gx + g->w) / (float)target_w_) * 2.f - 1.f;
        float y1 = 1.f - ((gy + g->h) / (float)target_h_) * 2.f;
        float verts[6 * 4] = {
            x0, y0, 0.f, 0.f,
            x1, y0, 1.f, 0.f,
            x1, y1, 1.f, 1.f,
            x0, y0, 0.f, 0.f,
            x1, y1, 1.f, 1.f,
            x0, y1, 0.f, 1.f,
        };
        glUseProgram(prog_glyph_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, g->tex);
        glUniform1i(glGetUniformLocation(prog_glyph_, "u_tex1"), 0);
        glUniform4f(glGetUniformLocation(prog_glyph_, "u_color"), col.r, col.g, col.b, col.a);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, 6);
    };

    // Word-wrap helper: compute width of next ASCII word to avoid mid-word breaks
    auto next_word_width = [&](size_t p) -> float {
        float ww = 0.f;
        while (p < utf8.size()) {
            if (utf8[p] == '<') {
                size_t e = utf8.find('>', p);
                if (e != std::string::npos) { p = e + 1; continue; }
            }
            size_t prev = p;
            uint32_t cp = utf8_next(utf8, p);
            if (cp == ' ' || cp == '\n' || cp == '\t' || cp >= 0x3000) break;
            ww += (float)get_glyph(cp, cur_size)->advance;
            if (p == prev) break;
        }
        return ww;
    };

    // Two-pass per-line layout: supports <align=left|center|right>, strips leading spaces on soft-wrap
    struct PlacedGlyph {
        const GlyphInfo* g;
        float rel_x;
        int size;
        Color col;
    };
    struct VisualLine {
        int align = 0; // 0=left, 1=center, 2=right
        float y = 0.f;
        float width = 0.f;
        std::vector<PlacedGlyph> glyphs;
    };

    std::vector<VisualLine> lines;
    int cur_align = 0;
    lines.push_back(VisualLine{cur_align, y, 0.f, {}});

    auto start_new_line = [&](bool soft_wrap) {
        (void)soft_wrap;
        cur_x = x;
        cur_y += line_h;
        tm.line_count++;
        lines.push_back(VisualLine{cur_align, cur_y, 0.f, {}});
    };

    size_t pos = 0;
    int visible_count = 0;
    bool at_word_start = true;
    bool skip_soft_wrap_spaces = false;
    while (pos < utf8.size()) {
        // Parse only known inline rich-text tags: <color=#RRGGBB>, </color>, <size=...>, </size>, <align=...>, </align>, <b>, <i>, <line-h=...>
        if (utf8[pos] == '<') {
            size_t end = utf8.find('>', pos);
            if (end != std::string::npos && end - pos < 40) {
                std::string tag = to_lower(utf8.substr(pos + 1, end - pos - 1));
                bool known = false;
                if (tag.rfind("color=#", 0) == 0 && tag.size() >= 13) {
                    known = true;
                    col_stack.push_back(cur_col);
                    unsigned int rgb = (unsigned int)std::strtoul(tag.substr(7, 6).c_str(), nullptr, 16);
                    cur_col.r = ((rgb >> 16) & 0xFF) / 255.f;
                    cur_col.g = ((rgb >> 8) & 0xFF) / 255.f;
                    cur_col.b = (rgb & 0xFF) / 255.f;
                } else if (tag == "/color") {
                    known = true;
                    if (!col_stack.empty()) { cur_col = col_stack.back(); col_stack.pop_back(); }
                    else cur_col = base_color;
                } else if (tag.rfind("align=", 0) == 0) {
                    known = true;
                    std::string av = tag.substr(6);
                    if (av == "center") cur_align = 1;
                    else if (av == "right") cur_align = 2;
                    else cur_align = 0;
                    if (lines.back().glyphs.empty()) lines.back().align = cur_align;
                } else if (tag == "/align") {
                    known = true;
                    cur_align = 0;
                    if (lines.back().glyphs.empty()) lines.back().align = cur_align;
                } else if (tag.rfind("size=", 0) == 0) {
                    known = true;
                    std::string sv = tag.substr(5);
                    if (!sv.empty() && (sv[0] == '+' || sv[0] == '-')) cur_size = pixel_size + std::atoi(sv.c_str());
                    else cur_size = std::atoi(sv.c_str());
                    cur_size = std::clamp(cur_size, 10, 48);
                } else if (tag == "/size" || tag == "b" || tag == "/b" || tag == "i" || tag == "/i" ||
                           tag.rfind("line-h=", 0) == 0 || tag == "/line-h") {
                    known = true;
                    if (tag == "/size") cur_size = pixel_size;
                }
                if (known) {
                    pos = end + 1;
                    continue;
                }
            }
        }

        if (max_chars >= 0 && visible_count >= max_chars) break;

        size_t before = pos;
        uint32_t cp = utf8_next(utf8, pos);
        if (cp == '\r') continue;
        if (cp == '\n') {
            start_new_line(false);
            at_word_start = true;
            skip_soft_wrap_spaces = false;
            visible_count++;
            continue;
        }

        if (skip_soft_wrap_spaces && cp == ' ') {
            visible_count++;
            at_word_start = true;
            continue;
        }
        skip_soft_wrap_spaces = false;

        if (at_word_start && cp != ' ' && cp < 0x3000 && max_w > 0.f) {
            float ww = next_word_width(before);
            if (cur_x > x && cur_x + ww > x + max_w) {
                start_new_line(true);
            }
        }
        at_word_start = (cp == ' ' || cp == '\t' || cp >= 0x3000);

        const GlyphInfo* g = get_glyph(cp, cur_size);
        if (max_w > 0.f && cur_x > x && cur_x + g->advance > x + max_w) {
            start_new_line(true);
            if (cp == ' ') {
                skip_soft_wrap_spaces = true;
                visible_count++;
                continue;
            }
        }

        lines.back().glyphs.push_back(PlacedGlyph{g, cur_x - x, cur_size, cur_col});
        cur_x += (float)g->advance;
        lines.back().width = cur_x - x;
        visible_count++;
    }

    float final_x = x;
    float final_y = y;
    for (const auto& ln : lines) {
        float x_off = 0.f;
        if (max_w > 0.f && ln.width < max_w) {
            if (ln.align == 1) x_off = (max_w - ln.width) * 0.5f;
            else if (ln.align == 2) x_off = (max_w - ln.width);
        }
        if (!measure_only) {
            for (const auto& pg : ln.glyphs) {
                float baseline = ln.y + (float)pg.size;
                float gx = std::floor(x + x_off + pg.rel_x + pg.g->bearing_x);
                float gy = std::floor(baseline - pg.g->bearing_y);
                if (shadow && pg.g->tex) {
                    Color sh{0.f, 0.f, 0.f, pg.col.a * 0.85f};
                    draw_glyph_quad(pg.g, gx + 1.f, gy + 1.f, sh);
                }
                draw_glyph_quad(pg.g, gx, gy, pg.col);
            }
        }
        final_x = x + x_off + ln.width;
        final_y = ln.y;
    }

    tm.end_x = final_x;
    tm.end_y = final_y;
    return tm;
}

bool Renderer::save_framebuffer_png(const fs::path& path) {
    if (win_w_ <= 0 || win_h_ <= 0) return false;
    std::vector<uint8_t> pixels((size_t)win_w_ * win_h_ * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, win_w_, win_h_, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    // Flip vertically (OpenGL origin is bottom-left)
    std::vector<uint8_t> flipped((size_t)win_w_ * win_h_ * 4);
    size_t row = (size_t)win_w_ * 4;
    for (int y = 0; y < win_h_; y++) {
        std::memcpy(flipped.data() + (size_t)y * row, pixels.data() + (size_t)(win_h_ - 1 - y) * row, row);
    }
    return stbi_write_png(path.c_str(), win_w_, win_h_, 4, flipped.data(), (int)row) != 0;
}

} // namespace higu
