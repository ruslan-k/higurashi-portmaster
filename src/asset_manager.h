#pragma once

#include "common.h"

namespace higu {

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

class AssetManager {
public:
    bool init(const fs::path& game_root, const fs::path& meta_dir = {}, const std::string& force_ep = {});

    const fs::path& streaming_assets_dir() const { return streaming_dir_; }
    const fs::path& save_dir() const { return save_dir_; }
    const ChapterMeta& chapter_meta() const { return meta_; }

    void set_use_new_art(bool v) { use_new_art_ = v; }
    bool use_new_art() const { return use_new_art_; }

    // Script lookup: Update/*.txt overrides Scripts/*.txt
    std::optional<fs::path> find_script(const std::string& name) const;
    std::vector<std::string> list_scripts() const;

    // Texture lookup: Update -> CG (or CGAlt if classic) -> fallback CG/CGAlt
    std::optional<fs::path> find_texture(const std::string& name) const;
    bool load_image(const std::string& name, ImageData& out) const;

    // Audio lookup: Update -> BGM / SE / Voice
    std::optional<fs::path> find_audio(const std::string& category, const std::string& name) const;

    // Data file lookup: StreamingAssets/Data/<name>
    std::optional<fs::path> find_data_file(const std::string& name) const;

    // Font lookup
    std::vector<fs::path> find_fonts() const;

private:
    void index_dir(const fs::path& root, std::unordered_map<std::string, fs::path>& rel_map,
                   std::unordered_map<std::string, fs::path>& base_map);
    void load_chapter_metadata(const fs::path& meta_dir, const std::string& force_ep);

    fs::path game_root_;
    fs::path streaming_dir_;
    fs::path save_dir_;
    fs::path exe_dir_;
    bool use_new_art_ = true;
    ChapterMeta meta_;

    // Keyed by lowercase relative path without extension, AND lowercase basename without extension
    std::unordered_map<std::string, fs::path> update_rel_, update_base_;
    std::unordered_map<std::string, fs::path> cg_rel_, cg_base_;
    std::unordered_map<std::string, fs::path> cgalt_rel_, cgalt_base_;
    std::unordered_map<std::string, fs::path> bgm_rel_, bgm_base_;
    std::unordered_map<std::string, fs::path> se_rel_, se_base_;
    std::unordered_map<std::string, fs::path> voice_rel_, voice_base_;
    std::unordered_map<std::string, fs::path> scripts_map_;
    std::unordered_map<std::string, fs::path> update_scripts_map_;
};

} // namespace higu
