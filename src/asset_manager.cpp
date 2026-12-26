#include "asset_manager.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#include "stb_image.h"

namespace higu {

static std::string normalize_key(const std::string& s) {
    std::string k = to_lower(s);
    for (char& c : k) if (c == '\\') c = '/';
    while (!k.empty() && k.front() == '/') k.erase(k.begin());
    // Strip known extensions
    for (const char* ext : {".png", ".jpg", ".jpeg", ".bmp", ".ogg", ".wav", ".txt", ".mg"}) {
        size_t len = std::strlen(ext);
        if (k.size() > len && k.compare(k.size() - len, len, ext) == 0) {
            k.erase(k.size() - len);
            break;
        }
    }
    return k;
}

void AssetManager::index_dir(const fs::path& root,
                             std::unordered_map<std::string, fs::path>& rel_map,
                             std::unordered_map<std::string, fs::path>& base_map) {
    if (!fs::exists(root) || !fs::is_directory(root)) return;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        fs::path p = entry.path();
        fs::path rel = fs::relative(p, root, ec);
        std::string rkey = normalize_key(rel.generic_string());
        std::string bkey = normalize_key(p.filename().generic_string());
        rel_map[rkey] = p;
        if (base_map.find(bkey) == base_map.end()) {
            base_map[bkey] = p;
        }
    }
}

bool AssetManager::init(const fs::path& game_root, const fs::path& meta_dir, const std::string& force_ep) {
    game_root_ = game_root;
    // Locate StreamingAssets
    if (fs::exists(game_root / "Scripts")) {
        streaming_dir_ = game_root;
    } else if (fs::exists(game_root / "StreamingAssets")) {
        streaming_dir_ = game_root / "StreamingAssets";
    } else {
        // Search for *_Data/StreamingAssets
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(game_root, ec)) {
            if (entry.is_directory(ec)) {
                auto cand = entry.path() / "StreamingAssets";
                if (fs::exists(cand)) {
                    streaming_dir_ = cand;
                    break;
                }
            }
        }
    }

    if (streaming_dir_.empty() || !fs::exists(streaming_dir_)) {
        std::fprintf(stderr, "[AssetManager] Could not find StreamingAssets under %s\n", game_root.c_str());
        return false;
    }

    // Detect episode name from parent *_Data folder
    std::string detected_ep = force_ep;
    if (detected_ep.empty()) {
        std::string full = to_lower(streaming_dir_.generic_string());
        for (int e = 10; e >= 1; --e) {
            char pat[32];
            std::snprintf(pat, sizeof(pat), "ep%02d", e);
            if (full.find(pat) != std::string::npos) {
                detected_ep = pat;
                break;
            }
        }
        if (detected_ep.empty()) {
            if (fs::exists(streaming_dir_ / "Scripts" / "onik_000.txt")) detected_ep = "ep01";
            else if (fs::exists(streaming_dir_ / "Scripts" / "wata_001.txt")) detected_ep = "ep02";
            else if (fs::exists(streaming_dir_ / "Scripts" / "tata_001.txt")) detected_ep = "ep03";
            else if (fs::exists(streaming_dir_ / "Scripts" / "hima_001.txt")) detected_ep = "ep04";
            else if (fs::exists(streaming_dir_ / "Scripts" / "_meak_001.txt")) detected_ep = "ep05";
            else if (fs::exists(streaming_dir_ / "Scripts" / "_tsum_001.txt")) detected_ep = "ep06";
            else if (fs::exists(streaming_dir_ / "Scripts" / "_mina_001.txt")) detected_ep = "ep07";
            else if (fs::exists(streaming_dir_ / "Scripts" / "_mats_001.txt")) detected_ep = "ep08";
            else if (fs::exists(streaming_dir_ / "Scripts" / "saikoroshi01.txt")) detected_ep = "ep09";
            else if (fs::exists(streaming_dir_ / "Scripts" / "outbreak01_1.txt")) detected_ep = "ep10";
            else detected_ep = "ep01";
        }
    }

    // Index directories
    index_dir(streaming_dir_ / "Update", update_rel_, update_base_);
    index_dir(streaming_dir_ / "CG", cg_rel_, cg_base_);
    index_dir(streaming_dir_ / "CGAlt", cgalt_rel_, cgalt_base_);
    index_dir(streaming_dir_ / "BGM", bgm_rel_, bgm_base_);
    index_dir(streaming_dir_ / "SE", se_rel_, se_base_);
    index_dir(streaming_dir_ / "Voice", voice_rel_, voice_base_);
    // Also index Update/Voice or Update/SE or Update/BGM if mod uses subfolders
    index_dir(streaming_dir_ / "Update" / "BGM", bgm_rel_, bgm_base_);
    index_dir(streaming_dir_ / "Update" / "SE", se_rel_, se_base_);
    index_dir(streaming_dir_ / "Update" / "Voice", voice_rel_, voice_base_);

    std::error_code ec;
    if (fs::exists(streaming_dir_ / "Scripts")) {
        for (const auto& entry : fs::directory_iterator(streaming_dir_ / "Scripts", ec)) {
            if (entry.is_regular_file(ec) && to_lower(entry.path().extension().string()) == ".txt") {
                scripts_map_[normalize_key(entry.path().filename().string())] = entry.path();
            }
        }
    }
    if (fs::exists(streaming_dir_ / "Update")) {
        for (const auto& entry : fs::directory_iterator(streaming_dir_ / "Update", ec)) {
            if (entry.is_regular_file(ec) && to_lower(entry.path().extension().string()) == ".txt") {
                update_scripts_map_[normalize_key(entry.path().filename().string())] = entry.path();
            }
        }
    }

    load_chapter_metadata(meta_dir, detected_ep);

    // Save directory: $HIGU_SAVE_DIR or <game_root>/saves/<episode>
    if (const char* env_save = std::getenv("HIGU_SAVE_DIR"); env_save && *env_save) {
        save_dir_ = fs::path(env_save) / meta_.episode;
    } else {
        save_dir_ = streaming_dir_.parent_path() / "saves" / meta_.episode;
    }
    fs::create_directories(save_dir_, ec);

    std::fprintf(stderr, "[AssetManager] Initialized %s (%s): scripts=%zu (update=%zu), CG=%zu, CGAlt=%zu, BGM=%zu, SE=%zu, Tips=%zu\n",
                 meta_.episode.c_str(), meta_.title_en.c_str(),
                 scripts_map_.size(), update_scripts_map_.size(),
                 cg_rel_.size(), cgalt_rel_.size(), bgm_rel_.size(), se_rel_.size(), meta_.tips.size());
    return !scripts_map_.empty();
}

void AssetManager::load_chapter_metadata(const fs::path& meta_dir, const std::string& ep) {
    meta_ = ChapterMeta{};
    meta_.episode = ep;
    meta_.extras_block = (ep == "ep10") ? "OmakeLoop" : "ViewTipsDisplay";

    // Try loading pre-extracted chapter json (for Ep01-Ep10)
    std::vector<fs::path> search_dirs;
    if (!meta_dir.empty()) search_dirs.push_back(meta_dir);
    search_dirs.push_back(fs::current_path() / "data" / "chapters");
    search_dirs.push_back(game_root_ / "chapters");
    if (const char* env_meta = std::getenv("HIGU_META_DIR"); env_meta && *env_meta) {
        search_dirs.push_back(fs::path(env_meta));
    }

    for (const auto& d : search_dirs) {
        fs::path p = d / (ep + ".json");
        if (fs::exists(p)) {
            JsonVal root = json_parse(read_file_text(p));
            if (auto* v = root.get("titleEn")) meta_.title_en = v->as_str();
            if (auto* v = root.get("titleJp")) meta_.title_jp = v->as_str();
            if (auto* v = root.get("titleExtrasBlock")) meta_.extras_block = v->as_str();
            if (auto* v = root.get("dayFlag")) meta_.day_flag = v->as_str();
            if (auto* tips = root.get("tips"); tips && tips->type == JsonVal::Arr) {
                for (const auto& t : tips->a) {
                    TipEntry te;
                    if (auto* x = t.get("id")) te.id = x->as_int();
                    if (auto* x = t.get("script")) te.script = x->as_str();
                    if (auto* x = t.get("unlockChapter")) te.unlock_chapter = x->as_int();
                    if (auto* x = t.get("title")) te.title_en = x->as_str();
                    if (auto* x = t.get("titleJp")) te.title_jp = x->as_str();
                    meta_.tips.push_back(std::move(te));
                }
            }
            break;
        }
    }

    // Override/load Tips from StreamingAssets/Data/tips.txt if present
    if (auto p = find_data_file("tips.txt")) {
        JsonVal j = json_parse(read_file_text(*p));
        const JsonVal* arr = (j.type == JsonVal::Arr) ? &j : j.get("Tips");
        if (arr && arr->type == JsonVal::Arr && !arr->a.empty()) {
            meta_.tips.clear();
            for (const auto& t : arr->a) {
                TipEntry te;
                if (auto* x = t.get("Id")) te.id = x->as_int();
                if (auto* x = t.get("Script")) te.script = x->as_str();
                if (auto* x = t.get("UnlockChapter")) te.unlock_chapter = x->as_int();
                if (auto* x = t.get("Title")) te.title_en = x->as_str();
                if (auto* x = t.get("TitleJp")) te.title_jp = x->as_str();
                meta_.tips.push_back(std::move(te));
            }
        }
    }

    // Load Fragments from StreamingAssets/Data/fragmentdata.txt (Ep08)
    if (auto p = find_data_file("fragmentdata.txt")) {
        JsonVal j = json_parse(read_file_text(*p));
        if (j.type == JsonVal::Arr) {
            for (const auto& f : j.a) {
                FragmentEntry fe;
                if (auto* x = f.get("Id")) fe.id = x->as_int();
                if (auto* x = f.get("Script")) fe.script = x->as_str();
                if (auto* x = f.get("Title")) fe.title_en = x->as_str();
                if (auto* x = f.get("TitleJp")) fe.title_jp = x->as_str();
                if (auto* pr = f.get("Prereqs"); pr && pr->type == JsonVal::Arr) {
                    for (const auto& idv : pr->a) fe.prereqs.push_back(idv.as_int());
                }
                meta_.fragments.push_back(std::move(fe));
            }
        }
    }

    // Load MusicRoom from StreamingAssets/Data/musicroom.txt (Ep10)
    if (auto p = find_data_file("musicroom.txt")) {
        JsonVal j = json_parse(read_file_text(*p));
        if (j.type == JsonVal::Arr) {
            for (const auto& m : j.a) {
                MusicRoomEntry me;
                if (auto* x = m.get("Id")) me.id = x->as_int();
                if (auto* nm = m.get("Name")) {
                    if (auto* x = nm->get("En")) me.name_en = x->as_str();
                    if (auto* x = nm->get("Jp")) me.name_jp = x->as_str();
                }
                if (auto* x = m.get("File")) me.file = x->as_str();
                if (auto* d1 = m.get("Details1"); d1 && d1->get("En")) me.details1 = d1->get("En")->as_str();
                if (auto* d2 = m.get("Details2"); d2 && d2->get("En")) me.details2 = d2->get("En")->as_str();
                meta_.music_room.push_back(std::move(me));
            }
        }
    }
}

std::optional<fs::path> AssetManager::find_script(const std::string& name) const {
    std::string k = normalize_key(name);
    if (auto it = update_scripts_map_.find(k); it != update_scripts_map_.end()) return it->second;
    if (auto it = scripts_map_.find(k); it != scripts_map_.end()) return it->second;
    return std::nullopt;
}

std::vector<std::string> AssetManager::list_scripts() const {
    std::unordered_set<std::string> s;
    for (const auto& [k, _] : scripts_map_) s.insert(k);
    for (const auto& [k, _] : update_scripts_map_) s.insert(k);
    std::vector<std::string> out(s.begin(), s.end());
    std::sort(out.begin(), out.end());
    return out;
}

static std::optional<fs::path> lookup_pair(
    const std::string& k, const std::string& bk,
    const std::unordered_map<std::string, fs::path>& rel_map,
    const std::unordered_map<std::string, fs::path>& base_map) {
    if (auto it = rel_map.find(k); it != rel_map.end()) return it->second;
    if (auto it = base_map.find(bk); it != base_map.end()) return it->second;
    return std::nullopt;
}

std::optional<fs::path> AssetManager::find_texture(const std::string& name) const {
    if (name.empty()) return std::nullopt;
    std::string k = normalize_key(name);
    size_t slash = k.rfind('/');
    std::string bk = (slash == std::string::npos) ? k : k.substr(slash + 1);

    // 1. Update folder override (07th-Mod)
    if (auto p = lookup_pair(k, bk, update_rel_, update_base_)) return p;
    // Also try with cg/ prefix in Update
    if (auto p = lookup_pair("cg/" + k, bk, update_rel_, update_base_)) return p;

    // 2. Art style choice (in MangaGamer GOG/Steam: CGAlt = Modern sprites, CG = Original Ryukishi07 art)
    if (use_new_art_) {
        if (auto p = lookup_pair(k, bk, cgalt_rel_, cgalt_base_)) return p;
        if (auto p = lookup_pair(k, bk, cg_rel_, cg_base_)) return p;
    } else {
        if (auto p = lookup_pair(k, bk, cg_rel_, cg_base_)) return p;
        if (auto p = lookup_pair(k, bk, cgalt_rel_, cgalt_base_)) return p;
    }
    return std::nullopt;
}

bool AssetManager::load_image(const std::string& name, ImageData& out) const {
    std::string lk = normalize_key(name);
    if (lk == "black") {
        // Check if file exists first; if not synthesize 4x4 black
        if (auto p = find_texture(name)) {
            int w = 0, h = 0, ch = 0;
            unsigned char* data = stbi_load(p->c_str(), &w, &h, &ch, 4);
            if (data) {
                out.width = w; out.height = h;
                out.rgba.assign(data, data + (size_t)w * h * 4);
                stbi_image_free(data);
                return true;
            }
        }
        out.width = 4; out.height = 4;
        out.rgba.assign(4 * 4 * 4, 0);
        for (int i = 0; i < 16; i++) out.rgba[i * 4 + 3] = 255;
        return true;
    }
    if (lk == "white") {
        if (auto p = find_texture(name)) {
            int w = 0, h = 0, ch = 0;
            unsigned char* data = stbi_load(p->c_str(), &w, &h, &ch, 4);
            if (data) {
                out.width = w; out.height = h;
                out.rgba.assign(data, data + (size_t)w * h * 4);
                stbi_image_free(data);
                return true;
            }
        }
        out.width = 4; out.height = 4;
        out.rgba.assign(4 * 4 * 4, 255);
        return true;
    }

    auto p = find_texture(name);
    if (!p) return false;
    int w = 0, h = 0, ch = 0;
    unsigned char* data = stbi_load(p->c_str(), &w, &h, &ch, 4);
    if (!data) return false;
    out.width = w;
    out.height = h;
    out.rgba.assign(data, data + (size_t)w * h * 4);
    stbi_image_free(data);
    return true;
}

std::optional<fs::path> AssetManager::find_audio(const std::string& category, const std::string& name) const {
    if (name.empty()) return std::nullopt;
    std::string k = normalize_key(name);
    size_t slash = k.rfind('/');
    std::string bk = (slash == std::string::npos) ? k : k.substr(slash + 1);

    std::string cat = to_lower(category);
    if (cat == "bgm") {
        if (auto p = lookup_pair(k, bk, bgm_rel_, bgm_base_)) return p;
        if (auto p = lookup_pair(k, bk, se_rel_, se_base_)) return p;
    } else if (cat == "voice") {
        if (auto p = lookup_pair(k, bk, voice_rel_, voice_base_)) return p;
        if (auto p = lookup_pair(k, bk, se_rel_, se_base_)) return p;
    } else {
        // SE or System
        if (auto p = lookup_pair(k, bk, se_rel_, se_base_)) return p;
        if (auto p = lookup_pair(k, bk, bgm_rel_, bgm_base_)) return p;
    }
    if (auto p = lookup_pair(k, bk, update_rel_, update_base_)) return p;
    return std::nullopt;
}

std::optional<fs::path> AssetManager::find_data_file(const std::string& name) const {
    fs::path p = streaming_dir_ / "Data" / name;
    if (fs::exists(p)) return p;
    return std::nullopt;
}

std::vector<fs::path> AssetManager::find_fonts() const {
    std::vector<fs::path> cands;
    if (const char* env_font = std::getenv("HIGU_FONT"); env_font && *env_font) {
        cands.emplace_back(env_font);
    }
    cands.push_back(fs::current_path() / "fonts" / "font.ttf");
    cands.push_back(fs::current_path() / "fonts" / "DejaVuSans.ttf");
    cands.push_back(game_root_ / "fonts" / "font.ttf");
    cands.push_back(game_root_ / "fonts" / "NotoSansJP-Regular.ttf");
    // Standard Arch Linux / Arch-R / ROCKNIX / Debian / Fedora font locations
    const char* sys_fonts[] = {
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        // CJK fallback fonts (Japanese) - Arch-R / ROCKNIX / PortMaster / Debian / Fedora
        "/usr/share/fonts/noto/NotoSansJP-Regular.ttf",
        "/usr/share/fonts/TTF/NotoSansJP-Regular.ttf",
        "/usr/share/fonts/OTF/ipag.ttf",
        "/usr/share/fonts/OTF/ipagp.ttf",
        "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf",
        "/usr/share/fonts/opentype/ipafont-gothic/ipagp.ttf",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/TTF/VL-Gothic-Regular.ttf",
        "/usr/share/fonts/vlgothic/VL-Gothic-Regular.ttf",
        "/storage/.config/ppsspp/assets/NotoSansJP-Regular.ttf",
        "/usr/share/ppsspp/assets/NotoSansJP-Regular.ttf",
    };
    for (const char* f : sys_fonts) {
        if (fs::exists(f)) cands.emplace_back(f);
    }
    return cands;
}

} // namespace higu
